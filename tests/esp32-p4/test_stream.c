/* Actual bounded C planner/executor; no SDK, I/O, or hardware.
 * cc -std=c11 -O2 -Wall -Wextra -Werror tests/esp32-p4/test_stream.c \
 *    src/firmware/main/p4_stream.c -lm -o /tmp/p4-stream-test
 * /tmp/p4-stream-test
 * Add -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
 * -fno-omit-frame-pointer for the sanitizer run.
 */
#include "../../src/firmware/main/p4_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <limits.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"stream check %u line%d: %s\n",checks,__LINE__,#x);abort();}}while(0)
typedef struct {TrajectorySegment segment[8192];unsigned count,calls,fail_index;bool fail;} Source;
static Source source;
static bool get_segment(void *ctx,unsigned index,TrajectorySegment *out){
    Source *s=ctx;s->calls++;CHECK(index<s->count);
    if(s->fail&&index==s->fail_index)return false;
    *out=s->segment[index];return true;
}
static TrajectoryConfig config(void){
    TrajectoryConfig c={0};
    for(unsigned a=0;a<3;a++){
        c.min[a]=0.;c.max[a]=a==2?125.:400.;c.max_speed[a]=a==2?30.:100.;c.kv[a]=a==2?5.:10.;c.max_error[a]=2.;
        c.tracking_tolerance[a]=a==2?.01:.001;c.tolerance[a]=a==2?.01:.002;c.acceleration[a]=c.deceleration[a]=a==2?125.:250.;c.position_epsilon[a]=2./1280.;
    }
    return c;
}
static void lines(unsigned n,double step,double feed,double blend){
    memset(&source,0,sizeof(source));source.count=n;
    for(unsigned i=0;i<n;i++){
        TrajectorySegment *s=&source.segment[i];s->kind=1;s->plane=17;s->source_line=i+1;s->feed=feed;s->blend_tolerance_mm=blend;
        s->start[0]=50.+step*i;s->end[0]=50.+step*(i+1);s->start[1]=s->end[1]=100.;s->start[2]=s->end[2]=60.;
    }
}
static P4Stream *make(double percent){
    P4StreamConfig c={.id=71,.epoch=3,.limits_revision=8,.motion_count=source.count,.config=config(),.acceleration=100.,.deceleration=100.,
        .override_percent=percent,.override_revision=1,.get_segment=get_segment,.source=&source};
    void *memory=calloc(1,p4_stream_size());CHECK(memory);
    P4Stream *s=p4_stream_init(memory,p4_stream_size(),&c);CHECK(s==memory);return s;
}
static P4StreamSnapshot snap(P4Stream *s){P4StreamSnapshot p;p4_stream_snapshot(s,&p);return p;}
static void prepare(P4Stream *s){
    for(unsigned n=0;n<1000000;n++){
        int r=p4_stream_prepare_step(s,32);if(r<0){fprintf(stderr,"prepare %u\n",snap(s).error.id);CHECK(r>=0);}if(r==1)return;
    }
    CHECK(false);
}
static void supply(P4Stream *s){for(unsigned n=0;n<32;n++)CHECK(p4_stream_prepare_step(s,32)>=0);}
static void release_stream(P4Stream *s){p4_stream_cancel(s);CHECK(p4_stream_prepare_step(s,1)<0);CHECK(p4_stream_producer_done(s));free(s);}
typedef struct {double position[3],history[4][3];unsigned lag;} Plant;
static void plant_init(Plant *p,unsigned lag){memset(p,0,sizeof(*p));p->lag=lag;memcpy(p->position,source.segment[0].start,sizeof(p->position));}
static void actual(const Plant *p,double a[3]){for(unsigned i=0;i<3;i++)a[i]=nearbyint(p->position[i]*1280.)/1280.;}
static void plant_step(Plant *p,const double output[3]){
    double v[3];for(unsigned i=0;i<3;i++){
        double full=i==2?30.:100.;double raw=nearbyint(output[i]*32767./full);CHECK(raw>=-32767.&&raw<=32767.);
        v[i]=raw*full/32767.;double delayed=p->lag?p->history[p->lag-1][i]:v[i];p->position[i]+=.001*delayed;
    }
    for(unsigned j=p->lag;j>1;j--)memcpy(p->history[j-1],p->history[j-2],sizeof(v));
    if(p->lag)memcpy(p->history[0],v,sizeof(v));
}
static void invariants(P4StreamSnapshot *p,const double previous[3]){
    double d[3];for(unsigned i=0;i<3;i++){
        CHECK(isfinite(p->output[i])&&fabs(p->output[i])<=(i==2?30.:100.)+1e-8);
        d[i]=p->output[i]-previous[i];CHECK(fabs(p->following[i])<=2.);
    }
    CHECK(trajectory_norm(d)<=.100000001);CHECK(p->quality_invalid==0);
}
static void basic_and_single_window_oracle(void){
    CHECK(p4_stream_size()<400000);CHECK(p4_stream_alignment()<=_Alignof(max_align_t));
    lines(8,1.,20.,.002);source.segment[3].barrier_after=true;
    P4Stream *s=make(100.);TrajectoryState *old=calloc(1,sizeof(*old));CHECK(old);
    CHECK(trajectory_begin(old,71,source.count,config(),100.,100.)==0);
    for(unsigned i=0;i<source.count;i++)CHECK(trajectory_append(old,71,i,source.segment[i])==0);
    CHECK(trajectory_commit(old,71)==0);while(!old->ready)CHECK(trajectory_prepare_step(old,32)>=0);
    prepare(s);CHECK(p4_stream_binding_matches(s,71,3,8,&old->config));CHECK(!p4_stream_binding_matches(s,71,4,8,&old->config));
    double start[3];memcpy(start,source.segment[0].start,sizeof(start));CHECK(p4_stream_start_matches(s,start));
    double cached[3];unsigned source_calls=source.calls;CHECK(p4_stream_start_position(s,cached));CHECK(!memcmp(start,cached,sizeof(start))&&source_calls==source.calls);
    start[0]+=.002;CHECK(p4_stream_start_matches(s,start));start[0]+=.009;CHECK(!p4_stream_start_matches(s,start));start[0]-=.011;
    CHECK(p4_stream_start(s,70,start)<0);CHECK(p4_stream_start(s,71,start)==0);CHECK(trajectory_start(old,71,start)==0);
    Plant plant;plant_init(&plant,4);bool done=false;
    for(unsigned tick=0;tick<100000;tick++){
        double a[3];actual(&plant,a);CHECK(trajectory_step(old,a,.001,true)==0);CHECK(p4_stream_step(s,a,.001,true)==0);
        P4StreamSnapshot p=snap(s);
        CHECK(!memcmp(p.target,old->target,sizeof(p.target)));CHECK(!memcmp(p.ff,old->ff,sizeof(p.ff)));CHECK(!memcmp(p.output,old->output,sizeof(p.output)));
        CHECK(!memcmp(p.following,old->following,sizeof(p.following)));CHECK(!memcmp(p.quality,old->quality,sizeof(p.quality)));
        CHECK(p.progress==old->progress&&p.elapsed==old->elapsed&&p.velocity==old->velocity);CHECK(p.paused==old->paused&&p.finished==old->finished);
        plant_step(&plant,p.output);if(p.finished){done=true;break;}
    }
    CHECK(done);free(old);release_stream(s);
}
static void rolling_no_stops(unsigned lag){
    lines(300,.5,40.,.002);P4Stream *s=make(100.);prepare(s);supply(s);
    Plant plant;plant_init(&plant,lag);double a[3];actual(&plant,a);CHECK(p4_stream_start(s,71,a)==0);
    double previous[3]={0};unsigned window=0,last_source=0;double progress=0.,elapsed=0.;bool done=false;
    for(unsigned tick=0;tick<100000;tick++){
        supply(s);actual(&plant,a);CHECK(p4_stream_step(s,a,.001,true)==0);P4StreamSnapshot p=snap(s);invariants(&p,previous);
        CHECK(p.progress+1e-10>=progress&&p.elapsed>=elapsed&&p.source_index>=last_source);
        if(p.windows_consumed!=window){if(window)CHECK(p.velocity>1.);window=p.windows_consumed;}
        if(p.source_index<200)CHECK(!p.total_known&&isnan(p.total));
        progress=p.progress;elapsed=p.elapsed;last_source=p.source_index;memcpy(previous,p.output,sizeof(previous));plant_step(&plant,p.output);
        if(p.finished){CHECK(p.total_known&&p.boundary==300&&p.windows_consumed>5);done=true;break;}
    }
    CHECK(done);release_stream(s);
}
static void all_planes_and_blends(void){
    for(unsigned plane=17;plane<=19;plane++){
        memset(&source,0,sizeof(source));source.count=96;unsigned a[3];trajectory_axes((int)plane,a);
        for(unsigned i=0;i<source.count;i++){
            TrajectorySegment *s=&source.segment[i];s->kind=2;s->plane=(int)plane;s->source_line=i+1;s->feed=10.;s->blend_tolerance_mm=.002;s->sweep=TRAJECTORY_PI/2;
            for(unsigned j=0;j<3;j++)s->start[j]=s->end[j]=s->center[j]=60.;
            double angle=(i%4)*TRAJECTORY_PI/2.;s->start[a[0]]+=10.*cos(angle);s->start[a[1]]+=10.*sin(angle);
            double end=((i+1)%4)*TRAJECTORY_PI/2.;s->end[a[0]]+=10.*cos(end);s->end[a[1]]+=10.*sin(end);
        }
        P4Stream *s=make(100.);prepare(s);supply(s);Plant plant;plant_init(&plant,2);double v[3]={0},a0[3];actual(&plant,a0);CHECK(p4_stream_start(s,71,a0)==0);
        bool done=false;for(unsigned tick=0;tick<300000;tick++){
            supply(s);actual(&plant,a0);CHECK(p4_stream_step(s,a0,.001,true)==0);P4StreamSnapshot p=snap(s);invariants(&p,v);
            CHECK(p.kind==2&&p.plane==(int)plane);memcpy(v,p.output,sizeof(v));plant_step(&plant,p.output);if(p.finished){done=true;break;}
        }
        CHECK(done);release_stream(s);
    }
    /* A non-tangent G64 seam exercises trimming and the cubic LUT, not only
     * a chain of collinear lines whose metadata happens to be smooth. */
    lines(200,.6,15.,.02);
    for(unsigned i=0;i<source.count;i++){source.segment[i].start[1]=100.+(i%2)*.2;source.segment[i].end[1]=100.+((i+1)%2)*.2;}
    P4Stream *s=make(100.);prepare(s);supply(s);Plant plant;plant_init(&plant,4);double a[3];actual(&plant,a);CHECK(p4_stream_start(s,71,a)==0);
    bool done=false,saw_blend=false;for(unsigned tick=0;tick<100000;tick++){
        supply(s);actual(&plant,a);if(p4_stream_step(s,a,.001,true)<0){fprintf(stderr,"blend failure %u\n",snap(s).error.id);CHECK(false);}
        P4StreamSnapshot p=snap(s);saw_blend|=p.kind==3;plant_step(&plant,p.output);if(p.finished){done=true;break;}
    }
    CHECK(done&&saw_blend);release_stream(s);
}
static void pause_override_events(void){
    lines(180,1.,30.,.002);source.segment[70].barrier_after=true;
    P4Stream *s=make(100.);prepare(s);supply(s);Plant plant;plant_init(&plant,4);double a[3];actual(&plant,a);CHECK(p4_stream_start(s,71,a)==0);
    bool asked=false,changed=false,resumed=false,barrier=false,finished=false;unsigned frozen=0;double paused_elapsed=0.;
    for(unsigned tick=0;tick<100000;tick++){
        supply(s);P4StreamSnapshot p=snap(s);
        if(!asked&&p.source_index>15){p4_stream_request_pause(s,true);asked=true;}
        if(asked&&!changed&&p.paused){
            CHECK(p.can_override);CHECK(p4_stream_override(s,71,4,8,2,50.)<0);CHECK(p4_stream_override(s,71,3,9,2,50.)<0);
            CHECK(p4_stream_override(s,71,3,8,2,50.)==0);CHECK(p4_stream_override(s,71,3,8,2,50.)==0);CHECK(p4_stream_override(s,71,3,8,2,75.)<0);
            changed=true;paused_elapsed=p.elapsed;
        }
        if(changed&&!resumed){
            if(p.override_preparing)p4_stream_request_pause(s,false); /* No implicit resume while preparing. */
            p=snap(s);if(!p.override_preparing&&p.override_applied_revision==2){
                CHECK(p.paused&&p.override_percent==50.&&p.override_requested_percent==50.);
                if(++frozen==500){CHECK(p.elapsed==paused_elapsed);p4_stream_request_pause(s,false);resumed=true;}
            }
        }
        p4_stream_set_boundary(s,barrier?180:71,!barrier);
        actual(&plant,a);if(p4_stream_step(s,a,.001,true)<0){fprintf(stderr,"pause failure %u\n",snap(s).error.id);CHECK(false);}
        p=snap(s);plant_step(&plant,p.output);
        if(p.boundary_ready&&!barrier){
            CHECK(p.boundary==71&&p.velocity==0.&&!p.can_override);CHECK(p4_stream_override(s,71,3,8,3,75.)<0);
            for(unsigned n=0;n<100;n++){actual(&plant,a);CHECK(p4_stream_step(s,a,.001,true)==0);P4StreamSnapshot q=snap(s);CHECK(q.boundary_ready&&q.boundary==71&&q.elapsed==p.elapsed);plant_step(&plant,q.output);}
            barrier=true;
        }
        if(p.finished){finished=true;break;}
    }
    CHECK(asked&&changed&&resumed&&barrier&&finished);release_stream(s);
    /* G0 with a positive rapid cap is never override-scaled. */
    lines(2,20.,30.,.002);source.segment[0].rapid=true;source.segment[1].feed=20.;s=make(25.);prepare(s);
    CHECK(snap(s).override_percent==25.);CHECK(p4_stream_override(s,71,3,8,2,50.)==0);
    for(unsigned n=0;n<10000&&snap(s).override_preparing;n++){supply(s);CHECK(p4_stream_step(s,source.segment[0].start,.001,true)==0);}
    CHECK(!snap(s).override_preparing&&snap(s).override_percent==50.);release_stream(s);
}
static void starvation_stop_and_rejections(void){
    lines(200,.5,30.,.002);P4Stream *s=make(100.);prepare(s);
    Plant plant;plant_init(&plant,4);double a[3];actual(&plant,a);CHECK(p4_stream_start(s,71,a)==0);
    bool fault=false;double previous[3]={0};
    for(unsigned tick=0;tick<100000;tick++){
        actual(&plant,a);int r=p4_stream_step(s,a,.001,true);P4StreamSnapshot p=snap(s);
        if(r<0){CHECK(p.error.id==P4_MSG_STREAM_UNDERRUN&&p.fault&&!p.finished);CHECK(p.velocity==0.);for(unsigned j=0;j<3;j++)CHECK(p.output[j]==0.);fault=true;break;}
        invariants(&p,previous);memcpy(previous,p.output,sizeof(previous));plant_step(&plant,p.output);
    }
    CHECK(fault);CHECK(p4_stream_start(s,71,a)<0);release_stream(s);
    lines(100,.5,10.,.002);s=make(100.);prepare(s);supply(s);CHECK(p4_stream_start(s,71,source.segment[0].start)==0);
    p4_stream_abort(s,p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));CHECK(p4_stream_prepare_step(s,32)<0);CHECK(p4_stream_producer_done(s));
    CHECK(p4_stream_step(s,source.segment[0].start,.001,true)==0);CHECK(!snap(s).active&&!snap(s).finished);
    CHECK(p4_stream_start(s,71,source.segment[0].start)<0);release_stream(s);
}
static void invalid_geometry_and_density(void){
    lines(130,1.,20.,.002);source.segment[100].end[0]=401.;P4Stream *s=make(100.);
    bool rejected=false;for(unsigned n=0;n<100000;n++){if(p4_stream_prepare_step(s,32)<0){rejected=true;break;}}
    CHECK(rejected&&!snap(s).ready&&snap(s).error.id==P4_MSG_CONTROL_SOFT_LIMIT);release_stream(s);
    lines(100,.00001,100.,.002);s=make(100.);rejected=false;
    for(unsigned n=0;n<10000;n++){if(p4_stream_prepare_step(s,32)<0){rejected=true;break;}}
    CHECK(rejected&&snap(s).error.id==P4_MSG_STREAM_SEGMENT_DENSITY);release_stream(s);
    /* Slow tiny pieces are legal; the unrelated fast block cannot replace
     * their local traversal-time certificate. Density across windows stays. */
    lines(150,.0001,.1,.002);source.segment[0].feed=100.;s=make(100.);prepare(s);release_stream(s);
    lines(100,.5,20.,.002);source.fail=true;source.fail_index=80;s=make(100.);rejected=false;
    for(unsigned n=0;n<10000;n++){if(p4_stream_prepare_step(s,32)<0){rejected=true;break;}}
    CHECK(rejected&&snap(s).error.id==P4_MSG_STREAM_SOURCE);release_stream(s);
}
static void exact_stops_full_speed_and_point(void){
    lines(80,.25,10.,0.);P4Stream *s=make(100.);prepare(s);supply(s);Plant p;plant_init(&p,4);double a[3];actual(&p,a);CHECK(p4_stream_start(s,71,a)==0);
    unsigned stopped=0,last=0;bool done=false;
    for(unsigned n=0;n<100000;n++){
        supply(s);actual(&p,a);unsigned calls=source.calls;CHECK(p4_stream_step(s,a,.001,true)==0);CHECK(calls==source.calls);P4StreamSnapshot q=snap(s);
        if(q.source_index!=last){CHECK(q.velocity==0.);stopped++;last=q.source_index;}
        plant_step(&p,q.output);if(q.finished){done=true;break;}
    }
    CHECK(done&&stopped==79);release_stream(s);
    /* Enough physical lookahead distance, not just a nominal block count, is
     * necessary to reach100 while retaining a stoppable tail at every seam. */
    lines(100,3.,100.,.002);s=make(100.);prepare(s);supply(s);plant_init(&p,4);actual(&p,a);CHECK(p4_stream_start(s,71,a)==0);
    double peak=0.,previous[3]={0};done=false;
    for(unsigned n=0;n<100000;n++){
        supply(s);actual(&p,a);CHECK(p4_stream_step(s,a,.001,true)==0);P4StreamSnapshot q=snap(s);invariants(&q,previous);
        peak=fmax(peak,q.velocity);memcpy(previous,q.output,sizeof(previous));plant_step(&p,q.output);if(q.finished){done=true;break;}
    }
    if(!done||peak<99.999999)fprintf(stderr,"full speed done%d peak%.17g\n",done,peak);
    CHECK(done&&fabs(peak-100.)<1e-10);release_stream(s);
    lines(4,1.,10.,.002);
    const double point=20.12345;
    for(unsigned i=0;i<source.count;i++){
        source.segment[i].start[0]=source.segment[i].end[0]=point;
        source.segment[i].start[1]=100.+i;source.segment[i].end[1]=101.+i;
    }
    TrajectoryConfig c=config();c.min[0]=c.max[0]=point;
    P4StreamConfig cfg={.id=71,.epoch=3,.limits_revision=8,.motion_count=source.count,.config=c,.acceleration=100.,.deceleration=100.,
        .override_percent=100.,.override_revision=1,.get_segment=get_segment,.source=&source};
    void *memory=calloc(1,p4_stream_size());CHECK(memory);s=p4_stream_init(memory,p4_stream_size(),&cfg);CHECK(s);prepare(s);
    plant_init(&p,4);actual(&p,a);CHECK(p4_stream_start_matches(s,a));a[0]+=3./1280.;CHECK(!p4_stream_start_matches(s,a));actual(&p,a);CHECK(p4_stream_start(s,71,a)==0);
    done=false;for(unsigned n=0;n<100000;n++){
        actual(&p,a);CHECK(p4_stream_step(s,a,.001,true)==0);P4StreamSnapshot q=snap(s);CHECK(q.target[0]==point&&q.output[0]==0.);plant_step(&p,q.output);
        if(q.finished){done=true;break;}
    }
    CHECK(done);release_stream(s);
}
static void override_pending_guards(void){
    const P4MessageId reason[]={P4_MSG_CONTROL_CYCLE_GAP,P4_MSG_CONTROL_CYCLE_GAP,P4_MSG_CONTROL_CYCLE_GAP,P4_MSG_CONTROL_DRIVE,P4_MSG_CONTROL_MOTION_INVALID,P4_MSG_CONTROL_SOFT_LIMIT,P4_MSG_CONTROL_FOLLOWING_ERROR};
    for(unsigned bad=0;bad<7;bad++){
        lines(4,10.,20.,.002);P4Stream *s=make(100.);prepare(s);double a[3];memcpy(a,source.segment[0].start,sizeof(a));CHECK(p4_stream_start(s,71,a)==0);
        p4_stream_request_pause(s,true);bool paused=false;
        for(unsigned n=0;n<100;n++){CHECK(p4_stream_step(s,a,.001,true)==0);if(snap(s).paused){paused=true;break;}}
        CHECK(paused);CHECK(p4_stream_override(s,71,3,8,2,50.)==0);CHECK(p4_stream_start(s,71,a)==0); /* idempotent old RUN never resumes */
        double dt=.001;bool ready=true;
        switch(bad){case 0:dt=0.;break;case 1:dt=NAN;break;case 2:dt=.010000001;break;case 3:ready=false;break;
        case 4:a[1]=NAN;break;case 5:a[0]=-.01;break;case 6:a[0]+=3.;break;}
        CHECK(p4_stream_step(s,a,dt,ready)<0);P4StreamSnapshot q=snap(s);CHECK(q.fault&&q.error.id==reason[bad]);
        for(unsigned i=0;i<3;i++)CHECK(q.output[i]==0.);release_stream(s);
    }
    /* A valid but cancelled publication cannot become a new RUN, including
     * before the very first execution/after an initial override request. */
    lines(100,.5,20.,.002);P4Stream *s=make(100.);prepare(s);CHECK(p4_stream_override(s,71,3,8,2,50.)==0);
    CHECK(!snap(s).ready);CHECK(p4_stream_start(s,71,source.segment[0].start)<0);p4_stream_cancel(s);CHECK(p4_stream_prepare_step(s,32)<0);
    CHECK(!snap(s).ready&&p4_stream_producer_done(s));free(s);
}
static void allocation_alignment(void){
    /* ESP-IDF's ordinary calloc guarantees only4-byte base alignment, whereas
     * the actual RV32 stream (and this host ABI) requires8. Reproduce that
     * allocator contract explicitly; host calloc's stronger alignment would
     * otherwise hide the MCU-only initialization failure. */
    lines(1,1.,10.,.002);
    P4StreamConfig c={.id=1,.epoch=1,.limits_revision=1,.motion_count=1,.config=config(),.acceleration=100.,.deceleration=100.,
        .override_percent=100.,.override_revision=1,.get_segment=get_segment,.source=&source};
    const size_t alignment=p4_stream_alignment(),bytes=p4_stream_size();CHECK(alignment==8&&bytes%alignment==0);
    unsigned char *memory=aligned_alloc(alignment,bytes+alignment);CHECK(memory&&(uintptr_t)memory%alignment==0);
    memset(memory,0xa5,bytes+alignment);
    CHECK((uintptr_t)(memory+4)%4==0&&(uintptr_t)(memory+4)%alignment==4);
    CHECK(p4_stream_init(memory+4,bytes,&c)==NULL);CHECK(source.calls==0);
    for(size_t i=0;i<bytes+alignment;i++)CHECK(memory[i]==0xa5); /* Reject before any write. */
    P4Stream *stream=p4_stream_init(memory,bytes,&c);CHECK(stream==(P4Stream*)memory&&source.calls==0);
    for(size_t i=bytes;i<bytes+alignment;i++)CHECK(memory[i]==0xa5);
    release_stream(stream);
}
int main(void){
    basic_and_single_window_oracle();for(unsigned lag=1;lag<=4;lag++)rolling_no_stops(lag);
    all_planes_and_blends();pause_override_events();starvation_stop_and_rejections();invalid_geometry_and_density();
    exact_stops_full_speed_and_point();override_pending_guards();
    allocation_alignment();
    /* No producer after abort can publish or restart; explicit EOF is distinct. */
    lines(100,.5,20.,.002);P4Stream *s=make(100.);prepare(s);p4_stream_cancel(s);CHECK(p4_stream_prepare_step(s,32)<0);CHECK(p4_stream_producer_done(s));
    CHECK(p4_stream_start(s,71,source.segment[0].start)<0);free(s);
    printf("stream: %u checks, bounded storage %zu bytes (host ABI), original trajectory %zu bytes\n",checks,p4_stream_size(),sizeof(TrajectoryState));return 0;
}
