/* Hardware-free: analytic geometry, independent sampled blend certificates,
 * bounded preparation and delayed/quantized 16-bit EL7041-like plants. */
#include "../../src/backend/ethercat/trajectory.h"
#include "../../src/backend/ethercat/motion.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
static TrajectoryState state;
static uint64_t next_id=1,checks;
#define CHECK(c) do {checks++;if(!(c)){fprintf(stderr,"FAIL line%d: %s (phase=%s error=%s piece=%u s=%.9f v=%.9f)\n",__LINE__,#c,trajectory_phase_name(&state),state.error?state.error:"",state.piece_index,state.piece_s,state.velocity);exit(1);}}while(0)
static TrajectoryConfig config(void) {
    TrajectoryConfig c={0};
    for(unsigned i=0;i<3;i++){c.min[i]=0.;c.max[i]=i==2?125.:400.;c.max_speed[i]=i==2?30.:100.;c.kv[i]=i==2?5.:10.;c.max_error[i]=2.;c.tracking_tolerance[i]=i==2?.01:.001;c.tolerance[i]=i==2?.01:.002;c.acceleration[i]=c.deceleration[i]=i==2?125.:250.;}
    return c;
}
static TrajectorySegment line(const double a[3],const double b[3],double feed,double blend) {
    TrajectorySegment s={.kind=1,.plane=17,.feed=feed,.blend_tolerance_mm=blend,.source_line=1};
    memcpy(s.start,a,sizeof(s.start));memcpy(s.end,b,sizeof(s.end));return s;
}
static unsigned prepare(unsigned budget) {
    unsigned calls=0;while(state.preparing){CHECK(!state.active);CHECK(++calls<200000);int result=trajectory_prepare_step(&state,budget);CHECK(result>=0);}
    CHECK(state.ready);return calls;
}
static void plan(const TrajectorySegment *segments,unsigned n) {
    trajectory_abort(&state,"test-new");CHECK(trajectory_begin(&state,next_id++,n,config(),100.,100.)==0);
    for(unsigned i=0;i<n;i++)CHECK(trajectory_append(&state,state.id,i,segments[i])==0);
    CHECK(trajectory_commit(&state,state.id)==0);prepare(1);
}
typedef struct {double origin[3],position[3],queue[4][3],previous_output[3];int64_t count[3];uint16_t raw[3];unsigned cycle;double peak[3],maximum[3],minimum[3];} Plant;
static void plant_init(Plant *p) {
    memset(p,0,sizeof(*p));memcpy(p->origin,state.pieces[0].start,sizeof(p->origin));
    for(unsigned i=0;i<3;i++){p->raw[i]=(uint16_t)(65000+i*200);p->maximum[i]=p->minimum[i]=p->origin[i];}
    CHECK(trajectory_start(&state,state.id,p->origin)==0);
}
static void plant_step(Plant *p) {
    double actual[3];for(unsigned i=0;i<3;i++){actual[i]=p->origin[i]+(double)p->count[i]/1280.;p->maximum[i]=fmax(p->maximum[i],actual[i]);p->minimum[i]=fmin(p->minimum[i],actual[i]);}
    CHECK(trajectory_step(&state,actual,.001,true)==0);
    double change[3];for(unsigned i=0;i<3;i++) {
        change[i]=state.output[i]-p->previous_output[i];p->previous_output[i]=state.output[i];CHECK(fabs(state.output[i])<=state.config.max_speed[i]+1e-8);p->peak[i]=fmax(p->peak[i],fabs(state.output[i]));
        MotionAxis guard={0};guard.config.limits_enabled=true;guard.config.min_mm=state.config.min[i];guard.config.max_mm=state.config.max[i];guard.config.deceleration=state.decel;
        CHECK(fabs(motion_limit_velocity(&guard,state.output[i],actual[i],.001))+1e-8>=fabs(state.output[i]));
    }
    CHECK(trajectory_norm(change)<=state.budget*.001+1e-8);
    for(unsigned i=0;i<3;i++) {
        unsigned slot=p->cycle%4;p->position[i]+=p->queue[slot][i]*.001;
        long value=lround(state.output[i]/100.*32767.);CHECK(value>=INT16_MIN&&value<=INT16_MAX);
        p->queue[slot][i]=(double)value*100./32767.;
        int64_t physical=llround(p->position[i]*1280.);uint16_t raw=(uint16_t)(physical+65000+i*200);
        int32_t delta=(int32_t)(uint16_t)(raw-p->raw[i]);if(delta>=32768)delta-=65536;
        p->count[i]+=delta;p->raw[i]=raw;
    }
    p->cycle++;
}
static Plant run(unsigned maximum) {
    Plant p;plant_init(&p);while(state.active){CHECK(p.cycle<maximum);plant_step(&p);}CHECK(state.finished&&!state.fault);
    CHECK(state.quality[0].samples>0&&state.quality[1].samples>0&&state.quality_invalid==0);
    int64_t before[3];memcpy(before,p.count,sizeof(before));for(unsigned j=0;j<20;j++)plant_step(&p);
    for(unsigned i=0;i<3;i++){CHECK(before[i]==p.count[i]);CHECK(fabs(p.origin[i]+p.count[i]/1280.-state.pieces[state.piece_count-1].end[i])<=state.config.tolerance[i]+1e-9);}
    return p;
}
static void max_speed_plants(void) {
    for(unsigned axis=0;axis<3;axis++)for(unsigned reverse=0;reverse<2;reverse++) {
        double a[3]={200.,200.,125.},b[3]={200.,200.,125.};a[axis]=axis==2?(reverse?25.:125.):(reverse?380.:20.);b[axis]=axis==2?(reverse?125.:25.):(reverse?20.:380.);
        double speed=axis==2?30.:100.;TrajectorySegment s=line(a,b,speed,0.);plan(&s,1);
        CHECK(state.segments[0].feed==speed);Plant p=run(30000);CHECK(p.peak[axis]>.99*speed);
        CHECK(p.maximum[axis]<=state.config.max[axis]+1./1280.);
        CHECK(p.minimum[axis]>=state.config.min[axis]-1./1280.);
    }
}
static void geometry_and_caps(void) {
    const double vectors[][3]={{3.,4.,12.},{1e-200,-2e-200,1e-209},{1e200,-2e200,1e191}};
    for(unsigned i=0;i<sizeof(vectors)/sizeof(vectors[0]);i++) {
        const double *v=vectors[i];
        double expected=hypot(hypot(v[0],v[1]),v[2]);
        CHECK(fabs(trajectory_norm(v)/expected-1.)<=4.*DBL_EPSILON);
    }
    TrajectoryConfig cfg=config();double a[3]={200.,200.,62.5},b[3]={200.,200.,62.5};b[2]=100.;TrajectorySegment s=line(a,b,100.,0.);plan(&s,1);
    CHECK(state.segments[0].feed==100.&&fabs(state.pieces[0].limit-30.)<1e-9);run(10000);
    s=line(a,b,0.,0.);plan(&s,1);CHECK(state.pieces[0].limit==30.&&state.pieces[0].requested_feed==0.);
    for(unsigned plane=17;plane<=19;plane++)for(unsigned cw=0;cw<2;cw++) {
        unsigned axes[3];trajectory_axes((int)plane,axes);TrajectorySegment arc={.kind=2,.plane=(int)plane,.source_line=30,.sweep=(cw?-1.:1.)*2.*TRAJECTORY_PI,.feed=100.,.blend_tolerance_mm=.002};
        for(unsigned i=0;i<3;i++)arc.center[i]=200.;
        arc.center[2]=62.5;memcpy(arc.start,arc.center,sizeof(arc.start));memcpy(arc.end,arc.center,sizeof(arc.end));
        arc.start[axes[0]]+=10.;arc.end[axes[0]]+=10.;arc.end[axes[2]]+=4.;plan(&arc,1);
        const TrajectoryCurve *c=&state.pieces[0];CHECK(fabs(c->length-hypot(20.*TRAJECTORY_PI,4.))<1e-9);CHECK(c->limit<100.&&c->limit>0.);
        for(unsigned j=0;j<=100;j++){double q=j/100.,p[3],d[3],dd[3],at[3],t[3];trajectory_curve_eval(c,q,p,d,dd);CHECK(trajectory_curve_at(c,q*c->length,at,t)==0);CHECK(fabs(trajectory_norm(t)-1.)<1e-12);CHECK(fabs(hypot(p[axes[0]]-arc.center[axes[0]],p[axes[1]]-arc.center[axes[1]])-10.)<1e-9);}
        run(30000);
    }
    trajectory_abort(&state,"test-new");cfg.max_speed[0]=NAN;CHECK(trajectory_begin(&state,next_id++,1,cfg,100.,100.)<0);
    cfg=config();CHECK(trajectory_begin(&state,next_id++,1,cfg,126.,100.)<0);CHECK(!strcmp(state.error,"acceleration-limit"));
}
static double segment_distance(const double p[3],const double a[3],const double b[3]) {
    double delta[3],v[3];for(unsigned i=0;i<3;i++){delta[i]=b[i]-a[i];v[i]=p[i]-a[i];}
    double t=fmax(0.,fmin(1.,trajectory_dot(v,delta)/trajectory_dot(delta,delta)));
    for(unsigned i=0;i<3;i++)v[i]=p[i]-a[i]-t*delta[i];
    return trajectory_norm(v);
}
static void joins(void) {
    double a[3]={20.,200.,100.},b[3]={200.,200.,100.},c[3]={380.,200.,100.};TrajectorySegment s[2]={line(a,b,100.,.002),line(b,c,100.,.002)};plan(s,2);
    CHECK(state.piece_count==2&&state.node[1]>99.);Plant p;plant_init(&p);bool crossed=false;
    while(state.active){plant_step(&p);if(state.segment_index==1&&!crossed){CHECK(state.velocity>99.);crossed=true;}}
    CHECK(crossed&&state.finished);
    s[0].blend_tolerance_mm=s[1].blend_tolerance_mm=0.;plan(s,2);CHECK(state.node[1]==0.);run(20000);
    c[0]=200.;c[1]=300.;s[0]=line(a,b,100.,.002);s[1]=line(b,c,100.,.002);plan(s,2);
    CHECK(state.piece_count==3&&state.pieces[1].kind==3&&state.node[1]>0.&&state.node[2]>0.);
    const TrajectoryCurve *blend=&state.pieces[1];CHECK(blend->deviation<=.002+1e-12);
    for(unsigned j=0;j<=1000;j++) {
        double pnt[3],d[3],dd[3],cross[3];trajectory_curve_eval(blend,j/1000.,pnt,d,dd);
        CHECK(fmin(segment_distance(pnt,a,b),segment_distance(pnt,b,c))<=.002+1e-10);
        cross[0]=d[1]*dd[2]-d[2]*dd[1];cross[1]=d[2]*dd[0]-d[0]*dd[2];cross[2]=d[0]*dd[1]-d[1]*dd[0];
        CHECK(trajectory_norm(cross)/pow(trajectory_norm(d),3)<=blend->curvature+1e-8);
    }
    run(40000);
    /* Reversal always stops, even G64. */
    s[1]=line(b,a,100.,.002);plan(s,2);CHECK(state.piece_count==2&&state.node[1]==0.);run(20000);
}
static void mixed_geometry_and_boundaries(void) {
    double a[3]={100.,190.,100.},b[3]={200.,190.,100.},c[3]={210.,200.,100.},d[3]={210.,300.,100.};
    TrajectorySegment s[3]={line(a,b,100.,.002),{.kind=2,.plane=17,.feed=100.,.sweep=TRAJECTORY_PI/2.,.blend_tolerance_mm=.002},line(c,d,100.,.002)};
    memcpy(s[1].start,b,sizeof(b));memcpy(s[1].end,c,sizeof(c));s[1].center[0]=200.;s[1].center[1]=200.;plan(s,3);
    CHECK(state.piece_count==3&&state.node[1]>0.&&state.node[2]>0.);run(30000);
    a[0]=200.;a[1]=100.;s[0]=line(a,b,100.,.002);plan(s,3);CHECK(state.piece_count==4&&state.pieces[1].kind==3);run(30000);
    /* Tangent continuous arcs change their normal plane without stopping. */
    TrajectorySegment arcs[2]={s[1],{.kind=2,.plane=19,.feed=100.,.sweep=-TRAJECTORY_PI/2.,.blend_tolerance_mm=.002}};
    memcpy(arcs[1].start,c,sizeof(c));arcs[1].end[0]=210.;arcs[1].end[1]=210.;arcs[1].end[2]=90.;arcs[1].center[1]=200.;arcs[1].center[2]=90.;plan(arcs,2);
    CHECK(state.piece_count==2&&state.node[1]>0.);run(20000);
    /* Simultaneous full-speed XY rapid, ending on three hard boundaries. */
    double lo[3]={40.,40.,25.},hi[3]={400.,400.,125.};TrajectorySegment rapid=line(lo,hi,0.,0.);plan(&rapid,1);Plant p=run(30000);
    CHECK(p.peak[0]>99.&&p.peak[1]>99.);
    for(unsigned i=0;i<3;i++)CHECK(p.maximum[i]<=state.config.max[i]+1./1280.);
}
static void pause_fault_and_lifecycle(void) {
    double a[3]={20.,200.,100.},b[3]={380.,200.,100.};TrajectorySegment s=line(a,b,100.,.002);plan(&s,1);Plant p;plant_init(&p);
    while(p.cycle<1000)plant_step(&p);
    double before_pause=state.elapsed;trajectory_request_pause(&state,true);
    while(!state.paused){CHECK(p.cycle<10000);plant_step(&p);}double stopped=state.progress;CHECK(state.active&&!state.finished&&stopped<state.length);
    double paused_elapsed=state.elapsed;CHECK(paused_elapsed>before_pause);
    for(unsigned i=0;i<500;i++){plant_step(&p);CHECK(state.elapsed==paused_elapsed);}
    CHECK(state.progress==stopped);
    trajectory_request_pause(&state,false);plant_step(&p);CHECK(state.elapsed>paused_elapsed);
    while(state.active){CHECK(p.cycle<30000);plant_step(&p);}CHECK(state.finished);
    CHECK(trajectory_start(&state,state.id,p.origin)==0&&state.finished);trajectory_abort(&state,"stopped");CHECK(trajectory_start(&state,state.id,p.origin)<0&&!state.active);
    plan(&s,1);plant_init(&p);double bad[3]={a[0]+3.,a[1],a[2]};CHECK(trajectory_step(&state,bad,.001,true)<0);CHECK(!strcmp(state.error,"following-error"));CHECK(state.output[0]==0.);
    plan(&s,1);plant_init(&p);CHECK(trajectory_step(&state,p.origin,.011,true)<0&&!strcmp(state.error,"cycle-gap"));
    plan(&s,1);plant_init(&p);CHECK(trajectory_step(&state,p.origin,.001,false)==0&&state.elapsed==0.);plant_step(&p);CHECK(trajectory_step(&state,p.origin,.001,false)<0&&!strcmp(state.error,"drive"));
    plan(&s,1);CHECK(trajectory_append(&state,state.id,1,s)<0&&!state.active);
    trajectory_abort(&state,"test");CHECK(trajectory_begin(&state,next_id++,2,config(),100.,100.)==0);CHECK(trajectory_append(&state,state.id,1,s)<0&&!strcmp(state.error,"upload-order"));
}
static void pauses_across_continuous_boundaries(void) {
    TrajectorySegment s[36];
    for(unsigned i=0;i<36;i++){double a[3]={20.+10.*i,200.,100.},b[3]={30.+10.*i,200.,100.};s[i]=line(a,b,100.,.002);}
    for(unsigned mode=0;mode<3;mode++) {
        plan(s,36);Plant p;plant_init(&p);unsigned when=mode==0?650:mode==1?2300:4300;
        while(p.cycle<when)plant_step(&p);
        unsigned before=state.piece_index;trajectory_request_pause(&state,true);
        if(mode==2){for(unsigned j=0;j<80;j++)plant_step(&p);}
        else {
            while(!state.paused){CHECK(p.cycle<15000);plant_step(&p);}
            CHECK(state.active&&state.piece_index>before);double progress=state.progress;
            for(unsigned j=0;j<10;j++)plant_step(&p);
            CHECK(state.progress==progress);
        }
        trajectory_request_pause(&state,false);while(state.active){CHECK(p.cycle<30000);plant_step(&p);}CHECK(state.finished);
    }
}
static void capacity(void) {
    trajectory_abort(&state,"test");CHECK(trajectory_begin(&state,next_id++,TRAJECTORY_MAX_SEGMENTS,config(),100.,100.)==0);
    for(unsigned i=0;i<TRAJECTORY_MAX_SEGMENTS;i++){double a[3]={20.+i%2,200.,100.},b[3]={21.-i%2,200.,100.};TrajectorySegment s=line(a,b,1.,.002);CHECK(trajectory_append(&state,state.id,i,s)==0);}
    CHECK(trajectory_commit(&state,state.id)==0);unsigned calls=prepare(1);CHECK(calls>TRAJECTORY_MAX_SEGMENTS*6&&state.piece_count==TRAJECTORY_MAX_SEGMENTS);
    trajectory_abort(&state,"test");CHECK(trajectory_begin(&state,next_id++,TRAJECTORY_MAX_SEGMENTS+1,config(),100.,100.)<0);
    trajectory_abort(&state,"test");CHECK(trajectory_begin(&state,next_id++,40,config(),100.,100.)==0);
    for(unsigned i=0;i<40;i++){double a[3]={20.+i*.001,200.,100.},b[3]={20.+(i+1)*.001,200.,100.};TrajectorySegment s=line(a,b,100.,.002);CHECK(trajectory_append(&state,state.id,i,s)==0);}
    CHECK(trajectory_commit(&state,state.id)==0);while(state.preparing)trajectory_prepare_step(&state,1);CHECK(state.fault&&!strcmp(state.error,"segment-density"));
    /* An unrelated fast segment must not reject a genuinely slow local
     * run of short pieces. The same40 pieces at F100 above remain invalid.
     */
    trajectory_abort(&state,"test");CHECK(trajectory_begin(&state,next_id++,41,config(),100.,100.)==0);
    double a[3]={20.,200.,100.},b[3]={21.,200.,100.};TrajectorySegment fast=line(a,b,100.,.002);CHECK(trajectory_append(&state,state.id,0,fast)==0);
    for(unsigned i=0;i<40;i++){double lo[3]={21.+i*.001,200.,100.},hi[3]={21.+(i+1)*.001,200.,100.};TrajectorySegment slow=line(lo,hi,1.,.002);CHECK(trajectory_append(&state,state.id,i+1,slow)==0);}
    CHECK(trajectory_commit(&state,state.id)==0);prepare(1);CHECK(state.max_feed==100.&&state.piece_count==41);run(10000);
}
int main(void) {geometry_and_caps();max_speed_plants();joins();mixed_geometry_and_boundaries();pause_fault_and_lifecycle();pauses_across_continuous_boundaries();capacity();printf("trajectory: %llu checks passed\n",(unsigned long long)checks);return 0;}
