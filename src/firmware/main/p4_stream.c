/* Private small instantiation of the proven kernel. No small TrajectoryState
 * crosses this translation unit; public geometry/config PODs are identical.
 * Default Pi storage and all original kernel functions remain unchanged.
 */
#define TRAJECTORY_MAX_SEGMENTS 64U
#define TrajectoryState P4WindowKernel
#include "p4_stream.h"
#include "p4_portable_messages.h"
#undef TrajectoryState
#include <stdatomic.h>
#include <stddef.h>
#include <limits.h>

enum { SLOT_FREE,SLOT_BUILDING,SLOT_CURRENT,SLOT_PUBLISHED };
enum { BUILD_PREFLIGHT,BUILD_FIRST,BUILD_NEXT,BUILD_OVERRIDE };
enum { LOAD,PREPARE,SCALE_BEGIN,SCALE,NODES,BACKWARD,FORWARD,PROFILES,FINISH };
enum { ERR_NONE,ERR_SOURCE,ERR_GEOMETRY,ERR_DENSITY,ERR_ENTRY,ERR_GENERATION,ERR_PREPARE };
typedef struct {
    P4WindowKernel plan;
    unsigned base,count,first,seam,seam_global;
    unsigned generation,parent,serial;
    double first_s,entry,percent,duration,elapsed_origin;
    uint64_t revision;
    bool final,missed;
    atomic_uint state;
} P4StreamWindow;
typedef struct {
    unsigned slot,mode,phase,index,base,count,first_global;
    unsigned parent,serial,first,back_index;
    bool blend,has_expected;
    double first_s,entry,origin,percent;
    uint64_t revision;
    TrajectoryCurve expected;
    double before[30];unsigned before_count;
} P4StreamBuild;
typedef struct {
    unsigned parent,source;bool blend,before;
    double s,origin,percent;
    uint64_t revision;
    TrajectoryCurve expected;
} P4StreamOverride;
struct P4Stream {
    P4StreamConfig config;
    P4StreamWindow window[3];
    P4StreamBuild build;
    P4StreamOverride change;
    atomic_uint serial,cancelled,producer_done,producer_busy,producer_error;
    atomic_uint initial_ready,preflight_complete,current,published,published_generation,acknowledged_generation;
    atomic_uint override_pending,override_mailbox; /* 0empty,1writer,2ready,3reader,4consumer */
    unsigned generation,preflight_base,windows_consumed;
    bool building,first_saved,preflight_done,started,fault,finished,aborted;
    unsigned boundary_limit;bool hold_events;
    P4Message error,prepare_reason;int fault_axis;
    uint64_t override_revision,override_applied_revision;
    double requested_percent,applied_percent,start[3],end[3];
};

