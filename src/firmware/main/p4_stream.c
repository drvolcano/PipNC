/* CPU0 owns the rolling geometry planner. CPU1 sees positions on a fixed
 * time grid and consumes the FIFO with a fractional playback cursor. */
#define TRAJECTORY_MAX_SEGMENTS 64U
#define TrajectoryState P4WindowKernel
#include "p4_stream.h"
#undef TrajectoryState
#include "p4_portable_messages.h"
#include "p4_stream_plan.h"
#include <stdatomic.h>

#define FIFO_CAPACITY 128U
#define FIFO_PREFILL 101U /* Initial position plus 100 ms of motion. */
#define SAMPLE_SECONDS .001
_Static_assert((FIFO_CAPACITY&(FIFO_CAPACITY-1U))==0,"FIFO capacity must be a power of two");

struct P4Stream {
    P4StreamConfig config;
    P4StreamPlan plan;
    P4StreamPoint fifo[FIFO_CAPACITY];
    atomic_uint write_index,read_index;
    atomic_bool cancelled,preflight_complete,ready,producer_done,producer_busy,producer_failed,total_known;
    atomic_uint published_generation;
    P4Message producer_error;
    double start[3],end[3],nominal_total;
    /* Consumer only. A released read index leaves the interpolation bracket
     * intact: that row can only be reused after the consumer advances again. */
    P4StreamSnapshot run;
    double fraction,nominal_elapsed,rate,budget;
    double previous_actual[3];
    unsigned next_event_boundary;
    bool hold_events,pause_requested,aborted,previous_valid;
};

size_t p4_stream_size(void){return sizeof(P4Stream);}
size_t p4_stream_alignment(void){return _Alignof(P4Stream);}

static bool config_equal(const TrajectoryConfig *a,const TrajectoryConfig *b){
    for(unsigned i=0;i<3;i++)if(a->min[i]!=b->min[i]||a->max[i]!=b->max[i]||a->max_speed[i]!=b->max_speed[i]||
       a->kv[i]!=b->kv[i]||a->max_error[i]!=b->max_error[i]||a->tracking_tolerance[i]!=b->tracking_tolerance[i]||
       a->tolerance[i]!=b->tolerance[i]||a->acceleration[i]!=b->acceleration[i]||a->deceleration[i]!=b->deceleration[i]||
       a->position_epsilon[i]!=b->position_epsilon[i])return false;
    return a->z_guard==b->z_guard;
}

P4Stream *p4_stream_init(void *memory,size_t bytes,const P4StreamConfig *config){
    if(!memory||bytes<sizeof(P4Stream)||(uintptr_t)memory%_Alignof(P4Stream)||!config||!config->id||!config->epoch||
       !config->limits_revision||!config->motion_count||config->motion_count>8192U||!config->get_segment||
       !isfinite(config->override_percent)||config->override_percent<1.||config->override_percent>100.||
       config->override_revision>TRAJECTORY_MAX_OVERRIDE_REVISION||trajectory_config_valid(&config->config,config->acceleration,config->deceleration))return NULL;
    P4Stream *s=memory;
    memset(s,0,sizeof(*s));
    s->config=*config;
    s->budget=fmin(config->acceleration,config->deceleration);
    s->next_event_boundary=config->motion_count;
    s->run=(P4StreamSnapshot){.id=config->id,.epoch=config->epoch,.limits_revision=config->limits_revision,
        .motion_count=config->motion_count,.accel=config->acceleration,.decel=config->deceleration,.fault_axis=-1,
        .override_revision=config->override_revision,.override_applied_revision=config->override_revision,
        .override_requested_percent=config->override_percent,.override_percent=config->override_percent};
    atomic_init(&s->write_index,0);
    atomic_init(&s->read_index,0);
    atomic_init(&s->published_generation,0);
    atomic_init(&s->cancelled,false);
    atomic_init(&s->preflight_complete,false);
    atomic_init(&s->ready,false);
    atomic_init(&s->producer_done,false);
    atomic_init(&s->producer_busy,false);
    atomic_init(&s->producer_failed,false);
    atomic_init(&s->total_known,false);
    return s;
}

