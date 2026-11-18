/* Native override: unchanged geometry, bounded replan at zero physical speed.
 * Four-cycle delayed, 16-bit wrapped/count-quantized, velocity-quantized plant.
 */
#include "../../src/backend/ethercat/trajectory.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
static TrajectoryState state;
static uint64_t next_id=1,checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"override FAIL line%d: %s phase=%s error=%s ovrerror=%s piece=%u s=%.9f v=%.9f\n",__LINE__,#x,trajectory_phase_name(&state),state.error?state.error:"",state.override_error?state.override_error:"",state.piece_index,state.piece_s,state.velocity);exit(1);}}while(0)
static TrajectoryConfig config(void) {
    TrajectoryConfig c={0};for(unsigned i=0;i<3;i++){c.min[i]=0;c.max[i]=i==2?125:400;c.max_speed[i]=i==2?30:100;c.kv[i]=i==2?5:10;
        c.max_error[i]=2;c.tracking_tolerance[i]=i==2?.01:.001;c.tolerance[i]=i==2?.01:.002;c.acceleration[i]=c.deceleration[i]=i==2?125:250;c.position_epsilon[i]=2./1280.;}
    return c;
}
static TrajectorySegment line(double x,double y,double z,double ex,double ey,double ez,double feed,double blend) {
    return (TrajectorySegment){.kind=1,.plane=17,.source_line=1,.start={x,y,z},.end={ex,ey,ez},.feed=feed,.blend_tolerance_mm=blend};
}
static void plan(const TrajectorySegment *segments,unsigned count) {
    trajectory_abort(&state,"new");CHECK(!trajectory_begin(&state,next_id++,count,config(),100,100));
    for(unsigned i=0;i<count;i++)CHECK(!trajectory_append(&state,state.id,i,segments[i]));
    CHECK(!trajectory_commit(&state,state.id));unsigned calls=0;
    while(state.preparing){CHECK(++calls<100000);CHECK(trajectory_prepare_step(&state,8)>=0);}CHECK(state.ready&&!state.active&&state.override_percent==100.);
}
static uint64_t hash_bytes(uint64_t hash,const void *bytes,size_t size) {
    const unsigned char *p=bytes;for(size_t i=0;i<size;i++){hash^=p[i];hash*=UINT64_C(1099511628211);}return hash;
}
static uint64_t geometry_hash(void) {
    uint64_t h=hash_bytes(UINT64_C(1469598103934665603),state.segments,state.count*sizeof(*state.segments));
    h=hash_bytes(h,&state.config,sizeof(state.config));h=hash_bytes(h,state.meta,state.count*sizeof(*state.meta));
    for(unsigned i=0;i<state.piece_count;i++) {
        const TrajectoryCurve *c=&state.pieces[i];
        const double scalar[]={c->sweep,c->radius,c->angle,c->axial,c->length,c->curvature,c->deviation,c->distance,c->requested_feed};
        h=hash_bytes(h,scalar,sizeof(scalar));h=hash_bytes(h,c->start,sizeof(c->start));h=hash_bytes(h,c->end,sizeof(c->end));
        h=hash_bytes(h,c->center,sizeof(c->center));h=hash_bytes(h,c->control,sizeof(c->control));h=hash_bytes(h,c->lut,sizeof(c->lut));
        h=hash_bytes(h,c->tangent_max,sizeof(c->tangent_max));h=hash_bytes(h,&c->kind,sizeof(c->kind));h=hash_bytes(h,&c->stop_after,sizeof(c->stop_after));
    }
    return h;
}
typedef struct {double actual[3],physical[3],queue[4][3],previous[3],peak[4];int64_t count[3];uint16_t raw[3];unsigned cycles;} Plant;
static void plant_init(Plant *p) {
    memset(p,0,sizeof(*p));for(unsigned i=0;i<3;i++){p->count[i]=llround(state.pieces[0].start[i]*1280.);p->raw[i]=(uint16_t)p->count[i];p->physical[i]=p->actual[i]=p->count[i]/1280.;}
    CHECK(!trajectory_start(&state,state.id,p->actual));
}
static void plant_step(Plant *p) {
    CHECK(!trajectory_step(&state,p->actual,.001,true));double change[3];
    for(unsigned i=0;i<3;i++){change[i]=state.output[i]-p->previous[i];p->previous[i]=state.output[i];CHECK(fabs(state.output[i])<=state.config.max_speed[i]+1e-8);}
    CHECK(trajectory_norm(change)<=state.budget*.001+1e-8);
    if(state.segment_index<4)p->peak[state.segment_index]=fmax(p->peak[state.segment_index],state.velocity);
    for(unsigned i=0;i<3;i++) {
        unsigned slot=p->cycles%4;p->physical[i]+=p->queue[slot][i]*.001;p->queue[slot][i]=round(state.output[i]*327.67)/327.67;
        uint16_t raw=(uint16_t)(int64_t)llround(p->physical[i]*1280.);int32_t delta=(int32_t)(uint16_t)(raw-p->raw[i]);if(delta>=32768)delta-=65536;
        p->count[i]+=delta;p->raw[i]=raw;p->actual[i]=p->count[i]/1280.;CHECK(p->actual[i]>=state.config.min[i]-state.config.position_epsilon[i]&&p->actual[i]<=state.config.max[i]+state.config.position_epsilon[i]);
    }
    p->cycles++;
}
static unsigned replan(unsigned budget,Plant *plant) {
    uint64_t geometry=geometry_hash();double elapsed=state.elapsed,progress=state.progress,s=state.piece_s;unsigned piece=state.piece_index,calls=0;
    while(state.override_preparing) {
        CHECK(++calls<100000);CHECK(trajectory_override_prepare_step(&state,budget)>=0);
        if(plant)plant_step(plant);
        CHECK(state.elapsed==elapsed&&state.progress==progress&&state.piece_index==piece&&state.piece_s==s&&geometry_hash()==geometry);
        for(unsigned i=0;i<3;i++)CHECK(state.output[i]==0.);
    }
    CHECK(state.override_applied_revision==state.override_revision);return calls;
}
static void before_start_and_rapid(void) {
    TrajectorySegment segments[]={line(20,200,100,200,200,100,40,0),line(200,200,100,300,200,100,0,0)};
    plan(segments,2);double rapid=state.pieces[1].limit,total=state.total;uint64_t geometry=geometry_hash();
    CHECK(!trajectory_override(&state,state.id,1,50));CHECK(state.override_preparing&&!state.ready&&!state.active&&state.override_percent==100.);
    CHECK(!trajectory_override(&state,state.id,1,50));CHECK(trajectory_override(&state,state.id,1,25)<0);
    CHECK(trajectory_override(&state,state.id,2,25)<0&&state.override_revision==1);
    CHECK(replan(1,NULL)>=7);CHECK(state.ready&&!state.active&&state.override_percent==50.&&state.total>total);
    CHECK(state.pieces[0].limit==20.&&state.pieces[0].requested_feed==40.&&state.pieces[1].limit==rapid&&geometry_hash()==geometry);
    Plant plant;plant_init(&plant);while(state.active){CHECK(plant.cycles<30000);plant_step(&plant);}CHECK(state.finished&&plant.peak[0]<=20.+1e-8&&plant.peak[0]>19.99&&plant.peak[1]>70.);
    CHECK(trajectory_override(&state,state.id,2,25)<0&&!state.active);
    segments[1].feed=30.;segments[1].rapid=true;plan(segments,2);
    CHECK(!trajectory_override(&state,state.id,1,25));replan(8,NULL);
    CHECK(state.pieces[0].limit==10.&&state.pieces[1].limit==30.&&state.segments[1].feed==30.);
}
static void pause_and_resume(void) {
    TrajectorySegment segments[]={line(20,200,100,200,200,100,40,.002),line(200,200,100,240,240,100,40,.002),line(240,240,100,200,280,90,40,.002)};
    plan(segments,3);Plant plant;plant_init(&plant);for(unsigned i=0;i<1500;i++)plant_step(&plant);
    double original_output=state.output[0];CHECK(trajectory_override(&state,state.id,1,50)<0&&state.output[0]==original_output&&!state.fault);
    trajectory_request_pause(&state,true);while(!state.paused){CHECK(plant.cycles<6000);plant_step(&plant);}CHECK(state.quiet>=5&&state.velocity==0.);
    uint64_t geometry=geometry_hash();double progress=state.progress,elapsed=state.elapsed,total=state.total;
    state.boundary_hold=true; /* A later event is armed; the boundary has not been reached. */
    CHECK(!trajectory_override(&state,state.id,1,25));trajectory_request_pause(&state,false);CHECK(state.paused&&state.requested_pause);
    CHECK(replan(1,&plant)>1);CHECK(state.paused&&state.requested_pause&&state.override_percent==25.&&state.elapsed==elapsed&&state.progress==progress&&state.total>total&&state.boundary_hold);
    int64_t count=plant.count[0];for(unsigned i=0;i<20;i++)plant_step(&plant);CHECK(plant.count[0]==count&&state.elapsed==elapsed);
    CHECK(!trajectory_override(&state,state.id,2,100));replan(8,&plant);CHECK(state.override_percent==100.&&state.paused);
    CHECK(!trajectory_override(&state,state.id,3,50));replan(8,&plant);CHECK(state.override_percent==50.&&state.paused&&geometry_hash()==geometry);
    CHECK(trajectory_override(&state,state.id,2,100)<0&&state.override_percent==50.);
    state.boundary_hold=false;trajectory_request_pause(&state,false);while(state.active){CHECK(plant.cycles<50000);plant_step(&plant);}CHECK(state.finished&&!state.fault);
}
static void feed_semantics_and_minimum(void) {
    TrajectorySegment z=line(200,200,20,200,200,100,100,0);plan(&z,1);CHECK(state.pieces[0].limit==30.);
    CHECK(!trajectory_override(&state,state.id,1,50));replan(1,NULL);CHECK(state.pieces[0].limit==30.); /* min(F*50%, native30), not 30*50%. */
    CHECK(!trajectory_override(&state,state.id,2,10));replan(1,NULL);CHECK(state.pieces[0].limit==10.&&state.segments[0].feed==100.);
    TrajectorySegment arc={.kind=2,.plane=17,.source_line=1,.start={210,200,100},.end={210,200,100},.center={200,200,0},.sweep=2.*TRAJECTORY_PI,.feed=100};
    plan(&arc,1);double cap=state.pieces[0].limit;CHECK(cap<25.);
    CHECK(!trajectory_override(&state,state.id,1,50));replan(8,NULL);CHECK(state.pieces[0].limit==cap);
    CHECK(!trajectory_override(&state,state.id,2,1));replan(8,NULL);CHECK(state.pieces[0].limit==1.);
    TrajectorySegment tiny=line(200,200,100,201,200,100,5,0);plan(&tiny,1);CHECK(!trajectory_override(&state,state.id,1,1));replan(8,NULL);
    Plant plant;plant_init(&plant);while(state.active){CHECK(plant.cycles<30000);plant_step(&plant);}CHECK(state.finished&&plant.peak[0]<=.05+1e-9&&fabs(plant.actual[0]-201)<=.002);
}
static void rejection_and_barriers(void) {
    TrajectorySegment s=line(20,200,100,200,200,100,40,0);plan(&s,1);uint64_t geometry=geometry_hash();
    const double values[]={NAN,INFINITY,0.,-1.,100.01};for(unsigned i=0;i<sizeof(values)/sizeof(*values);i++)CHECK(trajectory_override(&state,state.id,1,values[i])<0&&state.ready&&!state.fault&&geometry_hash()==geometry);
    CHECK(trajectory_override(&state,state.id+1,1,50)<0);CHECK(trajectory_override(&state,state.id,0,50)<0);
    CHECK(trajectory_override(&state,state.id,TRAJECTORY_MAX_OVERRIDE_REVISION+1,50)<0);
    state.boundary_hold=state.boundary_wait=true;CHECK(trajectory_override(&state,state.id,1,50)<0&&!strcmp(state.override_error,"override-event-wait"));state.boundary_hold=state.boundary_wait=false;
    state.boundary_ready=true;CHECK(trajectory_override(&state,state.id,1,50)<0);state.boundary_ready=false;
    CHECK(!trajectory_override(&state,state.id,1,50));CHECK(trajectory_override_prepare_step(&state,0)==0&&state.override_preparing);
    trajectory_abort(&state,"lease");CHECK(!state.override_preparing&&!state.active&&!state.ready&&state.output[0]==0.);
    CHECK(trajectory_override(&state,state.id,1,50)<0&&!state.active);
    plan(&s,1);CHECK(state.override_revision==0&&state.override_percent==100.);
    CHECK(!trajectory_override(&state,state.id,1,100));CHECK(!state.override_preparing&&state.override_applied_revision==1&&state.override_remaining_seconds==state.total);
}
static void bounded_prepare(void) {
    TrajectorySegment segments[256];for(unsigned i=0;i<256;i++)segments[i]=line(20+i%2,200,100,21-i%2,200,100,5,0);
    plan(segments,256);CHECK(!trajectory_override(&state,state.id,1,25));CHECK(replan(1,NULL)==3*state.piece_count+1);
    CHECK(!trajectory_override(&state,state.id,2,100));unsigned calls=replan(UINT_MAX,NULL);CHECK(calls>=((3*state.piece_count+1)+31)/32&&calls<100);
}
int main(void) {
    before_start_and_rapid();pause_and_resume();feed_semantics_and_minimum();rejection_and_barriers();bounded_prepare();
    printf("native override: %llu checks passed\n",(unsigned long long)checks);return 0;
}
