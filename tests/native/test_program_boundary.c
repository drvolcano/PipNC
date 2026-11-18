/* Portable integration check: program events hold an exact native geometry
 * boundary, without restarting the plan or inventing a zero-length segment. */
#include "../../src/backend/ethercat/trajectory.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void tick(TrajectoryState *p,double raw[3],double actual[3]) {
    assert(trajectory_step(p,actual,.001,true)==0);
    for(unsigned a=0;a<3;a++) {
        raw[a]+=p->output[a]*.001;
        actual[a]=round(raw[a]*1280.)/1280.;
        assert(fabs(p->output[a])<=50.+1e-8);
    }
}
int main(void) {
    TrajectoryState *p=calloc(1,sizeof(*p));assert(p);
    TrajectoryConfig config={0};
    for(unsigned a=0;a<3;a++) {
        config.min[a]=-100;config.max[a]=100;config.max_speed[a]=50;config.kv[a]=10;
        config.max_error[a]=2;config.tracking_tolerance[a]=.001;config.tolerance[a]=.002;
        config.acceleration[a]=config.deceleration[a]=100;
    }
    assert(trajectory_begin(p,1,2,config,20,20)==0);
    TrajectorySegment first={.kind=1,.plane=17,.source_line=1,.end={10,0,0},.feed=10,.blend_tolerance_mm=.01,.barrier_after=true};
    TrajectorySegment second={.kind=1,.plane=17,.source_line=3,.start={10,0,0},.end={20,0,0},.feed=10,.blend_tolerance_mm=.01};
    assert(trajectory_append(p,1,0,first)==0);assert(trajectory_append(p,1,1,second)==0);
    assert(trajectory_commit(p,1)==0);
    while(trajectory_prepare_step(p,4)==0){}
    assert(p->ready&&!p->fault);assert(p->piece_count==2);assert(p->pieces[0].stop_after);
    double raw[3]={0},actual[3]={0};assert(trajectory_start(p,1,actual)==0);
    p->boundary_hold=true;
    unsigned ticks=0;
    while(!p->boundary_ready&&ticks++<10000)tick(p,raw,actual);
    assert(p->boundary_ready&&p->active&&!p->finished&&p->piece_index==0);
    assert(fabs(actual[0]-10)<=.002);assert(p->output[0]==0);
    for(unsigned i=0;i<1000;i++) {
        tick(p,raw,actual);assert(p->boundary_ready&&p->piece_index==0&&p->active&&!p->finished);
        assert(p->output[0]==0&&fabs(actual[0]-10)<=.002);
    }
    /* The same plan continues only after the event manager releases it. */
    p->boundary_hold=false;tick(p,raw,actual);
    assert(!p->boundary_ready&&p->piece_index==1&&p->id==1);
    ticks=0;
    while(!p->finished&&ticks++<10000)tick(p,raw,actual);
    assert(p->finished&&!p->active&&!p->fault&&fabs(actual[0]-20)<=.002);
    free(p);puts("Native event boundary hold/release with quantized feedback passed.");return 0;
}