bool p4_stream_binding_matches(const P4Stream *s,uint64_t id,uint64_t epoch,uint64_t revision,const TrajectoryConfig *config){
    return s&&config&&!atomic_load_explicit(&s->cancelled,memory_order_acquire)&&s->config.id==id&&s->config.epoch==epoch&&
        s->config.limits_revision==revision&&config_equal(&s->config.config,config);
}
bool p4_stream_start_position(const P4Stream *s,double position[3]){
    if(!s||!position||!atomic_load_explicit(&s->ready,memory_order_acquire)||atomic_load_explicit(&s->cancelled,memory_order_acquire))return false;
    memcpy(position,s->start,sizeof(s->start));
    return true;
}
bool p4_stream_start_matches(const P4Stream *s,const double actual[3]){
    double start[3];
    if(!actual||!p4_stream_start_position(s,start))return false;
    const TrajectoryConfig *c=&s->config.config;
    for(unsigned i=0;i<3;i++)if(!isfinite(actual[i])||fabs(actual[i]-start[i])>
       (c->min[i]==c->max[i]?c->position_epsilon[i]:.01)||
       (c->position_epsilon[i]>0.&&(actual[i]<c->min[i]-c->position_epsilon[i]||actual[i]>c->max[i]+c->position_epsilon[i])))return false;
    return true;
}

int p4_stream_prepare_step(P4Stream *s,unsigned budget){
    if(!s)return -1;
    atomic_store_explicit(&s->producer_busy,true,memory_order_release);
    const bool ready=atomic_load_explicit(&s->ready,memory_order_relaxed);
    unsigned write=atomic_load_explicit(&s->write_index,memory_order_relaxed);
    if(budget>32)budget=32;
    while(budget--&&!s->plan.finished&&!atomic_load_explicit(&s->producer_failed,memory_order_relaxed)&&
          !atomic_load_explicit(&s->cancelled,memory_order_acquire)){
        const unsigned read=atomic_load_explicit(&s->read_index,memory_order_acquire);
        P4StreamPoint *point=write-read<FIFO_CAPACITY?&s->fifo[write&(FIFO_CAPACITY-1U)]:NULL;
        int result=p4_stream_plan_step(&s->plan,&s->config,point);
        if(result<0){
            s->producer_error=s->plan.error;
            atomic_store_explicit(&s->producer_failed,true,memory_order_release);
            break;
        }
        if(result>0)atomic_store_explicit(&s->write_index,++write,memory_order_release);
    }
    if(s->plan.preflight_complete)atomic_store_explicit(&s->preflight_complete,true,memory_order_release);
    atomic_store_explicit(&s->published_generation,s->plan.published_generation,memory_order_release);
    if(!atomic_load_explicit(&s->total_known,memory_order_relaxed)&&isfinite(s->plan.total)&&s->plan.total>0.){
        s->nominal_total=s->plan.total;
        atomic_store_explicit(&s->total_known,true,memory_order_release);
    }
    const bool cancelled=atomic_load_explicit(&s->cancelled,memory_order_acquire);
    const bool failed=atomic_load_explicit(&s->producer_failed,memory_order_relaxed);
    if(!cancelled&&!failed&&!ready&&s->plan.preflight_complete&&(write>=FIFO_PREFILL||s->plan.finished)){
        memcpy(s->start,s->plan.start,sizeof(s->start));
        memcpy(s->end,s->plan.end,sizeof(s->end));
        atomic_store_explicit(&s->ready,true,memory_order_release);
    }
    if(s->plan.finished||cancelled||failed)atomic_store_explicit(&s->producer_done,true,memory_order_release);
    const int result=cancelled||failed?-1:atomic_load_explicit(&s->ready,memory_order_relaxed)?1:0;
    atomic_store_explicit(&s->producer_busy,false,memory_order_release);
    return result;
}
bool p4_stream_producer_done(const P4Stream *s){
    return s&&atomic_load_explicit(&s->producer_done,memory_order_acquire)&&!atomic_load_explicit(&s->producer_busy,memory_order_acquire);
}
void p4_stream_cancel(P4Stream *s){if(s)atomic_store_explicit(&s->cancelled,true,memory_order_release);}

