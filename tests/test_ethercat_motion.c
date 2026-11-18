/* Hardware-free tests of the same header compiled into the cyclic bridge. */
#include "../src/backend/ethercat/motion.h"
#include <assert.h>
#include <stdio.h>

static MotionConfig config(void) {
    return (MotionConfig){.max_speed=50.,.acceleration=100.,.deceleration=100.,
                          .kv=5.,.max_error=2.,.tolerance=.001};
}

static void close_to(double actual,double expected,double tolerance) {
    assert(isfinite(actual)); assert(fabs(actual-expected)<=tolerance);
}

static void velocity_and_reversal(void) {
    MotionAxis m; motion_init(&m,config());
    assert(motion_velocity(&m,1,10.,0.,100.,100.)==0);
    double actual=0.;
    for(int i=0;i<100;i++) {
        const double before=m.ramp_velocity;
        const double before_output=m.output_velocity;
        motion_step(&m,actual,.001,true);
        assert(!m.fault && m.enabled && m.mode==MOTION_VELOCITY);
        assert(m.ramp_velocity>=before && m.ramp_velocity-before<=.10000001);
        assert(fabs(m.output_velocity-before_output)<=.10000001);
        actual+=m.output_velocity*.001;
    }
    close_to(m.ramp_velocity,10.,1e-8);
    const double target=m.target_mm;
    assert(motion_velocity(&m,1,-10.,actual,100.,100.)==0);
    close_to(m.target_mm,target,1e-12); /* Renewal must not reset reference. */
    bool crossed_zero=false;
    for(int i=0;i<220;i++) {
        const double before=m.ramp_velocity;
        const double before_output=m.output_velocity;
        motion_step(&m,actual,.001,true);
        assert(fabs(m.ramp_velocity-before)<=.10000001);
        assert(fabs(m.output_velocity-before_output)<=.10000001);
        if(fabs(m.ramp_velocity)<1e-8) crossed_zero=true;
        if(m.ramp_velocity<0.) assert(crossed_zero);
        actual+=m.output_velocity*.001;
    }
    close_to(m.ramp_velocity,-10.,1e-8);
    assert(!m.fault && m.target_mm<target);
}

static void feedback_correction_obeys_physical_ramps(void) {
    MotionAxis m;motion_init(&m,config());
    assert(motion_velocity(&m,1,5.,0.,100.,100.)==0);
    double actual=0.;
    for(int i=0;i<200;i++) {motion_step(&m,actual,.001,true);actual+=m.output_velocity*.001;}
    actual-=1.; /* Feedback disturbance smaller than the following-error trip. */
    bool correction_applied=false;
    for(int i=0;i<2500;i++) {
        const double old=m.output_velocity;
        motion_step(&m,actual,.001,true);
        assert(!m.fault && fabs(m.output_velocity-old)<=.10000001);
        if(m.output_velocity>5.01)correction_applied=true;
        actual+=m.output_velocity*.001;
    }
    assert(correction_applied && fabs(m.error_mm)<.002);
    const double held_output=m.output_velocity;
    assert(motion_velocity(&m,2,-5.,actual,100.,100.)==0);
    close_to(m.output_velocity,held_output,1e-12);
    motion_step(&m,actual,.001,true);
    assert(fabs(m.output_velocity-held_output)<=.10000001);

    motion_stop(&m,actual);
    assert(motion_relative(&m,3,0.,5.,actual,100.,100.)==0);
    actual-=.1;
    motion_step(&m,actual,.001,true);
    assert(m.ramp_velocity==0. && m.output_velocity>0. && !m.finished);
    assert(motion_relative(&m,4,1.,5.,actual,100.,100.)==-1);
    assert(m.fault && m.output_velocity==0.);
}

static void relative_delayed_plant(double distance) {
    MotionAxis m;motion_init(&m,config());
    const double origin=12.3;
    assert(motion_relative(&m,42,distance,12.,origin,100.,100.)==0);
    double actual=origin,previous_output=0.,previous_previous_output=0.;
    bool reference_finished_before_feedback=false;
    int completion=-1;
    for(int i=0;i<10000;i++) {
        if(i%20==0) {
            const double goal=m.final_mm,target=m.target_mm;
            assert(motion_relative(&m,42,distance,12.,actual,100.,100.)==0);
            close_to(m.final_mm,goal,1e-12);close_to(m.target_mm,target,1e-12);
        }
        motion_step(&m,actual,.001,true);
        assert(!m.fault && fabs(m.output_velocity)<=50.);
        if(fabs(m.target_mm-m.final_mm)<1e-12 && fabs(actual-m.final_mm)>.001)
            reference_finished_before_feedback=true;
        /* Two-cycle transport delay plus a small plant loss exercises P correction. */
        actual+=previous_previous_output*.001*.997;
        previous_previous_output=previous_output;previous_output=m.output_velocity;
        if(m.finished) {completion=i;break;}
    }
    assert(reference_finished_before_feedback && completion>0);
    close_to(actual,origin+distance,.0011);
    assert(m.enabled && m.finished && fabs(m.ramp_velocity)<1e-9);
    const double finished_target=m.target_mm;
    assert(motion_relative(&m,42,distance,12.,actual,100.,100.)==0);
    close_to(m.target_mm,finished_target,1e-12);
    motion_stop(&m,actual);
    assert(!m.enabled && !m.finished && !m.fault && m.output_velocity==0.);
    assert(m.command_id==42);
    assert(motion_relative(&m,42,distance,12.,actual,100.,100.)==-1);
    assert(!m.enabled && m.fault); /* An old renewal never restarts a stopped move. */
    motion_stop(&m,actual);
    assert(motion_relative(&m,43,-distance,12.,actual,100.,100.)==0);
}

