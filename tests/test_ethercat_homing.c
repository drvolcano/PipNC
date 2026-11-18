/* Deterministic 1-ms plant tests: no services, sockets, master, or hardware. */
#include "../src/backend/ethercat/homing.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    HomingCycle home;
    MotionAxis motion[3];
    double actual[3], delayed[3], delayed_twice[3];
    unsigned pressed;
} Plant;
static void setup(Plant *p,unsigned initially_pressed) {
    memset(p,0,sizeof(*p));
    HomingConfig config[3];
    for(unsigned i=0;i<3;i++) {
        config[i]=(HomingConfig){.di_bit=i,.debounce_cycles=5,.seek_sign=i==1?-1:1,
            .seek_speed=1.,.release_speed=.5,.acceleration=50.,.search_mm=2.,.release_mm=.5,
            .home_mm=i==0?400.:i==1?0.:125.,.min_mm=0.,.max_mm=i==0?400.:i==1?650.:125.};
        MotionConfig m={.max_speed=50.,.acceleration=50.,.deceleration=50.,.kv=5.,
                        .max_error=2.,.tolerance=.001,.limit_epsilon=.0015625};
        motion_init(&p->motion[i],m);
        p->actual[i]=(initially_pressed&(1U<<i))?config[i].seek_sign*.25:0.;
    }
    p->pressed=initially_pressed;homing_init(&p->home,config);
    assert(homing_start(&p->home,p->motion,100,p->actual,(uint8_t)p->pressed)==0);
}
static int step(Plant *p,bool automatic_switches) {
    int result=homing_step(&p->home,p->motion,p->actual,(uint8_t)p->pressed,.001,true);
    for(unsigned i=0;i<3;i++) {
        if(p->home.active && p->home.axis==(int)i)motion_step(&p->motion[i],p->actual[i],.001,true);
        assert(!p->motion[i].fault);
        p->actual[i]+=p->delayed_twice[i]*.001;
        p->delayed_twice[i]=p->delayed[i];
        p->delayed[i]=p->home.active && p->home.axis==(int)i?p->motion[i].output_velocity:0.;
        if(automatic_switches) {
            const double position=p->actual[i]*p->home.config[i].seek_sign;
            if(position>=.2)p->pressed|=1U<<i;
            if(position<=.15)p->pressed&=~(1U<<i);
        }
    }
    return result;
}
static void full_cycle(unsigned initial) {
    Plant p;setup(&p,initial);unsigned previous=0;int completions=0;
    const unsigned masks[3]={4,6,7};
    for(int cycle=0;cycle<10000 && p.home.active;cycle++) {
        assert(step(&p,true)==0);
        if(p.home.reference_mask!=previous) {
            assert(p.home.reference_mask==masks[completions++]);previous=p.home.reference_mask;
            for(unsigned i=0;i<3;i++)if(previous&(1U<<i)) {
                assert(fabs(p.actual[i]-p.home.origin_mm[i]-p.home.config[i].home_mm)<1e-9);
                assert(p.motion[i].config.limits_enabled);
                assert(p.motion[i].output_velocity==0. && !p.motion[i].enabled);
            }
        }
    }
    assert(!p.home.active && p.home.phase==HOME_COMPLETE && p.home.reference_mask==7 && completions==3);
    assert(p.home.id==100 && p.home.axis==-1);
    assert(homing_start(&p.home,p.motion,100,p.actual,(uint8_t)p.pressed)<0);
    homing_invalidate(&p.home,p.motion,p.actual,"stopped",false);
    assert(p.home.phase==HOME_ABORTED && p.home.reference_mask==0 && p.home.id==100);
}
static void faults_and_edge_stop(void) {
    Plant p;setup(&p,0);
    while(p.home.phase!=HOME_SEEK)assert(step(&p,false)==0);
    p.pressed=1; /* Foreign X pulse during Z search: no debounce delay. */
    assert(step(&p,false)<0 && !strcmp(p.home.error,"foreign-reference") && !p.home.reference_mask);
    setup(&p,0);
    while(p.home.phase!=HOME_SEEK)assert(step(&p,false)==0);
    p.actual[2]-=.02;
    assert(step(&p,false)<0 && !strcmp(p.home.error,"wrong-direction"));
    setup(&p,0);
    for(int i=0;i<4000 && p.home.active;i++)step(&p,false);
    assert(!p.home.active && !strcmp(p.home.error,"seek-travel") && p.home.reference_mask==0);
    setup(&p,7);
    for(int i=0;i<2000 && p.home.active;i++)step(&p,false);
    assert(!p.home.active && !strcmp(p.home.error,"release-travel") && p.home.reference_mask==0);
    setup(&p,0);
    while(p.home.phase!=HOME_SEEK)assert(step(&p,false)==0);
    for(int i=0;i<30;i++)assert(step(&p,false)==0);
    const double moving=p.motion[2].output_velocity;
    p.pressed=4;
    assert(step(&p,false)==0 && p.home.phase==HOME_SEEK_BRAKING);
    assert(p.motion[2].target_velocity==0. && p.motion[2].output_velocity<moving);
    p.pressed=0;
    for(int i=0;i<5 && p.home.active;i++)step(&p,false);
    assert(!p.home.active && !strcmp(p.home.error,"unstable-press"));
    setup(&p,7);
    while(p.home.phase!=HOME_RELEASE)assert(step(&p,false)==0);
    for(int i=0;i<20;i++)assert(step(&p,false)==0);
    p.pressed&=~4U;
    assert(step(&p,false)==0 && p.home.phase==HOME_RELEASE_BRAKING);
    homing_invalidate(&p.home,p.motion,p.actual,"stopped",false);
    assert(p.home.reference_mask==0 && p.motion[2].output_velocity==0. && !p.motion[2].enabled);
    setup(&p,0);
    for(int i=0;i<501 && p.home.active;i++)homing_step(&p.home,p.motion,p.actual,0,.001,false);
    assert(!p.home.active && !strcmp(p.home.error,"phase-timeout"));
    setup(&p,0);
    assert(homing_step(&p.home,p.motion,p.actual,0,.011,true)<0 && !strcmp(p.home.error,"cycle-gap"));
    setup(&p,1);
    assert(step(&p,false)==0);p.pressed=0;assert(step(&p,false)==0);p.pressed=1;
    assert(step(&p,false)<0 && !strcmp(p.home.error,"foreign-reference"));
}
static void bounded_moves(double sign) {
    MotionConfig c={.max_speed=50.,.acceleration=100.,.deceleration=100.,.kv=5.,.max_error=2.,
        .tolerance=.001,.limits_enabled=true,.min_mm=0.,.max_mm=100.,.limit_epsilon=.0016};
    MotionAxis m;motion_init(&m,c);double actual=sign>0?0.:100.;
    assert(motion_velocity(&m,1,sign*50.,actual,100.,100.)==0);
    double delay=0.,delay2=0.;bool limited=false,braked=false,correction_limited=false;
    for(int i=0;i<7000;i++) {
        double previous=m.output_velocity;
        motion_step(&m,actual,.001,true);
        assert(!m.fault && actual>=-.0016 && actual<=100.0016);
        limited|=m.limited;
        if(m.limited && fabs(m.ramp_velocity+m.config.kv*m.error_mm)>fabs(m.output_velocity)+1e-4)
            correction_limited=true;
        if(fabs(previous)>40. && fabs(m.output_velocity)<fabs(previous))braked=true;
        actual+=delay2*.001;delay2=delay;delay=m.output_velocity;
    }
    assert(limited && braked && correction_limited && fabs(m.output_velocity)<1e-8);
    assert(fabs(actual-(sign>0?100.:0.))<.002);
    assert(motion_velocity(&m,1,-sign*5.,actual,100.,100.)==0);
    motion_step(&m,actual,.001,true);assert(!m.fault && m.output_velocity*sign<0.);
    motion_stop(&m,sign>0?100.:0.);
    assert(motion_velocity(&m,2,sign*50.,sign>0?100.:0.,100.,100.)==0);
    motion_step(&m,sign>0?100.:0.,.001,true);
    assert(!m.fault && m.output_velocity==0. && m.limited);
    motion_step(&m,sign>0?100.01:-.01,.001,true);assert(m.fault);
    motion_init(&m,c);actual=sign>0?0.:100.;
    assert(motion_relative(&m,3,sign*100.,25.,actual,100.,100.)==0);
    for(int i=0;i<10000 && !m.finished;i++) {
        if(i%20==0)assert(motion_relative(&m,3,sign*100.,25.,actual,100.,100.)==0);
        motion_step(&m,actual,.001,true);assert(!m.fault);actual+=m.output_velocity*.001;
    }
    assert(m.finished && fabs(actual-(sign>0?100.:0.))<=c.tolerance);
    motion_stop(&m,actual);
    assert(motion_relative(&m,4,sign*101.,25.,sign>0?0.:100.,100.,100.)<0 && m.fault);
}
int main(void) {
    full_cycle(0);full_cycle(7);full_cycle(1);full_cycle(2);full_cycle(4);
    faults_and_edge_stop();bounded_moves(1.);bounded_moves(-1.);
    HomingConfig bad={.di_bit=0,.debounce_cycles=5,.seek_sign=1,.seek_speed=5,.release_speed=2,
        .acceleration=250,.search_mm=410,.release_mm=6,.home_mm=0,.min_mm=0,.max_mm=400};
    assert(!homing_config_valid(bad,50.));
    puts("Native ZYX homing, initial held switches, edges, bounded failure, origin and soft-limit plant tests passed.");
    return 0;
}