static void clear_motion(P4Stream *s){
    s->run.active=s->run.finished=s->run.paused=false;
    s->run.velocity=s->rate=0.;
    memset(s->run.ff,0,sizeof(s->run.ff));
    memset(s->run.output,0,sizeof(s->run.output));
}
static int fail(P4Stream *s,P4Message reason,int axis){
    if(s->run.fault)return -1;
    clear_motion(s);
    s->run.fault=true;
    s->run.fault_axis=axis;
    s->run.error=reason;
    if(axis>=0&&axis<3){s->run.error.axis=axis;s->run.error.fields|=P4_MSG_PARAM_AXIS;}
    p4_stream_cancel(s);
    return -1;
}
void p4_stream_abort(P4Stream *s,P4Message reason){
    if(!s)return;
    clear_motion(s);
    s->aborted=true;
    s->run.error=reason.id?reason:p4_message(P4_MSG_CONTROL_EXTERNAL_STOP);
    p4_stream_cancel(s);
}

static const P4StreamPoint *sample(const P4Stream *s,unsigned index){return &s->fifo[index&(FIFO_CAPACITY-1U)];}
static void record_point(P4StreamSnapshot *run,const P4StreamPoint *point){
    if(run->generation!=point->generation)run->windows_consumed++;
    run->generation=run->acknowledged_generation=point->generation;
    run->source_index=point->source_index;
    run->source_line=point->source_line;
    run->piece_index=2U*point->source_index-(point->kind==3?1U:0U);
    run->kind=point->kind;
    run->plane=point->plane;
    run->progress=point->progress;
    run->piece_s=point->piece_s;
    run->limit_reason=point->limit_reason;
    run->requested_feed=point->requested_feed;
    run->effective_feed_cap=point->effective_feed_cap;
    if(run->boundary<point->source_index)run->boundary=point->source_index;
}
int p4_stream_start(P4Stream *s,uint64_t id,const double actual[3]){
    if(!s||!actual||id!=s->config.id||s->run.fault||s->aborted||atomic_load_explicit(&s->cancelled,memory_order_acquire)||
       atomic_load_explicit(&s->producer_failed,memory_order_acquire))return -1;
    if(s->run.ever_started)return 0;
    if(!p4_stream_start_matches(s,actual))return -1;
    record_point(&s->run,sample(s,0));
    memcpy(s->run.target,s->start,sizeof(s->start));
    memcpy(s->run.actual,actual,sizeof(s->run.actual));
    s->run.ever_started=s->run.active=true;
    s->rate=.01*s->run.override_requested_percent;
    return 0;
}
void p4_stream_request_pause(P4Stream *s,bool pause){
    if(!s||s->pause_requested==pause)return;
    s->pause_requested=pause;
    if(!pause)s->run.paused=false;
    if(!s->run.boundary_ready)s->run.quiet=0;
}
void p4_stream_set_boundary(P4Stream *s,unsigned boundary,bool hold){
    if(!s)return;
    s->next_event_boundary=boundary;
    s->hold_events=hold;
    s->run.boundary_hold=hold&&s->run.boundary_wait&&s->run.source_index+1U==boundary;
}
static bool can_override(const P4Stream *s){
    return atomic_load_explicit(&s->ready,memory_order_acquire)&&!atomic_load_explicit(&s->cancelled,memory_order_acquire)&&
        !atomic_load_explicit(&s->producer_failed,memory_order_acquire)&&!s->run.fault&&!s->run.boundary_hold&&
        (!s->run.ever_started||s->run.active);
}
int p4_stream_override(P4Stream *s,uint64_t id,uint64_t epoch,uint64_t limits,uint64_t revision,double percent){
    if(!s||id!=s->config.id||epoch!=s->config.epoch||limits!=s->config.limits_revision||!revision||revision>TRAJECTORY_MAX_OVERRIDE_REVISION||
       !isfinite(percent)||percent<1.||percent>100.||revision<s->run.override_revision||!can_override(s))return -1;
    if(revision==s->run.override_revision)return percent==s->run.override_requested_percent?0:-1;
    s->run.override_revision=revision;
    s->run.override_requested_percent=percent;
    if(!s->run.ever_started||s->run.paused||s->run.boundary_ready){
        s->run.override_percent=percent;
        s->run.override_applied_revision=revision;
    }
    return 0;
}