static void normal_release_delayed_plant(double direction) {
    MotionAxis m;motion_init(&m,config());
    assert(motion_velocity(&m,70,direction*5.,0.,100.,20.)==0);
    double actual=0.,delayed=0.,delayed_twice=0.;
    for(int i=0;i<500;i++) {
        motion_step(&m,actual,.001,true);
        assert(!m.fault && !m.finished);
        actual+=delayed_twice*.001*.997;
        delayed_twice=delayed;delayed=m.output_velocity;
    }
    const double release_position=actual,release_velocity=m.ramp_velocity;
    assert(motion_velocity(&m,70,0.,actual,100.,20.)==0);
    assert(m.enabled && !m.finished && m.output_velocity*direction>4.);
    bool feedback_after_output_stop=false;
    int completion=-1;
    for(int i=0;i<5000;i++) {
        if(i%20==0)assert(motion_velocity(&m,70,0.,actual,100.,20.)==0);
        const double previous=m.output_velocity;
        motion_step(&m,actual,.001,true);
        assert(m.enabled && !m.fault);
        assert(m.output_velocity*direction>=-1e-12 && fabs(m.output_velocity)<=fabs(previous)+1e-12);
        const double limit=(fabs(m.output_velocity)<fabs(previous)?20.:100.)*.001;
        assert(fabs(m.output_velocity-previous)<=limit+1e-8);
        actual+=delayed_twice*.001*.997;
        delayed_twice=delayed;delayed=m.output_velocity;
        if(m.output_velocity==0. && delayed_twice!=0.) {feedback_after_output_stop=true;assert(!m.finished);}
        if(m.finished) {completion=i;break;}
    }
    assert(feedback_after_output_stop && completion>0);
    assert((completion+1)*.001>=fabs(release_velocity)/20.);
    assert((actual-release_position)*direction>.5);
    assert(m.ramp_velocity==0. && m.output_velocity==0. && m.enabled);
    assert(fabs(m.target_mm-actual)<=m.config.tolerance);
    assert(motion_velocity(&m,70,0.,actual,100.,20.)==0 && m.finished);
    /* An explicitly resumed velocity must clear completion before the next
     * process-data cycle, even while reusing the active velocity command ID. */
    assert(motion_velocity(&m,70,direction*5.,actual,100.,20.)==0);
    assert(!m.finished && m.settled_samples==0);
    motion_step(&m,actual,.001,true);
    assert(m.output_velocity*direction>0.);
    assert(motion_velocity(&m,70,0.,actual,100.,20.)==0);
    motion_step(&m,actual,.001,true);
    assert(m.output_velocity!=0. && !m.finished);
    /* Explicit STOP keeps its immediate disable semantics during a normal
     * release ramp; it does not wait for this completion handshake. */
    motion_stop(&m,actual);
    assert(!m.enabled && !m.finished && m.output_velocity==0. && m.ramp_velocity==0.);
}

