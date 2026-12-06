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
static void supply(P4Stream *s){CHECK(p4_stream_prepare_step(s,32)>=0);}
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
static TrajectoryState *analytic_plan(void){
    TrajectoryState *plan=calloc(1,sizeof(*plan));CHECK(plan);
    CHECK(trajectory_begin(plan,71,source.count,config(),100.,100.)==0);
    for(unsigned i=0;i<source.count;i++)CHECK(trajectory_append(plan,71,i,source.segment[i])==0);
    CHECK(trajectory_commit(plan,71)==0);while(!plan->ready)CHECK(trajectory_prepare_step(plan,32)>=0);
    return plan;
}
static void basic_and_single_window(void){
    CHECK(p4_stream_size()<400000);CHECK(p4_stream_alignment()<=_Alignof(max_align_t));
    lines(8,1.,20.,.002);source.segment[3].barrier_after=true;
    P4Stream *s=make(100.);TrajectoryConfig c=config();
    CHECK(p4_stream_start(s,71,source.segment[0].start)<0);
    prepare(s);CHECK(snap(s).buffered_seconds>=.100-1e-9);
    CHECK(p4_stream_binding_matches(s,71,3,8,&c));CHECK(!p4_stream_binding_matches(s,71,4,8,&c));
    double start[3];memcpy(start,source.segment[0].start,sizeof(start));CHECK(p4_stream_start_matches(s,start));
    double cached[3];unsigned source_calls=source.calls;CHECK(p4_stream_start_position(s,cached));CHECK(!memcmp(start,cached,sizeof(start))&&source_calls==source.calls);
    start[0]+=.002;CHECK(p4_stream_start_matches(s,start));start[0]+=.009;CHECK(!p4_stream_start_matches(s,start));start[0]-=.011;
    CHECK(p4_stream_start(s,70,start)<0);CHECK(p4_stream_start(s,71,start)==0);
    Plant plant;plant_init(&plant,4);bool done=false;
    double previous[3]={0},last=start[0];
    for(unsigned tick=0;tick<100000;tick++){
        supply(s);source_calls=source.calls;
        double a[3];actual(&plant,a);CHECK(p4_stream_step(s,a,.001,true)==0);CHECK(source.calls==source_calls);
        P4StreamSnapshot p=snap(s);
        invariants(&p,previous);memcpy(previous,p.output,sizeof(previous));
        CHECK(p.target[0]>=last-1e-10&&p.target[0]<=source.segment[7].end[0]);last=p.target[0];
        CHECK(p.target[1]==start[1]&&p.target[2]==start[2]);
        CHECK(fabs(p.progress-(p.target[0]-start[0]))<1e-9);
        plant_step(&plant,p.output);if(p.finished){CHECK(!memcmp(p.target,source.segment[7].end,sizeof(p.target)));done=true;break;}
    }
    CHECK(done);release_stream(s);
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
static void tangent_circles_all_planes(void){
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
}
static double distance_from_source(const double position[3],const TrajectorySegment *segment){
    double delta[3],offset[3];
    for(unsigned a=0;a<3;a++){
        delta[a]=segment->end[a]-segment->start[a];
        offset[a]=position[a]-segment->start[a];
    }
    double q=fmax(0.,fmin(1.,trajectory_dot(offset,delta)/trajectory_dot(delta,delta)));
    for(unsigned a=0;a<3;a++)offset[a]-=q*delta[a];
    return trajectory_norm(offset);
}
static void spatial_blends_and_paused_override(void){
    const double tolerance=.002;
    lines(100,.6,4.,tolerance);
    for(unsigned i=0;i<source.count;i++){
        TrajectorySegment *segment=&source.segment[i];
        segment->start[1]=100.+(i%2)*.2;segment->end[1]=100.+((i+1)%2)*.2;
        segment->start[2]=60.+(i%2)*.1;segment->end[2]=60.+((i+1)%2)*.1;
        /* Enter the first blend slowly enough to stop inside it. */
        if(i<3)segment->feed=.4;
    }
    TrajectoryState *oracle=analytic_plan();CHECK(oracle->piece_count==2*source.count-1);
    P4Stream *s=make(100.);prepare(s);supply(s);Plant plant;plant_init(&plant,4);double a[3];actual(&plant,a);CHECK(p4_stream_start(s,71,a)==0);
    bool done=false,pause_requested=false,override_requested=false,resumed=false;
    unsigned windows=1,rolling_handoffs=0,last_blend_source=0,blends=0;
    double previous[3]={0},progress=0.;P4StreamSnapshot hold={0};
    for(unsigned tick=0;tick<100000;tick++){
        supply(s);actual(&plant,a);unsigned calls=source.calls;
        CHECK(p4_stream_step(s,a,.001,true)==0);CHECK(source.calls==calls);
        P4StreamSnapshot p=snap(s);invariants(&p,previous);
        CHECK(p.progress+1e-10>=progress);progress=p.progress;
        if(p.windows_consumed!=windows){
            if(!p.paused){CHECK(p.velocity>0.);rolling_handoffs++;}
            windows=p.windows_consumed;
        }
        if(p.kind==3){
            CHECK(p.source_index>0&&p.source_index<source.count);
            const TrajectorySegment *outgoing=&source.segment[p.source_index],*incoming=outgoing-1;
            double deviation=fmin(distance_from_source(p.target,incoming),distance_from_source(p.target,outgoing));
            CHECK(deviation<=tolerance+1e-9);
            const TrajectoryCurve *curve=&oracle->pieces[2*p.source_index-1];
            double position[3],tangent[3],position_error[3];
            CHECK(curve->kind==3&&curve->source_index==p.source_index);
            CHECK(trajectory_curve_at(curve,p.piece_s,position,tangent)==0);
            for(unsigned axis=0;axis<3;axis++){
                position_error[axis]=p.target[axis]-position[axis];
            }
            /* The surrounding source blocks run at most 4 mm/s. At the
             * first/last tick of a blend the two interpolated samples may
             * straddle a source block boundary. Within the central portion,
             * compare directly to the independent analytic curve. */
            const double spacing=.004;
            if(p.piece_s>spacing&&p.piece_s<curve->length-spacing)
                CHECK(trajectory_norm(position_error)<=curve->curvature*spacing*spacing/8.+1e-8);
            if(p.source_index!=last_blend_source){CHECK(p.velocity>0.);blends++;last_blend_source=p.source_index;}
            if(!pause_requested){p4_stream_request_pause(s,true);pause_requested=true;}
        }
        if(pause_requested&&!override_requested&&p.paused){
            CHECK(p.kind==3&&p.can_override&&p.piece_s>0.);
            hold=p;CHECK(p4_stream_override(s,71,3,8,2,75.)==0);override_requested=true;
        }
        if(override_requested&&!resumed&&!p.override_preparing&&p.override_applied_revision==2){
            CHECK(p.kind==3&&p.paused&&p.override_percent==75.);
            CHECK(p.source_index==hold.source_index&&p.piece_s==hold.piece_s&&p.velocity==0.);
            CHECK(p.progress==hold.progress&&p.elapsed==hold.elapsed);
            CHECK(!memcmp(p.target,hold.target,sizeof(p.target)));
            p4_stream_request_pause(s,false);resumed=true;
        }
        memcpy(previous,p.output,sizeof(previous));plant_step(&plant,p.output);
        if(p.finished){
            CHECK(!memcmp(p.target,source.segment[source.count-1].end,sizeof(p.target)));
            done=true;break;
        }
    }
    CHECK(done&&pause_requested&&override_requested&&resumed&&rolling_handoffs>=2&&blends==source.count-1);
    free(oracle);release_stream(s);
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
}
static void short_job_and_crossed_barrier(void){
    /* Two very short motions fill less than 100 ms. Even a consumer step
     * spanning several nominal samples must land exactly on the NC barrier. */
    lines(2,.005,5.,.002);source.segment[0].barrier_after=true;
    P4Stream *s=make(100.);prepare(s);P4StreamSnapshot q=snap(s);
    CHECK(q.ready&&q.producer_done&&q.buffered_seconds<.100);
    double actual[3];memcpy(actual,source.segment[0].start,sizeof(actual));
    CHECK(p4_stream_start(s,71,actual)==0);
    p4_stream_set_boundary(s,1,true);
    bool held=false,finished=false;
    for(unsigned n=0;n<100;n++){
        CHECK(p4_stream_step(s,actual,.004,true)==0);q=snap(s);
        if(!held){
            CHECK(q.source_index==0&&q.target[0]<=source.segment[0].end[0]);
            if(q.boundary_ready){
                CHECK(q.boundary==1U&&q.boundary_hold&&q.velocity==0.);
                CHECK(!memcmp(q.target,source.segment[0].end,sizeof(q.target)));
                const double elapsed=q.elapsed;
                CHECK(p4_stream_step(s,actual,.004,true)==0);q=snap(s);
                CHECK(q.boundary_ready&&q.boundary_hold&&q.elapsed==elapsed);
                p4_stream_set_boundary(s,2,false);held=true;
            }
        }
        for(unsigned axis=0;axis<3;axis++)actual[axis]=nearbyint(q.target[axis]*1280.)/1280.;
        if(q.finished){CHECK(!memcmp(q.target,source.segment[1].end,sizeof(q.target)));finished=true;break;}
    }
    CHECK(held&&finished);release_stream(s);
}
static void live_clock_override(void){
    /* A long, straight rapid leaves both requested changes on the nominal
     * constant-speed plateau. Each 50% tick must travel half a 100% sample. */
    lines(1,150.,20.,.002);source.segment[0].rapid=true;
    P4Stream *s=make(25.);prepare(s);CHECK(snap(s).override_percent==25.);
    CHECK(p4_stream_override(s,71,3,8,2,100.)==0);
    P4StreamSnapshot q=snap(s);
    CHECK(q.ready&&!q.active&&!q.override_preparing&&q.override_percent==100.&&q.override_applied_revision==2);
    Plant p;plant_init(&p,4);double a[3];actual(&p,a);CHECK(p4_stream_start(s,71,a)==0);
    double previous[3]={0},last_x=source.segment[0].start[0];
    unsigned phase=0,skip_refill=0,samples_at_half=0;bool finished=false;
    for(unsigned n=0;n<15000;n++){
        if(skip_refill)skip_refill--;else supply(s);
        unsigned calls=source.calls;
        actual(&p,a);CHECK(p4_stream_step(s,a,.001,true)==0);CHECK(source.calls==calls);
        q=snap(s);invariants(&q,previous);memcpy(previous,q.output,sizeof(previous));
        double travel=q.target[0]-last_x;last_x=q.target[0];CHECK(travel>=-1e-10);
        CHECK(!q.override_preparing);
        switch(phase){
        case 0:
            if(q.target[0]<65.)break;
            CHECK(fabs(travel-.020)<1e-8&&q.can_override);
            CHECK(q.buffered_seconds>=.090);
            CHECK(p4_stream_override(s,71,3,8,3,50.)==0);
            CHECK(p4_stream_override(s,71,3,8,3,50.)==0);
            CHECK(p4_stream_override(s,71,3,8,3,60.)<0);
            CHECK(p4_stream_override(s,71,3,8,2,50.)<0);
            CHECK(source.calls==calls&&snap(s).override_requested_percent==50.);
            skip_refill=20;phase=1;break;
        case 1:
            CHECK(q.override_percent<100.&&q.override_requested_percent==50.);
            CHECK(q.override_applied_revision==2||q.override_applied_revision==3);
            CHECK(travel>=.010-1e-8&&travel<=.020+1e-8);
            if(q.override_applied_revision==3){CHECK(q.override_percent==50.);phase=2;}
            break;
        case 2:
            CHECK(fabs(travel-.010)<1e-8&&q.velocity>9.99&&q.velocity<10.01);
            if(++samples_at_half==20){CHECK(p4_stream_override(s,71,3,8,4,100.)==0);phase=3;}
            break;
        case 3:
            CHECK(q.override_percent>50.&&q.override_requested_percent==100.);
            CHECK(travel>=.010-1e-8&&travel<=.020+1e-8);
            if(q.override_applied_revision==4){CHECK(q.override_percent==100.);phase=4;}
            break;
        default: break;
        }
        plant_step(&p,q.output);
        if(q.finished){CHECK(!memcmp(q.target,source.segment[0].end,sizeof(q.target)));finished=true;break;}
    }
    CHECK(finished&&phase==4&&samples_at_half==20);
    release_stream(s);
}
static void starvation_stop_and_rejections(void){
    lines(200,.5,30.,.002);P4Stream *s=make(100.);prepare(s);
    CHECK(snap(s).buffered_seconds>=.100-1e-9);
    Plant plant;plant_init(&plant,4);double a[3];actual(&plant,a);CHECK(p4_stream_start(s,71,a)==0);
    bool fault=false;double previous[3]={0};unsigned ticks=0;
    for(unsigned tick=0;tick<100000;tick++){
        actual(&plant,a);int r=p4_stream_step(s,a,.001,true);P4StreamSnapshot p=snap(s);
        if(r<0){CHECK(p.error.id==P4_MSG_STREAM_UNDERRUN&&p.fault&&!p.finished);CHECK(p.velocity==0.);for(unsigned j=0;j<3;j++)CHECK(p.output[j]==0.);fault=true;break;}
        invariants(&p,previous);memcpy(previous,p.output,sizeof(previous));plant_step(&plant,p.output);ticks++;
    }
    CHECK(fault&&ticks>=100);CHECK(p4_stream_start(s,71,a)<0);release_stream(s);
    lines(100,.5,10.,.002);s=make(100.);prepare(s);supply(s);CHECK(p4_stream_start(s,71,source.segment[0].start)==0);
    p4_stream_abort(s,p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));CHECK(p4_stream_prepare_step(s,32)<0);CHECK(p4_stream_producer_done(s));
    CHECK(p4_stream_step(s,source.segment[0].start,.001,true)==0);CHECK(!snap(s).active&&!snap(s).finished);
    CHECK(p4_stream_start(s,71,source.segment[0].start)<0);release_stream(s);
}
static void invalid_geometry_and_density(void){
    lines(130,1.,20.,.002);source.segment[100].end[0]=401.;P4Stream *s=make(100.);
    bool rejected=false;for(unsigned n=0;n<100000;n++){if(p4_stream_prepare_step(s,32)<0){rejected=true;break;}}
    P4StreamSnapshot failed=snap(s);
    CHECK(rejected&&!failed.ready&&failed.error.id==P4_MSG_STREAM_SOURCE_LIMIT);
    CHECK(failed.error.axis==0&&failed.error.sequence==101&&failed.error.fields==(P4_MSG_PARAM_AXIS|P4_MSG_PARAM_SEQUENCE|P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED));
    CHECK(failed.error.actual==401000000&&failed.error.expected==400000000);
    release_stream(s);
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
    unsigned stopped=0,last=0;bool done=false;double previous_velocity=0.;
    for(unsigned n=0;n<100000;n++){
        supply(s);actual(&p,a);unsigned calls=source.calls;CHECK(p4_stream_step(s,a,.001,true)==0);CHECK(calls==source.calls);P4StreamSnapshot q=snap(s);
        if(q.source_index!=last){CHECK(previous_velocity==0.||q.velocity==0.);stopped++;last=q.source_index;}
        previous_velocity=q.velocity;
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
        supply(s);actual(&p,a);CHECK(p4_stream_step(s,a,.001,true)==0);P4StreamSnapshot q=snap(s);CHECK(q.target[0]==point&&q.output[0]==0.);plant_step(&p,q.output);
        if(q.finished){done=true;break;}
    }
    CHECK(done);release_stream(s);
}
static void paused_guards(void){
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
    CHECK(snap(s).ready&&snap(s).override_applied_revision==2);p4_stream_cancel(s);
    CHECK(p4_stream_start(s,71,source.segment[0].start)<0);CHECK(p4_stream_prepare_step(s,32)<0);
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
    basic_and_single_window();for(unsigned lag=1;lag<=4;lag++)rolling_no_stops(lag);
    tangent_circles_all_planes();spatial_blends_and_paused_override();pause_override_events();short_job_and_crossed_barrier();live_clock_override();
    starvation_stop_and_rejections();invalid_geometry_and_density();exact_stops_full_speed_and_point();paused_guards();
    allocation_alignment();
    /* No producer after abort can publish or restart; explicit EOF is distinct. */
    lines(100,.5,20.,.002);P4Stream *s=make(100.);prepare(s);p4_stream_cancel(s);CHECK(p4_stream_prepare_step(s,32)<0);CHECK(p4_stream_producer_done(s));
    CHECK(p4_stream_start(s,71,source.segment[0].start)<0);free(s);
    printf("stream: %u checks, bounded storage %zu bytes (host ABI), original trajectory %zu bytes\n",checks,p4_stream_size(),sizeof(TrajectoryState));return 0;
}