static P4Message producer_error(unsigned error){
    switch(error){case ERR_SOURCE:return p4_message(P4_MSG_STREAM_SOURCE);case ERR_GEOMETRY:return p4_message(P4_MSG_STREAM_GEOMETRY);
    case ERR_DENSITY:return p4_message(P4_MSG_STREAM_SEGMENT_DENSITY);case ERR_ENTRY:return p4_message(P4_MSG_STREAM_ENTRY);
    case ERR_GENERATION:return p4_message(P4_MSG_STREAM_GENERATION);default:return p4_message(P4_MSG_STREAM_PREPARE);}
}
static P4Message producer_reason(const P4Stream *s,unsigned error){return s->prepare_reason.id?s->prepare_reason:producer_error(error);}
static bool config_equal(const TrajectoryConfig *a,const TrajectoryConfig *b){
    for(unsigned i=0;i<3;i++)if(a->min[i]!=b->min[i]||a->max[i]!=b->max[i]||a->max_speed[i]!=b->max_speed[i]||
       a->kv[i]!=b->kv[i]||a->max_error[i]!=b->max_error[i]||a->tracking_tolerance[i]!=b->tracking_tolerance[i]||
       a->tolerance[i]!=b->tolerance[i]||a->acceleration[i]!=b->acceleration[i]||a->deceleration[i]!=b->deceleration[i]||
       a->position_epsilon[i]!=b->position_epsilon[i])return false;
    return a->z_guard==b->z_guard;
}
size_t p4_stream_size(void){return sizeof(P4Stream);}
size_t p4_stream_alignment(void){return _Alignof(P4Stream);}
bool p4_stream_binding_matches(const P4Stream *s,uint64_t id,uint64_t epoch,uint64_t revision,const TrajectoryConfig *config){
    return s&&config&&!atomic_load_explicit(&s->cancelled,memory_order_acquire)&&s->config.id==id&&s->config.epoch==epoch&&
        s->config.limits_revision==revision&&config_equal(&s->config.config,config);
}
bool p4_stream_start_matches(const P4Stream *s,const double actual[3]){
    if(!s||!actual||!atomic_load_explicit(&s->initial_ready,memory_order_acquire)||atomic_load_explicit(&s->cancelled,memory_order_acquire))return false;
    const TrajectoryConfig *c=&s->config.config;
    for(unsigned i=0;i<3;i++)if(!isfinite(actual[i])||fabs(actual[i]-s->start[i])>
       (c->min[i]==c->max[i]?c->position_epsilon[i]:.01)||
       (c->position_epsilon[i]>0.&&(actual[i]<c->min[i]-c->position_epsilon[i]||actual[i]>c->max[i]+c->position_epsilon[i])))return false;
    return true;
}
bool p4_stream_start_position(const P4Stream *s,double position[3]){
    if(!s||!position||!atomic_load_explicit(&s->initial_ready,memory_order_acquire)||atomic_load_explicit(&s->cancelled,memory_order_acquire))return false;
    memcpy(position,s->start,sizeof(s->start));return true;
}
P4Stream *p4_stream_init(void *memory,size_t bytes,const P4StreamConfig *config){
    if(!memory||bytes<sizeof(P4Stream)||(uintptr_t)memory%_Alignof(P4Stream)||!config||!config->id||!config->epoch||
       !config->limits_revision||!config->motion_count||config->motion_count>8192U||!config->get_segment||
       !isfinite(config->override_percent)||config->override_percent<1.||config->override_percent>100.||
       config->override_revision>TRAJECTORY_MAX_OVERRIDE_REVISION||trajectory_config_valid(&config->config,config->acceleration,config->deceleration))return NULL;
    P4Stream *s=memory;memset(s,0,sizeof(*s));s->config=*config;s->error=p4_message(P4_MSG_NONE);s->fault_axis=-1;
    s->requested_percent=s->applied_percent=config->override_percent;
    s->override_revision=s->override_applied_revision=config->override_revision;s->boundary_limit=config->motion_count;
    atomic_init(&s->serial,1);atomic_init(&s->cancelled,0);atomic_init(&s->producer_done,0);atomic_init(&s->producer_busy,0);
    atomic_init(&s->producer_error,0);atomic_init(&s->initial_ready,0);atomic_init(&s->preflight_complete,0);
    atomic_init(&s->current,0);atomic_init(&s->published,0);atomic_init(&s->published_generation,0);atomic_init(&s->acknowledged_generation,0);
    atomic_init(&s->override_pending,0);atomic_init(&s->override_mailbox,0);
    for(unsigned i=0;i<3;i++)atomic_init(&s->window[i].state,SLOT_FREE);
    return s;
}
static void build_error(P4Stream *s,unsigned code){
    if(s->building)atomic_store_explicit(&s->window[s->build.slot].state,SLOT_FREE,memory_order_release);
    s->building=false;atomic_store_explicit(&s->producer_error,code,memory_order_release);
    atomic_store_explicit(&s->producer_done,1,memory_order_release);
}
static bool curve_equal(const TrajectoryCurve *a,const TrajectoryCurve *b){
    if(a->kind!=b->kind||a->plane!=b->plane||a->stop_after!=b->stop_after||a->sweep!=b->sweep||a->radius!=b->radius||
       a->angle!=b->angle||a->axial!=b->axial||a->length!=b->length||a->curvature!=b->curvature)return false;
    return !memcmp(a->start,b->start,sizeof(a->start))&&!memcmp(a->end,b->end,sizeof(a->end))&&
        !memcmp(a->center,b->center,sizeof(a->center))&&!memcmp(a->control,b->control,sizeof(a->control))&&
        !memcmp(a->lut,b->lut,sizeof(a->lut))&&!memcmp(a->tangent_max,b->tangent_max,sizeof(a->tangent_max));
}
static bool begin_build(P4Stream *s,unsigned slot,unsigned mode,unsigned base,unsigned first,double first_s,double entry,double origin,
                        bool blend,unsigned parent,unsigned serial,double percent,uint64_t revision,const TrajectoryCurve *expected){
    if(slot>=3||base>=s->config.motion_count)return false;
    unsigned free_state=SLOT_FREE;
    if(!atomic_compare_exchange_strong_explicit(&s->window[slot].state,&free_state,SLOT_BUILDING,memory_order_acq_rel,memory_order_acquire))return false;
    P4StreamBuild *b=&s->build;memset(b,0,sizeof(*b));b->slot=slot;b->mode=mode;b->base=base;
    b->count=s->config.motion_count-base;if(b->count>P4_STREAM_WINDOW_SEGMENTS)b->count=P4_STREAM_WINDOW_SEGMENTS;
    b->first_global=first;b->first_s=first_s;b->entry=entry;b->origin=origin;b->blend=blend;b->parent=parent;b->serial=serial;
    b->percent=percent;b->revision=revision;if(expected){b->expected=*expected;b->has_expected=true;}
    P4WindowKernel *p=&s->window[slot].plan;
    memset(p,0,offsetof(P4WindowKernel,node));
    if(trajectory_begin(p,s->config.id,b->count,s->config.config,s->config.acceleration,s->config.deceleration)<0){
        atomic_store_explicit(&s->window[slot].state,SLOT_FREE,memory_order_release);return false;
    }
    s->building=true;return true;
}
static unsigned free_slot(P4Stream *s,unsigned except){for(unsigned i=0;i<3;i++)if(i!=except&&atomic_load_explicit(&s->window[i].state,memory_order_acquire)==SLOT_FREE)return i;return 3;}
static void discard_published(P4Stream *s){
    unsigned token=atomic_exchange_explicit(&s->published,0,memory_order_acq_rel);
    if(token)atomic_store_explicit(&s->window[token-1].state,SLOT_FREE,memory_order_release);
}
static bool schedule(P4Stream *s){
    const unsigned serial=atomic_load_explicit(&s->serial,memory_order_acquire);
    if(!s->preflight_done){
        unsigned slot=s->first_saved?2:0;
        return begin_build(s,slot,BUILD_PREFLIGHT,s->preflight_base,s->preflight_base,0.,0.,0.,false,0,serial,100.,0,NULL);
    }
    if(!atomic_load_explicit(&s->initial_ready,memory_order_acquire)){
        /* First window was already checked at 100%; only the requested speed
         * envelope remains. It is still private, never visible to CPU1. */
        P4StreamBuild *b=&s->build;memset(b,0,sizeof(*b));b->slot=0;b->mode=BUILD_FIRST;b->phase=SCALE_BEGIN;
        b->count=s->window[0].plan.count;b->percent=s->config.override_percent;b->revision=s->config.override_revision;b->serial=serial;
        s->building=true;return true;
    }
    if(atomic_load_explicit(&s->override_pending,memory_order_acquire)){
        unsigned published=atomic_load_explicit(&s->published,memory_order_acquire);
        if(published&&s->window[published-1].serial==serial)return false;
        discard_published(s);unsigned slot=free_slot(s,atomic_load_explicit(&s->current,memory_order_acquire));if(slot==3)return false;
        unsigned mailbox=2;
        if(!atomic_compare_exchange_strong_explicit(&s->override_mailbox,&mailbox,3,memory_order_acq_rel,memory_order_acquire))return false;
        P4StreamOverride r=s->change;
        atomic_store_explicit(&s->override_mailbox,2,memory_order_release);
        unsigned base=r.source?r.source-1:0;
        return begin_build(s,slot,BUILD_OVERRIDE,base,r.source,r.s,0.,r.origin,r.blend,r.parent,serial,r.percent,r.revision,&r.expected);
    }
    if(atomic_load_explicit(&s->published,memory_order_acquire))return false;
    const unsigned current_index=atomic_load_explicit(&s->current,memory_order_acquire);
    P4StreamWindow *current=&s->window[current_index];
    if(current->final){atomic_store_explicit(&s->producer_done,1,memory_order_release);return false;}
    unsigned slot=free_slot(s,current_index);if(slot==3)return false;
    unsigned anchor=current->seam_global;
    const TrajectoryCurve *curve=&current->plan.pieces[current->seam];
    if(!begin_build(s,slot,BUILD_NEXT,anchor-1,anchor,0.,current->plan.node[current->seam],curve->distance,false,
                    current->generation,serial,current->percent,current->revision,curve))return false;
    P4StreamBuild *b=&s->build;unsigned first=current->seam>30?current->seam-30:0;
    for(unsigned i=first;i<current->seam;i++)b->before[b->before_count++]=current->plan.pieces[i].length/current->plan.pieces[i].limit;
    return true;
}
static bool locate_first(P4Stream *s){
    P4StreamBuild *b=&s->build;P4WindowKernel *p=&s->window[b->slot].plan;
    for(unsigned i=0;i<p->piece_count;i++)if(p->pieces[i].source_index+b->base==b->first_global&&(p->pieces[i].kind==3)==b->blend){
        b->first=i;
        if(b->has_expected&&!curve_equal(&p->pieces[i],&b->expected))return false;
        return b->first_s>=0.&&b->first_s<p->pieces[i].length;
    }
    return false;
}
static bool density_seam(const P4StreamBuild *b,const P4WindowKernel *p){
    /* The source preflight uses 64-segment windows with stride31. Every31
     * consecutive pieces plus both blend neighbours fit in one such window.
     * This additional certificate covers the actual published seam, including
     * its preserved prefix. Nothing relaxes the original 31-piece guard. */
    if(!b->before_count)return true;
    double times[61];unsigned n=0;
    for(unsigned i=0;i<b->before_count;i++)times[n++]=b->before[i];
    for(unsigned i=b->first;i<p->piece_count&&n<b->before_count+31;i++)times[n++]=p->pieces[i].length/p->pieces[i].limit;
    for(unsigned i=30;i<n;i++){double time=0.;for(unsigned j=i-30;j<=i;j++)time+=times[j];if(time<=.010000001)return false;}
    return true;
}
static bool finish_window(P4Stream *s){
    P4StreamBuild *b=&s->build;P4StreamWindow *w=&s->window[b->slot];P4WindowKernel *p=&w->plan;
    if(!density_seam(b,p)){build_error(s,ERR_DENSITY);return false;}
    if(s->generation==UINT_MAX){build_error(s,ERR_GENERATION);return false;}
    w->base=b->base;w->count=b->count;w->first=b->first;w->first_s=b->first_s;w->entry=b->entry;w->percent=b->percent;
    w->revision=b->revision;w->parent=b->parent;w->serial=b->serial;w->generation=++s->generation;
    w->duration=p->total;w->elapsed_origin=0.;
    w->final=b->base+b->count==s->config.motion_count;w->missed=false;
    w->seam=p->piece_count;w->seam_global=s->config.motion_count;
    const unsigned target=b->first_global+P4_STREAM_WINDOW_SEGMENTS/2-1;
    for(unsigned i=b->first+1;i<p->piece_count;i++)if(p->pieces[i].kind!=3&&p->pieces[i].source_index+b->base>=target){w->seam=i;w->seam_global=p->pieces[i].source_index+b->base;break;}
    if(!w->final&&w->seam==p->piece_count){build_error(s,ERR_GEOMETRY);return false;}
    p->piece_index=b->first;p->piece_s=b->first_s;p->progress=b->origin+b->first_s;p->profile_valid=false;
    p->override_percent=p->override_requested_percent=b->percent;p->override_revision=p->override_applied_revision=b->revision;
    if(b->mode==BUILD_FIRST){
        atomic_store_explicit(&w->state,SLOT_CURRENT,memory_order_release);
        atomic_store_explicit(&s->acknowledged_generation,w->generation,memory_order_release);
        atomic_store_explicit(&s->initial_ready,1,memory_order_release);
    }else{
        unsigned current=atomic_load_explicit(&s->current,memory_order_acquire);
        if(b->serial!=atomic_load_explicit(&s->serial,memory_order_acquire)||atomic_load_explicit(&s->cancelled,memory_order_acquire)||
           s->window[current].generation!=b->parent){
            atomic_store_explicit(&w->state,SLOT_FREE,memory_order_release);s->building=false;return false;
        }
        atomic_store_explicit(&w->state,SLOT_PUBLISHED,memory_order_release);
        atomic_store_explicit(&s->published_generation,w->generation,memory_order_release);
        atomic_store_explicit(&s->published,b->slot+1,memory_order_release);
    }
    s->building=false;
    if(w->final)atomic_store_explicit(&s->producer_done,1,memory_order_release);
    return true;
}
static bool build_one(P4Stream *s){
    P4StreamBuild *b=&s->build;P4WindowKernel *p=&s->window[b->slot].plan;
    if(b->phase==LOAD){
        TrajectorySegment segment;
        if(!s->config.get_segment(s->config.source,b->base+b->index,&segment)){build_error(s,ERR_SOURCE);return false;}
        /* Endpoint identity is immutable after initial publication. Later
         * overlapping windows may reload these segments while CPU1 reads the
         * endpoint quality fields; never rewrite even identical doubles. */
        if(b->mode==BUILD_PREFLIGHT&&b->base+b->index==0)memcpy(s->start,segment.start,sizeof(s->start));
        if(b->mode==BUILD_PREFLIGHT&&b->base+b->index+1==s->config.motion_count)memcpy(s->end,segment.end,sizeof(s->end));
        if(trajectory_append(p,s->config.id,b->index,segment)<0){s->prepare_reason=p4_message_from_portable(p->error);build_error(s,ERR_PREPARE);return false;}
        if(++b->index==b->count){if(trajectory_commit(p,s->config.id)<0){s->prepare_reason=p4_message_from_portable(p->error);build_error(s,ERR_PREPARE);return false;}b->phase=PREPARE;}
    }else if(b->phase==PREPARE){
        /* Preflight needs analytic sources/junctions/pieces and density, not a
         * discarded full-source velocity plan. Skip only node/lookahead/time
         * passes3..6; the normal rolling build uses the unchanged full passes.
         * The retained first window gets its actual profile after preflight. */
        if(b->mode==BUILD_PREFLIGHT&&p->prepare_phase==3){p->prepare_phase=7;p->prepare_index=0;}
        int result=trajectory_prepare_step(p,1);
        if(result<0){s->prepare_reason=p4_message_from_portable(p->error);build_error(s,!strcmp(p->error,"segment-density")?ERR_DENSITY:ERR_GEOMETRY);return false;}
        if(result==1){
            if(b->mode==BUILD_PREFLIGHT){
                if(!s->first_saved){s->first_saved=true;}
                else atomic_store_explicit(&s->window[b->slot].state,SLOT_FREE,memory_order_release);
                if(b->base+b->count==s->config.motion_count){s->preflight_done=true;atomic_store_explicit(&s->preflight_complete,1,memory_order_release);}
                else s->preflight_base=b->base+P4_STREAM_WINDOW_SEGMENTS/2-1;
                s->building=false;
            }else b->phase=SCALE_BEGIN;
        }
    }else if(b->phase==SCALE_BEGIN){
        if(b->percent!=100.){
            if(trajectory_override(p,p->id,1,b->percent)<0){s->prepare_reason=p4_message_from_portable(p->override_error);build_error(s,ERR_PREPARE);return false;}b->phase=SCALE;
        }else b->phase=NODES;
        b->index=0;
    }else if(b->phase==SCALE){
        int result=trajectory_override_prepare_step(p,1);if(result<0){s->prepare_reason=p4_message_from_portable(p->error);build_error(s,ERR_PREPARE);return false;}
        if(result==1){b->phase=NODES;b->index=0;}
    }else if(b->phase==NODES){
        if(!b->index&&!locate_first(s)){build_error(s,ERR_ENTRY);return false;}
        unsigned i=b->first+b->index;
        p->node[i]=i==b->first?b->entry:i==p->piece_count||p->pieces[i-1].stop_after?0.:fmin(p->pieces[i-1].limit,p->pieces[i].limit);
        if(++b->index>p->piece_count-b->first){b->phase=BACKWARD;b->index=p->piece_count;}
    }else if(b->phase==BACKWARD){
        unsigned i=--b->index;double length=p->pieces[i].length-(i==b->first?b->first_s:0.);
        double reachable=hypot(p->node[i+1],sqrt(p->budget*length));
        if(i==b->first){if(b->entry>reachable+1e-8||b->entry>p->pieces[i].limit+1e-8){build_error(s,ERR_ENTRY);return false;}}
        else p->node[i]=fmin(p->node[i],reachable);
        if(i==b->first){b->phase=FORWARD;b->index=b->first;}
    }else if(b->phase==FORWARD){
        unsigned i=b->index;double length=p->pieces[i].length-(i==b->first?b->first_s:0.);
        p->node[i+1]=fmin(p->node[i+1],hypot(p->node[i],sqrt(p->budget*length)));
        if(++b->index==p->piece_count){b->phase=PROFILES;b->index=b->first;p->length=p->total=p->peak=p->max_feed=0.;}
    }else if(b->phase==PROFILES){
        unsigned i=b->index;TrajectoryCurve *c=&p->pieces[i];double length=c->length-(i==b->first?b->first_s:0.);
        c->vin=p->node[i];c->vout=p->node[i+1];c->distance=b->origin+p->length;
        /* distance denotes the original piece start even for a paused cursor. */
        if(i>b->first)c->distance+=b->first_s;
        trajectory_profile_values(length,c->vin,c->vout,c->limit,p->budget*.5,&c->peak,&c->ta,&c->tc,&c->td);
        c->total=c->ta+c->tc+c->td;p->length+=length;p->total+=c->total;p->peak=fmax(p->peak,c->peak);p->max_feed=fmax(p->max_feed,c->limit);
        if(!isfinite(p->total)||c->total<=0.){build_error(s,ERR_GEOMETRY);return false;}
        if(++b->index==p->piece_count)b->phase=FINISH;
    }else return finish_window(s);
    return true;
}
int p4_stream_prepare_step(P4Stream *s,unsigned budget){
    if(!s)return -1;
    atomic_store_explicit(&s->producer_busy,1,memory_order_release);
    if(budget>32)budget=32;
    while(budget--){
        if(atomic_load_explicit(&s->cancelled,memory_order_acquire)){
            if(s->building){atomic_store_explicit(&s->window[s->build.slot].state,SLOT_FREE,memory_order_release);s->building=false;}
            atomic_store_explicit(&s->producer_done,1,memory_order_release);break;
        }
        if(atomic_load_explicit(&s->producer_error,memory_order_acquire))break;
        if(s->building&&s->build.serial!=atomic_load_explicit(&s->serial,memory_order_acquire)){
            atomic_store_explicit(&s->window[s->build.slot].state,SLOT_FREE,memory_order_release);s->building=false;
        }
        if(!s->building&&!schedule(s))break;
        if(!build_one(s)&&atomic_load_explicit(&s->producer_error,memory_order_acquire))break;
    }
    atomic_store_explicit(&s->producer_busy,0,memory_order_release);
    if(atomic_load_explicit(&s->cancelled,memory_order_acquire)||atomic_load_explicit(&s->producer_error,memory_order_acquire))return -1;
    return atomic_load_explicit(&s->initial_ready,memory_order_acquire)?1:0;
}
bool p4_stream_producer_done(const P4Stream *s){return s&&atomic_load_explicit(&s->producer_done,memory_order_acquire)&&!atomic_load_explicit(&s->producer_busy,memory_order_acquire);}
static P4WindowKernel *live(P4Stream *s){return &s->window[atomic_load_explicit(&s->current,memory_order_acquire)].plan;}
static int fail(P4Stream *s,P4Message reason,int axis){
    if(s->fault)return -1;
    s->fault=true;s->finished=false;s->fault_axis=axis;s->error=reason;if(axis>=0&&axis<3){s->error.axis=axis;s->error.fields|=P4_MSG_PARAM_AXIS;};
    trajectory_fail(live(s),"external-stop",axis);p4_stream_cancel(s);return -1;
}
void p4_stream_cancel(P4Stream *s){if(s)atomic_store_explicit(&s->cancelled,1,memory_order_release);}
void p4_stream_abort(P4Stream *s,P4Message reason){
    if(!s)return;
    p4_stream_cancel(s);s->aborted=true;s->finished=false;s->error=reason.id?reason:p4_message(P4_MSG_CONTROL_EXTERNAL_STOP);trajectory_abort(live(s),"external-stop");
}
int p4_stream_start(P4Stream *s,uint64_t id,const double actual[3]){
    if(!s||!actual)return -1;
    if(s->fault||s->aborted||atomic_load_explicit(&s->cancelled,memory_order_acquire))return -1;
    if(s->started)return id==s->config.id?0:-1;
    if(!atomic_load_explicit(&s->initial_ready,memory_order_acquire)||atomic_load_explicit(&s->override_pending,memory_order_acquire)||id!=s->config.id)return -1;
    if(!p4_stream_start_matches(s,actual))return -1;
    P4WindowKernel *p=live(s);
    if(trajectory_start(p,id,actual)<0)return fail(s,p4_message_from_portable(p->error),p->fault_axis);
    s->started=true;s->windows_consumed=1;return 0;
}
void p4_stream_request_pause(P4Stream *s,bool pause){if(s&&(!atomic_load_explicit(&s->override_pending,memory_order_acquire)||pause))trajectory_request_pause(live(s),pause);}
void p4_stream_set_boundary(P4Stream *s,unsigned boundary,bool hold){if(s){s->boundary_limit=boundary;s->hold_events=hold;}}
static void bind_boundary(P4Stream *s,P4StreamWindow *w){
    P4WindowKernel *p=&w->plan;const TrajectoryCurve *c=&p->pieces[p->piece_index];
    p->boundary_hold=s->hold_events&&c->stop_after&&c->source_index+w->base+1==s->boundary_limit;
}
static bool can_override(P4Stream *s){
    P4WindowKernel *p=live(s);
    if(s->fault||s->aborted||atomic_load_explicit(&s->cancelled,memory_order_acquire)||!atomic_load_explicit(&s->initial_ready,memory_order_acquire)||
       atomic_load_explicit(&s->override_pending,memory_order_acquire)||p->boundary_ready||(p->boundary_wait&&p->boundary_hold))return false;
    bool before=!s->started&&p->ready;
    bool paused=p->active&&p->paused&&p->requested_pause&&p->velocity==0.&&p->quiet>=5;
    if(!before&&!paused)return false;
    for(unsigned i=0;i<3;i++)if(p->output[i]!=0.||p->ff[i]!=0.)return false;
    return true;
}
int p4_stream_override(P4Stream *s,uint64_t id,uint64_t epoch,uint64_t limits,uint64_t revision,double percent){
    if(!s||id!=s->config.id||epoch!=s->config.epoch||limits!=s->config.limits_revision||!revision||revision>TRAJECTORY_MAX_OVERRIDE_REVISION||
       !isfinite(percent)||percent<1.||percent>100.||revision<s->override_revision)return -1;
    if(revision==s->override_revision)return percent==s->requested_percent&&!s->aborted&&!s->fault?0:-1;
    if(!can_override(s))return -1;
    P4StreamWindow *w=&s->window[atomic_load_explicit(&s->current,memory_order_acquire)];P4WindowKernel *p=&w->plan;
    unsigned index=s->started?p->piece_index:w->first;
    unsigned mailbox=0;
    if(!atomic_compare_exchange_strong_explicit(&s->override_mailbox,&mailbox,1,memory_order_acq_rel,memory_order_acquire))return -1;
    P4StreamOverride *r=&s->change;memset(r,0,sizeof(*r));r->parent=w->generation;r->source=w->base+p->pieces[index].source_index;
    r->blend=p->pieces[index].kind==3;r->s=s->started?p->piece_s:0.;r->origin=p->pieces[index].distance;
    r->percent=percent;r->revision=revision;r->expected=p->pieces[index];r->before=!s->started;
    unsigned serial=atomic_load_explicit(&s->serial,memory_order_acquire);
    if(serial==UINT_MAX){atomic_store_explicit(&s->override_mailbox,0,memory_order_release);return -1;}
    s->override_revision=revision;s->requested_percent=percent;
    atomic_store_explicit(&s->producer_done,0,memory_order_release);
    atomic_store_explicit(&s->override_pending,1,memory_order_release);
    atomic_store_explicit(&s->serial,serial+1,memory_order_release);
    atomic_store_explicit(&s->override_mailbox,2,memory_order_release);return 0;
}
static bool take_window(P4Stream *s,bool override){
    if(override){
        unsigned mailbox=2;
        if(!atomic_compare_exchange_strong_explicit(&s->override_mailbox,&mailbox,4,memory_order_acq_rel,memory_order_acquire))return false;
    }
    /* Claim BEFORE reading any slot data. A producer may discard an obsolete
     * publication after an override/cancel; release/acquire alone would not pin
     * the slot against its subsequent reuse while the consumer reads metadata. */
    unsigned token=atomic_exchange_explicit(&s->published,0,memory_order_acq_rel);
    if(!token){if(override)atomic_store_explicit(&s->override_mailbox,2,memory_order_release);return false;}
    unsigned old_index=atomic_load_explicit(&s->current,memory_order_acquire);P4StreamWindow *old=&s->window[old_index],*next=&s->window[token-1];
    if(next->serial!=atomic_load_explicit(&s->serial,memory_order_acquire)||next->parent!=old->generation||
       next->revision!=s->override_revision||next->percent!=s->requested_percent||
       override!=!!atomic_load_explicit(&s->override_pending,memory_order_acquire)){
        atomic_store_explicit(&next->state,SLOT_FREE,memory_order_release);
        if(override)atomic_store_explicit(&s->override_mailbox,2,memory_order_release);
        return false;
    }
    P4WindowKernel *a=&old->plan,*b=&next->plan;
    if(!override&&a->velocity>next->entry+1e-7){fail(s,p4_message(P4_MSG_STREAM_ENTRY),-1);return false;}
    b->active=a->active;b->ready=a->ready;b->ever_started=a->ever_started;b->requested_pause=a->requested_pause;b->paused=a->paused;
    b->elapsed=a->elapsed;b->velocity=a->velocity;b->previous_valid=a->previous_valid;b->quiet=a->quiet;
    next->elapsed_origin=a->elapsed;
    b->boundary_wait=override?a->boundary_wait:false;b->boundary_ready=false;b->boundary_hold=false;b->profile_valid=false;
    memcpy(b->output,a->output,sizeof(b->output));memcpy(b->ff,a->ff,sizeof(b->ff));memcpy(b->correction,a->correction,sizeof(b->correction));
    memcpy(b->actual,a->actual,sizeof(b->actual));memcpy(b->previous_actual,a->previous_actual,sizeof(b->previous_actual));
    memcpy(b->target,a->target,sizeof(b->target));memcpy(b->following,a->following,sizeof(b->following));
    memcpy(b->quality,a->quality,sizeof(b->quality));b->quality_invalid=a->quality_invalid;b->endpoint_error=a->endpoint_error;b->closure=a->closure;
    atomic_store_explicit(&next->state,SLOT_CURRENT,memory_order_release);
    atomic_store_explicit(&s->current,token-1,memory_order_release);
    atomic_store_explicit(&s->acknowledged_generation,next->generation,memory_order_release);
    atomic_store_explicit(&old->state,SLOT_FREE,memory_order_release);s->windows_consumed++;
    if(override){s->applied_percent=next->percent;s->override_applied_revision=next->revision;
        atomic_store_explicit(&s->override_pending,0,memory_order_release);atomic_store_explicit(&s->override_mailbox,0,memory_order_release);}
    return true;
}
/* Same scalar profile integrator as trajectory_advance, with the sole extra
 * operation: immutable-window adoption exactly at a certified piece start.
 * The total transition budget remains32 across ALL windows in this tick.
 */