static void zero_velocity_completion_needs_feedback_settling(void) {
    MotionAxis m;motion_init(&m,config());
    assert(motion_velocity(&m,1,0.,3.,100.,100.)==0);
    for(int i=0;i<10;i++)motion_step(&m,3.,.001,false);
    assert(!m.finished && m.settled_samples==0);
    for(int i=0;i<4;i++) {motion_step(&m,3.,.001,true);assert(!m.finished);}
    motion_step(&m,3.,.001,true);assert(m.finished && m.enabled);
    motion_step(&m,3.,.001,false);assert(!m.finished && m.settled_samples==0);
    for(int i=0;i<5;i++)motion_step(&m,3.,.001,true);
    assert(m.finished);
    /* A velocity stop observes the real stop and never returns to an old anchor. */
    motion_step(&m,2.9,.001,true);
    assert(m.ramp_velocity==0. && m.output_velocity==0. && !m.finished);
    for(int i=0;i<5;i++)motion_step(&m,2.9,.001,true);
    assert(m.finished && m.target_mm==2.9);
}
static void fast_release(double direction,double decel,bool opposing_plan){
    MotionConfig c=config();c.max_speed=100.;MotionAxis m;motion_init(&m,c);
    assert(motion_velocity(&m,100,direction*100.,0.,100.,decel)==0);
    double actual=0.,one=0.,two=0.;
    for(int n=0;n<1300;n++){
        motion_step(&m,actual,.001,true);assert(!m.fault);
        actual+=two*.001;two=one;one=m.output_velocity;
    }
    if(opposing_plan){m.target_velocity=-direction*100.;m.ramp_velocity=-direction*10.;m.target_mm=actual-direction*1.9;}
    const double start=m.output_velocity;
    assert(motion_velocity(&m,100,0.,actual,100.,decel)==0);
    assert(m.target_mm==actual && m.ramp_velocity==start);
    bool stopped=false;double anchor=0.;
    for(int n=0;n<7000;n++){
        if(n%20==0){double target=m.target_mm;unsigned quiet=m.settled_samples;
            assert(motion_velocity(&m,100,0.,actual,100.,decel)==0);
            assert(m.target_mm==target && m.settled_samples==quiet);}
        const double before=m.output_velocity;motion_step(&m,actual,.001,true);
        assert(!m.fault && m.output_velocity*direction>=-1e-12);
        assert(fabs(m.output_velocity)<=fabs(before)+1e-12 && fabs(m.output_velocity-before)<=decel*.001+1e-9);
        actual+=two*.001;two=one;one=m.output_velocity;
        if(m.finished){assert(m.output_velocity==0. && one==0. && two==0.);anchor=actual;stopped=true;break;}
    }
    assert(stopped && fabs(m.target_mm-anchor)<1e-12);
    for(int n=0;n<20;n++){motion_step(&m,actual,.001,true);assert(m.finished && !m.output_velocity && m.target_mm==anchor);}
}

static void readiness_stop_and_faults(void) {
    MotionAxis m;motion_init(&m,config());
    assert(motion_velocity(&m,1,5.,3.,100.,100.)==0);
    for(int i=0;i<50;i++)motion_step(&m,3.,.001,false);
    assert(m.enabled && !m.finished && !m.fault && m.output_velocity==0.);
    close_to(m.target_mm,3.,1e-12);
    motion_step(&m,3.,.001,true);
    assert(m.output_velocity>0.);
    motion_stop(&m,3.);
    assert(!m.enabled && !m.fault && m.output_velocity==0. && m.ramp_velocity==0.);
    motion_step(&m,3.,.001,true);assert(m.output_velocity==0.);
    assert(motion_velocity(&m,2,50.,3.,100.,100.)==0);
    for(int i=0;i<1000 && !m.fault;i++)motion_step(&m,3.,.001,true);
    assert(m.fault && !m.enabled && m.output_velocity==0. && m.error_mm>2.);
    assert(motion_velocity(&m,3,1.,3.,100.,100.)==-1);
    motion_stop(&m,3.);
    assert(motion_velocity(&m,3,1.,3.,100.,100.)==0);
    motion_step(&m,3.,.011,true);assert(m.fault && m.output_velocity==0.);
    motion_stop(&m,3.);
    assert(motion_velocity(&m,4,NAN,3.,100.,100.)==-1);
    assert(m.fault && !m.enabled && isfinite(m.target_mm));
    motion_stop(&m,3.);
    assert(motion_relative(&m,4,INFINITY,1.,3.,100.,100.)==-1);
    motion_stop(&m,3.);
    assert(motion_velocity(&m,4,1.,3.,100.,100.)==0);
    motion_step(&m,NAN,.001,true);assert(m.fault && m.output_velocity==0.);
    MotionConfig bad=config();bad.kv=NAN;motion_init(&m,bad);assert(m.fault);
}

static void invalid_renewal_and_zero_distance(void) {
    MotionAxis m;motion_init(&m,config());
    assert(motion_relative(&m,1,2.,5.,0.,100.,100.)==0);
    assert(motion_relative(&m,1,3.,5.,0.,100.,100.)==-1);
    assert(m.fault && !m.enabled && m.output_velocity==0.);
    motion_stop(&m,0.);
    assert(motion_relative(&m,2,0.,5.,0.,100.,100.)==0);
    for(int i=0;i<5;i++)motion_step(&m,0.,.001,true);
    assert(m.finished && m.output_velocity==0.);
}

int main(void) {
    velocity_and_reversal();
    feedback_correction_obeys_physical_ramps();
    relative_delayed_plant(20.);relative_delayed_plant(-20.);
    relative_delayed_plant(.002);relative_delayed_plant(-.002);
    normal_release_delayed_plant(1.);normal_release_delayed_plant(-1.);
    const double brakes[]={20.,100.,250.};
    for(int sign=-1;sign<=1;sign+=2)for(unsigned rate=0;rate<3;rate++){fast_release(sign,brakes[rate],false);fast_release(sign,brakes[rate],true);}
    zero_velocity_completion_needs_feedback_settling();
    readiness_stop_and_faults();invalid_renewal_and_zero_distance();
    puts("Native motion ramps, signed release/relative settling, idempotent goals, immediate stop and fault guards passed.");
    return 0;
}