static double new_rate(const P4Stream *s,const P4StreamPoint *a,const P4StreamPoint *b,double requested,double dt){
    if(s->rate==requested)return requested;
    double delta[3];
    for(unsigned i=0;i<3;i++)delta[i]=b->position[i]-a->position[i];
    /* CPU0 reserves a quarter of the vector acceleration for time scaling.
     * Bound nominal speed over this tick by the sample chord speed plus the
     * largest nominal velocity change across the interpolation interval. */
    const double speed=trajectory_norm(delta)/SAMPLE_SECONDS+s->budget*(dt+SAMPLE_SECONDS);
    const double faster=fmax(s->rate,requested);
    const double step=s->budget*(1.-P4_STREAM_ACCEL_FRACTION*faster)*dt/speed;
    return requested>s->rate?fmin(requested,s->rate+step):fmax(requested,s->rate-step);
}

/* A checked 10 ms max input gap and rate <=1 bound the loop to 11 rows.
 * A stop row is always sampled exactly, even when a tick crosses it. */
static bool advance(P4Stream *s,unsigned *read,unsigned write,double rows){
    double phase=s->fraction+rows;
    unsigned crossed=0;
    while(phase>=1.){
        if(write-*read<=1U)return false;
        ++*read;
        crossed++;
        phase-=1.;
        if(sample(s,*read)->stop){
            phase=0.;
            s->run.boundary_wait=true;
            s->run.boundary_ready=false;
            s->run.quiet=0;
            break;
        }
    }
    if(phase>0.&&write-*read<=1U)return false;
    s->nominal_elapsed+=(crossed+phase-s->fraction)*SAMPLE_SECONDS;
    s->fraction=phase;
    return true;
}
static void interpolated_target(P4StreamSnapshot *run,const P4StreamPoint *a,const P4StreamPoint *b,double phase){
    record_point(run,a);
    for(unsigned axis=0;axis<3;axis++)run->target[axis]=a->position[axis]+phase*(b->position[axis]-a->position[axis]);
    run->progress+=phase*(b->progress-a->progress);
    if(a->source_index==b->source_index&&a->kind==b->kind)run->piece_s+=phase*(b->piece_s-a->piece_s);
}
static bool settle(P4Stream *s,const double actual[3],double dt,bool stopped,bool cruise){
    P4StreamSnapshot *run=&s->run;
    const TrajectoryConfig *c=&s->config.config;
    bool settled=stopped&&s->previous_valid;
    double desired[3];
    for(unsigned i=0;i<3;i++){
        const double tolerance=c->min[i]==c->max[i]?fmin(c->tolerance[i],c->position_epsilon[i]):c->tolerance[i];
        const double deadband=stopped?tolerance:c->tracking_tolerance[i];
        const double correction=fabs(run->following[i])<=deadband?0.:c->kv[i]*run->following[i];
        desired[i]=fmax(-c->max_speed[i],fmin(c->max_speed[i],run->ff[i]+correction));
        settled=settled&&fabs(run->following[i])<=tolerance&&actual[i]==s->previous_actual[i];
    }
    if(!trajectory_project_output(c,s->budget,actual,desired,dt,run->output))return false;
    double end[3],close[3],correction[3];
    for(unsigned i=0;i<3;i++){
        if(!isfinite(run->output[i])||fabs(run->output[i])>c->max_speed[i]+1e-8)return false;
        settled=settled&&fabs(run->output[i])<=1e-9;
        s->previous_actual[i]=actual[i];
        end[i]=actual[i]-s->end[i];
        close[i]=actual[i]-s->start[i];
        correction[i]=run->output[i]-run->ff[i];
    }
    run->endpoint_error=trajectory_norm(end);
    run->closure=trajectory_norm(close);
    const double following=trajectory_norm(run->following),correction_norm=trajectory_norm(correction);
    double normal[3];
    const double along=run->velocity>0.?trajectory_dot(run->following,run->ff)/trajectory_dot(run->ff,run->ff):0.;
    for(unsigned i=0;i<3;i++)normal[i]=run->following[i]-along*run->ff[i];
    const double contour=trajectory_norm(normal);
    if(!isfinite(following)||!isfinite(contour)||!isfinite(correction_norm))run->quality_invalid++;
    else for(unsigned group=0;group<3;group++){
        if((group==1&&stopped)||(group==2&&!cruise))continue;
        TrajectoryQuality *quality=&run->quality[group];
        quality->samples++;
        trajectory_metric_add(&quality->following,following);
        trajectory_metric_add(&quality->contour,contour);
        quality->correction_max=fmax(quality->correction_max,correction_norm);
    }
    s->previous_valid=true;
    run->quiet=settled?run->quiet+1U:0U;
    return true;
}