static bool advance(P4Stream *s,double dt){
    for(unsigned transitions=0;dt>1e-14;transitions++){
        P4StreamWindow *w=&s->window[atomic_load_explicit(&s->current,memory_order_acquire)];P4WindowKernel *p=&w->plan;
        if(p->piece_index==w->seam&&p->piece_s==0.&&!w->missed){
            if(take_window(s,false)){w=&s->window[atomic_load_explicit(&s->current,memory_order_acquire)];p=&w->plan;}
            else w->missed=true;
        }
        bind_boundary(s,w);
        if(p->boundary_wait||p->paused)return true;
        if(transitions>=32)return false;
        TrajectoryCurve *c=&p->pieces[p->piece_index];
        if(p->requested_pause){
            double a=p->budget*.5,v=p->velocity,t=fmin(dt,v/a),travel=v*t-.5*a*t*t,remaining=c->length-p->piece_s;
            if(travel<remaining-1e-12){p->piece_s+=travel;p->velocity=fmax(0.,v-a*t);return true;}
            double end=sqrt(fmax(0.,v*v-2.*a*remaining)),used=v+end>0.?2.*remaining/(v+end):0.;
            p->piece_s=c->length;p->velocity=end;dt=fmax(0.,dt-used);if(!trajectory_next(p))return false;
        }else{
            if(!p->profile_valid&&!trajectory_profile(p))return false;
            double take=fmin(dt,p->profile_total-p->profile_time);p->profile_time+=take;dt-=take;
            double t=p->profile_time,a=p->budget*.5,distance;
            if(t<p->profile_ta){p->velocity=p->profile_vin+a*t;distance=p->profile_vin*t+.5*a*t*t;}
            else if(t<p->profile_ta+p->profile_tc){p->velocity=p->profile_peak;distance=.5*(p->profile_vin+p->profile_peak)*p->profile_ta+p->profile_peak*(t-p->profile_ta);}
            else{double left=fmax(0.,p->profile_total-t);p->velocity=p->profile_vout+a*left;distance=c->length-p->profile_origin-p->profile_vout*left-.5*a*left*left;}
            p->piece_s=fmin(c->length,p->profile_origin+distance);
            if(t>=p->profile_total-1e-12){p->piece_s=c->length;p->velocity=p->profile_vout;if(!trajectory_next(p))return false;}
        }
    }
    return true;
}
int p4_stream_step(P4Stream *s,const double actual[3],double dt,bool ready){
    if(!s||!actual)return -1;
    if(s->fault)return -1;
    if(s->aborted)return 0;
    unsigned error=atomic_load_explicit(&s->producer_error,memory_order_acquire);if(error)return fail(s,producer_reason(s,error),-1);
    if(atomic_load_explicit(&s->cancelled,memory_order_acquire))return fail(s,p4_message(P4_MSG_CONTROL_STREAM_CANCELLED),-1);
    if(atomic_load_explicit(&s->override_pending,memory_order_acquire)){
        /* Replanning is not a gap/position/drive-guard exemption. The outer
         * controller also keeps its independent two-count held-anchor guard.
         * Keep the confirmed zero output, never run a new profile implicitly. */
        P4WindowKernel *held=live(s);
        if(held->active){
            if(!isfinite(dt)||dt<=0.||dt>.0100000001)return fail(s,p4_message(P4_MSG_CONTROL_CYCLE_GAP),-1);
            if(!ready)return fail(s,p4_message(P4_MSG_CONTROL_DRIVE),-1);
            for(unsigned i=0;i<3;i++){
                if(!isfinite(actual[i]))return fail(s,p4_message(P4_MSG_CONTROL_MOTION_INVALID),(int)i);
                if(held->config.position_epsilon[i]>0.&&(actual[i]<held->config.min[i]-held->config.position_epsilon[i]||
                   actual[i]>held->config.max[i]+held->config.position_epsilon[i]))return fail(s,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),(int)i);
                if(fabs(held->target[i]-actual[i])>held->config.max_error[i])return fail(s,p4_message(P4_MSG_CONTROL_FOLLOWING_ERROR),(int)i);
            }
        }
        take_window(s,true);
        if(atomic_load_explicit(&s->override_pending,memory_order_acquire))return 0;
    }
    P4WindowKernel *p=live(s);if(!p->active)return p->fault?-1:0;
    if(!isfinite(dt)||dt<=0.||dt>.0100000001)return fail(s,p4_message(P4_MSG_CONTROL_CYCLE_GAP),-1);
    for(unsigned i=0;i<3;i++){
        if(!isfinite(actual[i]))return fail(s,p4_message(P4_MSG_CONTROL_MOTION_INVALID),(int)i);
        if(p->config.position_epsilon[i]>0.&&(actual[i]<p->config.min[i]-p->config.position_epsilon[i]||
           actual[i]>p->config.max[i]+p->config.position_epsilon[i]))return fail(s,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),(int)i);
    }
    if(!ready){if(p->elapsed>0.)return fail(s,p4_message(P4_MSG_CONTROL_DRIVE),-1);return 0;}
    /* The legacy program manager did not tick trajectory time/quality while
     * an event held a confirmed boundary. Still validate fresh guards above,
     * then preserve that exact zero-output state until the event releases it. */
    P4StreamWindow *current=&s->window[atomic_load_explicit(&s->current,memory_order_acquire)];
    bind_boundary(s,current);
    if(p->boundary_ready&&p->boundary_hold)return 0;
    if(!p->paused)p->elapsed+=dt;
    if(!advance(s,dt))return fail(s,p4_message(P4_MSG_CONTROL_MOTION_INVALID),-1);
    p=live(s);P4StreamWindow *w=&s->window[atomic_load_explicit(&s->current,memory_order_acquire)];
    const TrajectoryCurve *c=&p->pieces[p->piece_index];double tangent[3];
    if(trajectory_curve_at(c,p->piece_s,p->target,tangent))return fail(s,p4_message(P4_MSG_CONTROL_MOTION_INVALID),-1);
    p->segment_index=c->source_index;p->source_line=c->source_line;p->progress=c->distance+p->piece_s;
    p->requested_feed=c->requested_feed;p->effective_feed_cap=c->limit;p->limit_reason=c->limit_reason;
    bool stopped=p->velocity==0.,settled=stopped;double desired[3];
    for(unsigned i=0;i<3;i++){
        p->actual[i]=actual[i];p->following[i]=p->target[i]-actual[i];
        if(fabs(p->following[i])>p->config.max_error[i])return fail(s,p4_message(P4_MSG_CONTROL_FOLLOWING_ERROR),(int)i);
        double tolerance=p->config.min[i]==p->config.max[i]?fmin(p->config.tolerance[i],p->config.position_epsilon[i]):p->config.tolerance[i];
        double deadband=stopped?tolerance:p->config.tracking_tolerance[i];
        double correction=fabs(p->following[i])<=deadband?0.:p->config.kv[i]*p->following[i];p->ff[i]=tangent[i]*p->velocity;
        desired[i]=fmax(-p->config.max_speed[i],fmin(p->config.max_speed[i],p->ff[i]+correction));
        settled=settled&&fabs(p->following[i])<=tolerance&&p->previous_valid&&actual[i]==p->previous_actual[i];
    }
    if(!trajectory_output(p,desired,dt))return fail(s,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),-1);
    for(unsigned i=0;i<3;i++){
        p->correction[i]=p->output[i]-p->ff[i];
        if(!isfinite(p->output[i])||fabs(p->output[i])>p->config.max_speed[i]+1e-8)return fail(s,p4_message(P4_MSG_CONTROL_SPEED_LIMIT),(int)i);
        settled=settled&&fabs(p->output[i])<=1e-9;p->previous_actual[i]=actual[i];
    }
    double following=trajectory_norm(p->following),along=trajectory_dot(p->following,tangent),normal[3];
    for(unsigned i=0;i<3;i++)normal[i]=p->following[i]-along*tangent[i];
    double contour=trajectory_norm(normal),correction=trajectory_norm(p->correction),end[3],close[3];
    for(unsigned i=0;i<3;i++){end[i]=actual[i]-s->end[i];close[i]=actual[i]-s->start[i];}
    p->endpoint_error=trajectory_norm(end);p->closure=trajectory_norm(close);
    bool cruise=p->profile_valid&&!p->requested_pause&&p->profile_tc>0.&&p->profile_time>=p->profile_ta&&p->profile_time<p->profile_ta+p->profile_tc;
    if(!isfinite(following)||!isfinite(contour)||!isfinite(correction))p->quality_invalid++;
    else for(unsigned group=0;group<3;group++){
        if((group==1&&stopped)||(group==2&&!cruise))continue;
        TrajectoryQuality *q=&p->quality[group];q->samples++;trajectory_metric_add(&q->following,following);trajectory_metric_add(&q->contour,contour);q->correction_max=fmax(q->correction_max,correction);
    }
    p->previous_valid=true;p->quiet=settled?p->quiet+1:0;
    if(p->quiet>=5){
        if(p->boundary_wait){
            if(p->boundary_hold){p->boundary_ready=true;p->quiet=5;}
            else if(p->piece_index+1==p->piece_count){
                if(!w->final)return fail(s,p4_message(P4_MSG_STREAM_UNDERRUN),-1);
                p->active=false;p->finished=true;p->boundary_ready=false;p->error="";s->finished=true;
            }else{p->piece_index++;p->piece_s=0.;p->profile_valid=p->boundary_wait=p->boundary_ready=false;p->quiet=0;}
        }else if(p->requested_pause)p->paused=true;
    }
    return 0;
}
void p4_stream_snapshot(const P4Stream *s,P4StreamSnapshot *out){
    if(!out)return;
    memset(out,0,sizeof(*out));if(!s)return;
    unsigned current=atomic_load_explicit(&s->current,memory_order_acquire);const P4StreamWindow *w=&s->window[current];const P4WindowKernel *p=&w->plan;
    out->id=s->config.id;out->epoch=s->config.epoch;out->limits_revision=s->config.limits_revision;out->motion_count=s->config.motion_count;
    out->generation=w->generation;out->published_generation=atomic_load_explicit(&s->published_generation,memory_order_acquire);
    out->acknowledged_generation=atomic_load_explicit(&s->acknowledged_generation,memory_order_acquire);
    out->preflight_complete=atomic_load_explicit(&s->preflight_complete,memory_order_acquire);
    out->ready=atomic_load_explicit(&s->initial_ready,memory_order_acquire)&&!s->started&&!s->fault&&!s->aborted&&
        !atomic_load_explicit(&s->override_pending,memory_order_acquire)&&!atomic_load_explicit(&s->cancelled,memory_order_acquire);
    out->active=p->active;out->ever_started=s->started;out->paused=p->paused;out->finished=s->finished;out->fault=s->fault;
    out->cancelled=atomic_load_explicit(&s->cancelled,memory_order_acquire);out->producer_busy=atomic_load_explicit(&s->producer_busy,memory_order_acquire);out->producer_done=p4_stream_producer_done(s);
    out->boundary_ready=p->boundary_ready;out->boundary_wait=p->boundary_wait;out->boundary_hold=p->boundary_hold;
    out->at_boundary=!s->started||p->boundary_ready||s->finished;out->quiet=p->quiet;out->windows_consumed=s->windows_consumed;
    if(s->started){const TrajectoryCurve *c=&p->pieces[p->piece_index];unsigned source=w->base+c->source_index;
        out->source_index=source;out->source_line=c->source_line;out->piece_index=2*source-(c->kind==3?1:0);out->kind=c->kind;out->plane=c->plane;}
    out->boundary=!s->started?0:s->finished?s->config.motion_count:out->source_index+(p->boundary_ready?1:0);
    out->accel=s->config.acceleration;out->decel=s->config.deceleration;out->velocity=p->velocity;out->elapsed=p->elapsed;out->progress=p->progress;out->piece_s=p->piece_s;
    out->total_known=w->final&&out->preflight_complete;out->total=out->total_known?w->elapsed_origin+w->duration:NAN;
    out->buffered_seconds=fmax(0.,w->duration-(p->elapsed-w->elapsed_origin));
    out->requested_feed=p->requested_feed;out->effective_feed_cap=p->effective_feed_cap;out->limit_reason=!p->limit_reason||!*p->limit_reason?P4_STREAM_LIMIT_NONE:!strcmp(p->limit_reason,"feed")?P4_STREAM_LIMIT_FEED:!strcmp(p->limit_reason,"axis-speed")?P4_STREAM_LIMIT_AXIS_SPEED:!strcmp(p->limit_reason,"curvature")?P4_STREAM_LIMIT_CURVATURE:P4_STREAM_LIMIT_UNKNOWN;
    memcpy(out->target,p->target,sizeof(out->target));memcpy(out->ff,p->ff,sizeof(out->ff));memcpy(out->output,p->output,sizeof(out->output));
    memcpy(out->actual,p->actual,sizeof(out->actual));memcpy(out->following,p->following,sizeof(out->following));memcpy(out->quality,p->quality,sizeof(out->quality));
    out->quality_invalid=p->quality_invalid;out->endpoint_error=p->endpoint_error;out->closure=p->closure;
    out->override_revision=s->override_revision;out->override_applied_revision=s->override_applied_revision;
    out->override_requested_percent=s->requested_percent;out->override_percent=s->applied_percent;
    out->override_preparing=atomic_load_explicit(&s->override_pending,memory_order_acquire);out->can_override=can_override((P4Stream*)s);
    unsigned producer=atomic_load_explicit(&s->producer_error,memory_order_acquire);
    out->error=s->fault||s->aborted?s->error:producer?producer_reason(s,producer):p4_message(P4_MSG_NONE);out->fault_axis=s->fault_axis;
}