int p4_stream_step(P4Stream *s,const double actual[3],double dt,bool ready){
    if(!s||!actual||s->run.fault)return -1;
    if(s->aborted)return 0;
    if(atomic_load_explicit(&s->producer_failed,memory_order_acquire))return fail(s,s->producer_error,-1);
    if(atomic_load_explicit(&s->cancelled,memory_order_acquire))return fail(s,p4_message(P4_MSG_CONTROL_STREAM_CANCELLED),-1);
    P4StreamSnapshot *run=&s->run;
    if(!run->active)return 0;
    if(!isfinite(dt)||dt<=0.||dt>.0100000001)return fail(s,p4_message(P4_MSG_CONTROL_CYCLE_GAP),-1);
    const TrajectoryConfig *c=&s->config.config;
    for(unsigned i=0;i<3;i++){
        if(!isfinite(actual[i]))return fail(s,p4_message(P4_MSG_CONTROL_MOTION_INVALID),(int)i);
        if(c->position_epsilon[i]>0.&&(actual[i]<c->min[i]-c->position_epsilon[i]||actual[i]>c->max[i]+c->position_epsilon[i]))
            return fail(s,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),(int)i);
    }
    if(!ready)return run->elapsed>0.?fail(s,p4_message(P4_MSG_CONTROL_DRIVE),-1):0;
    if(run->boundary_ready&&run->boundary_hold)return 0;
    unsigned read=atomic_load_explicit(&s->read_index,memory_order_relaxed);
    const unsigned write=atomic_load_explicit(&s->write_index,memory_order_acquire);
    const P4StreamPoint *a=sample(s,read);
    const P4StreamPoint *b=write-read>1U?sample(s,read+1U):a;
    if(!run->paused)run->elapsed+=dt;
    if(run->boundary_ready&&!s->pause_requested){
        run->boundary_wait=run->boundary_ready=false;
        if(a->final){run->active=false;run->finished=true;return 0;}
    }
    const double wanted=s->pause_requested?0.:.01*run->override_requested_percent;
    double previous_target[3];
    memcpy(previous_target,run->target,sizeof(previous_target));
    if(!run->boundary_wait){
        const double rate=new_rate(s,a,b,wanted,dt);
        const double rows=(s->rate+rate)*.5*dt/SAMPLE_SECONDS;
        if(!advance(s,&read,write,rows))return fail(s,p4_message(P4_MSG_STREAM_UNDERRUN),-1);
        s->rate=rate;
        a=sample(s,read);
        b=s->fraction>0.?sample(s,read+1U):a;
    }else if(s->pause_requested)s->rate=0.;
    interpolated_target(run,a,b,s->fraction);
    run->boundary_hold=s->hold_events&&run->boundary_wait&&run->source_index+1U==s->next_event_boundary;
    for(unsigned i=0;i<3;i++){
        run->actual[i]=actual[i];
        run->following[i]=run->target[i]-actual[i];
        if(fabs(run->following[i])>c->max_error[i])return fail(s,p4_message(P4_MSG_CONTROL_FOLLOWING_ERROR),(int)i);
        run->ff[i]=(run->target[i]-previous_target[i])/dt;
    }
    run->velocity=trajectory_norm(run->ff);
    const bool stopped=(run->boundary_wait||s->rate==0.)&&run->velocity==0.;
    if(!settle(s,actual,dt,stopped,a->cruise&&!s->pause_requested))return fail(s,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),-1);
    if(run->quiet>=5U){
        if(run->boundary_wait){
            run->boundary_ready=true;
            run->boundary=run->source_index+1U;
            if(a->final&&!run->boundary_hold&&!s->pause_requested){run->active=false;run->finished=true;}
        }
        if(s->pause_requested)run->paused=true;
    }
    if(!s->pause_requested||run->paused){
        run->override_percent=run->paused?run->override_requested_percent:100.*s->rate;
        if(run->paused||s->rate==wanted){
            run->override_percent=run->override_requested_percent;
            run->override_applied_revision=run->override_revision;
        }
    }
    run->effective_feed_cap*=.01*run->override_percent;
    atomic_store_explicit(&s->read_index,read,memory_order_release);
    return 0;
}

void p4_stream_snapshot(const P4Stream *s,P4StreamSnapshot *out){
    if(!out)return;
    if(!s){memset(out,0,sizeof(*out));return;}
    *out=s->run;
    out->preflight_complete=atomic_load_explicit(&s->preflight_complete,memory_order_acquire);
    out->cancelled=atomic_load_explicit(&s->cancelled,memory_order_acquire);
    out->producer_busy=atomic_load_explicit(&s->producer_busy,memory_order_acquire);
    out->producer_done=p4_stream_producer_done(s);
    out->published_generation=atomic_load_explicit(&s->published_generation,memory_order_acquire);
    const bool failed=atomic_load_explicit(&s->producer_failed,memory_order_acquire);
    if(failed&&!out->error.id)out->error=s->producer_error;
    out->ready=atomic_load_explicit(&s->ready,memory_order_acquire)&&!out->ever_started&&!out->fault&&!failed&&!out->cancelled;
    if(out->ready){
        record_point(out,sample(s,0));
        out->windows_consumed=0;
        memcpy(out->target,s->start,sizeof(s->start));
    }
    out->at_boundary=!out->ever_started||out->boundary_ready||out->finished;
    out->can_override=can_override(s);
    out->total_known=atomic_load_explicit(&s->total_known,memory_order_acquire);
    out->nominal_elapsed=s->nominal_elapsed;
    out->nominal_total=out->total_known?s->nominal_total:NAN;
    const double remaining=out->total_known?fmax(0.,out->nominal_total-out->nominal_elapsed):NAN;
    out->total=out->elapsed+remaining/(.01*out->override_requested_percent);
    const unsigned read=atomic_load_explicit(&s->read_index,memory_order_relaxed);
    const unsigned write=atomic_load_explicit(&s->write_index,memory_order_acquire);
    if(write!=read)out->buffered_seconds=fmax(0.,(write-read-1U-s->fraction)*SAMPLE_SECONDS);
}
