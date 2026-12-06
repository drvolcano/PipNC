/* Offline actual controller and unchanged native kernels, never SDK/hardware.
 * cc -std=c11 -O2 -Wall -Wextra -Werror tests/esp32-p4/test_control.c \
 *   src/firmware/main/p4_control.c src/firmware/main/p4_stream.c -lm -o /tmp/p4-control && /tmp/p4-control
 * clang -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
 *   -fno-sanitize-recover=all -fno-omit-frame-pointer \
 *   tests/esp32-p4/test_control.c src/firmware/main/p4_control.c \
 *   -lm -o /tmp/p4-control-asan && /tmp/p4-control-asan
 */
#include "../../src/firmware/main/p4_control.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;static bool cpu1;
#define CHECK(v) do{checks++;if(!(v)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#v);abort();}}while(0)
typedef struct {
    P4Control c;P4ControlInput in;P4ControlOutput out;P4ControlRequest r;
    double physical[3],delay[4][3];unsigned cycle;bool use_switches,ready;
    P4Stream *producer;
} Fixture;
static P4ControlConfig config(void){
    P4ControlConfig c={0};
    for(unsigned a=0;a<3;a++){
        const double max=a==0?40.:a==1?65.:12.5;
        c.counts_per_mm[a]=1280;c.min_count[a]=0;c.max_count[a]=(int64_t)llround(max*1280.);c.home_count[a]=a==1?0:c.max_count[a];
        c.velocity_full_scale_mm_s[a]=100.;c.acceleration_cap[a]=c.deceleration_cap[a]=a==2?125.:250.;
        c.motion[a]=(MotionConfig){.max_speed=a==2?30.:100.,.acceleration=20.,.deceleration=20.,.kv=5.,.max_error=2.,.tolerance=.01,.limit_epsilon=2./1280.};
        c.home[a]=(HomingConfig){.di_bit=a,.debounce_cycles=5,.seek_sign=a==1?-1:1,.seek_speed=5.,.release_speed=2.,.acceleration=a==2?125.:250.,.search_mm=max+10.,.release_mm=3.,.home_mm=a==1?0:max,.min_mm=0.,.max_mm=max};
        c.trajectory.min[a]=0.;c.trajectory.max[a]=max;c.trajectory.max_speed[a]=c.motion[a].max_speed;c.trajectory.kv[a]=a==2?5.:10.;
        c.trajectory.max_error[a]=2.;c.trajectory.tracking_tolerance[a]=a==2?.01:.001;c.trajectory.tolerance[a]=a==2?.01:.002;
        c.trajectory.acceleration[a]=c.acceleration_cap[a];c.trajectory.deceleration[a]=c.deceleration_cap[a];c.trajectory.position_epsilon[a]=2./1280.;
    }
    return c;
}
static void initialize(Fixture *f){
    memset(f,0,sizeof(*f));P4ControlConfig cfg=config();CHECK(p4_control_config_valid(&cfg));CHECK(p4_control_init(&f->c,42,&cfg));
    f->in.fresh=f->in.operational=true;f->ready=true;f->use_switches=true;
    f->physical[0]=39.8;f->physical[1]=.2;f->physical[2]=12.3;
}
static int tick(Fixture *f){
    f->in.sample_us+=1000;
    for(unsigned a=0;a<3;a++){
        f->in.counter[a]=(uint16_t)(int64_t)llround(f->physical[a]*1280.);
        f->in.actual_control[a]=f->out.control[a];f->in.actual_velocity[a]=f->out.velocity[a];
        f->in.status[a]=1U|((f->out.control[a]&1U)&&f->ready?2U:0U);
        if(f->use_switches&&((a==1&&f->physical[a]<=.05)||(a!=1&&f->physical[a]>=f->c.config.home[a].max_mm-.05)))f->in.status[a]|=1U<<11;
    }
    f->in.actual_aux_mask=f->out.aux_mask;
    if(f->producer)CHECK(p4_stream_prepare_step(f->producer,32)>=0);
    cpu1=true;int result=p4_control_step(&f->c,&f->in,&f->out);cpu1=false;
    for(unsigned a=0;a<3;a++){
        CHECK(f->out.control[a]==0||f->out.control[a]==1||f->out.control[a]==2||f->out.control[a]==5);
        CHECK((f->out.control[a]&1U)||!f->out.velocity[a]);
        unsigned slot=f->cycle&3U;
        if(f->out.control[a]&1U){f->physical[a]+=f->delay[slot][a]*.001;f->delay[slot][a]=(double)f->out.velocity[a]/32767.*100.;}
        else{for(unsigned q=0;q<4;q++)f->delay[q][a]=0.;}
    }
    f->cycle++;return result;
}
static int request(Fixture *f,int mode,uint64_t id,int axis,double v){
    f->r=(P4ControlRequest){.epoch=42,.sequence=f->c.sequence+1,.id=id,.deadline_us=f->c.sample_us+200000,.mode=mode,.axis=axis,.velocity_mm_s=v,.speed_mm_s=fabs(v),.acceleration=20.,.deceleration=20.};
    return p4_control_request(&f->c,&f->r);
}
static void renew(Fixture *f){f->r.sequence=f->c.sequence+1;f->r.deadline_us=f->c.sample_us+200000;CHECK(p4_control_request(&f->c,&f->r)==0);}
static void home(Fixture *f){
    CHECK(tick(f)==0);CHECK(request(f,P4_CONTROL_HOME,1,-1,0.)==0);
    unsigned n=0;for(;n<20000&&f->c.home.reference_mask!=7;n++){
        if(n%20==0)renew(f);
        int r=tick(f);if(r){fprintf(stderr,"HOME fault %u axis%d phase%s\n",f->c.error.id,f->c.fault_axis,homing_phase_name(f->c.home.phase));}CHECK(r==0);
    }
    CHECK(n<20000&&f->c.home.reference_mask==7&&f->c.mode==P4_CONTROL_HOLD);
    CHECK(request(f,P4_CONTROL_HOLD,0,-1,0.)==0);for(unsigned a=0;a<3;a++)CHECK(f->c.raw_count[a]-f->c.origin_count[a]==f->c.config.home_count[a]);
    for(unsigned i=0;i<10;i++)CHECK(tick(f)==0);
    for(unsigned a=0;a<3;a++)CHECK(f->out.control[a]==5&&!f->out.velocity[a]);
}
static void absolute_start(Fixture *f,uint64_t id,unsigned axis,int64_t target,double speed){
    f->r=(P4ControlRequest){.epoch=42,.sequence=f->c.sequence+1,.id=id,.deadline_us=f->c.sample_us+200000,.mode=P4_CONTROL_ABSOLUTE,.axis=(int)axis,.target_count=target,.speed_mm_s=speed,.acceleration=20.,.deceleration=20.};
    CHECK(p4_control_request(&f->c,&f->r)==0);
}
static void finish(Fixture *f){
    unsigned n=0;for(;n<50000&&!f->c.finished;n++){if(n%20==0)renew(f);int r=tick(f);if(r)fprintf(stderr,"finish fault %u\n",f->c.error.id);CHECK(r==0);}
    CHECK(n<50000&&f->c.finished&&f->c.mode==P4_CONTROL_HOLD);
    for(unsigned i=0;i<10;i++)CHECK(tick(f)==0);
}
static void wheel_update(Fixture *f,unsigned action,unsigned grip,double displacement,double v){
    f->r.wheel_action=action;f->r.wheel_grip=grip;f->r.wheel_update=f->c.sequence+1;
    f->r.wheel_input_until_us=f->c.sample_us+100000;
    f->r.wheel_displacement_mm=displacement;f->r.velocity_mm_s=v;
    renew(f);
}
static void wheel_ticks(Fixture *f,unsigned cycles){
    for(unsigned i=0;i<cycles;i++){
        if(i%50==0)renew(f);
        CHECK(tick(f)==0);
    }
}
static void wheel_setup(Fixture *f,double p,double v){
    initialize(f);home(f);f->use_switches=false;
    absolute_start(f,2,0,20*1280,10.);finish(f);
    f->r=(P4ControlRequest){.epoch=42,.id=3,.mode=P4_CONTROL_VELOCITY,.axis=0,
        .acceleration=20.,.deceleration=20.,.wheel_p=p,.wheel_v=v};
}
static void handwheel(void){
    Fixture f;
    const double velocities[]={1.,.5,1.5};
    for(unsigned i=0;i<3;i++){
        const double v=velocities[i];
        wheel_setup(&f,0.,v);
        wheel_update(&f,P4_WHEEL_TRACK,1,1.,4.);
        CHECK(tick(&f)==0&&f.c.motion[0].target_velocity==4.*v);
        wheel_ticks(&f,350);
        CHECK(f.c.mode==P4_CONTROL_VELOCITY&&f.c.motion[0].output_velocity==0.);
        CHECK((double)(f.c.raw_count[0]-f.c.origin_count[0])/1280.<20.4); /* P=0 never corrects the requested mm. */
        wheel_update(&f,P4_WHEEL_BRAKE,1,0.,0.);finish(&f);
    }
    wheel_setup(&f,5.,0.);
    wheel_update(&f,P4_WHEEL_TRACK,1,1.,4.);wheel_ticks(&f,1800);
    P4ControlSnapshot s;p4_control_snapshot(&f.c,&s);
    CHECK(s.mode==P4_CONTROL_VELOCITY&&s.wheel_feedforward_mm_s==0.&&fabs(s.wheel_target_mm-21.)<.01);
    CHECK(llabs(s.position_count[0]-21*1280)<16);
    wheel_update(&f,P4_WHEEL_TRACK,1,0.,-4.);wheel_ticks(&f,1800);
    p4_control_snapshot(&f.c,&s);CHECK(llabs(s.position_count[0]-20*1280)<16);
    wheel_update(&f,P4_WHEEL_COAST,1,0.,0.);finish(&f);
    CHECK(f.c.mode==P4_CONTROL_HOLD&&f.c.home.reference_mask==7);

    wheel_setup(&f,0.,0.);f.r.wheel_d=1.;
    wheel_update(&f,P4_WHEEL_TRACK,1,.4,4.);wheel_ticks(&f,75);
    CHECK(f.c.motion[0].wheel_reference_velocity==4.&&f.c.motion[0].ramp_velocity>1.);
    wheel_ticks(&f,350);
    CHECK(f.c.motion[0].wheel_reference_velocity==0.&&f.c.motion[0].output_velocity==0.);
    wheel_update(&f,P4_WHEEL_BRAKE,1,0.,0.);finish(&f);

    wheel_setup(&f,3.,1.5);f.r.wheel_d=1.;f.r.wheel_filter_ms=25.;
    wheel_update(&f,P4_WHEEL_TRACK,1,.4,4.);CHECK(tick(&f)==0);
    MotionAxis *axis=&f.c.motion[0];
    CHECK(fabs(axis->wheel_reference_velocity-4./26.)<1e-10);
    CHECK(fabs(axis->target_velocity-6./26.)<1e-10);
    CHECK(fabs(f.c.wheel.target_mm-(axis->final_mm))<1e-10);
    CHECK(fabs(f.c.wheel.target_mm-(double)f.c.raw_count[0]/1280.-.4)<1e-10);
    wheel_ticks(&f,25);
    CHECK(axis->wheel_reference_velocity>2.&&axis->wheel_reference_velocity<4.);
    wheel_update(&f,P4_WHEEL_TRACK,1,.3,-4.);CHECK(tick(&f)==0);
    CHECK(fabs(axis->wheel_reference_velocity+4./26.)<1e-10);
    wheel_ticks(&f,100);
    CHECK(axis->wheel_reference_velocity==0.&&axis->target_velocity==0.);
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);
    CHECK(!f.c.wheel.action);

    wheel_setup(&f,3.,1.);
    for(unsigned i=1;i<=8;i++){wheel_update(&f,P4_WHEEL_TRACK,1,.15*i,3.);wheel_ticks(&f,50);}
    wheel_update(&f,P4_WHEEL_COAST,1,1.2,3.);
    const double seed=f.c.wheel.coast_initial_mm_s,origin=f.c.wheel.target_mm;
    const uint64_t started=f.c.wheel.coast_started_us;
    CHECK(seed>0.);
    wheel_ticks(&f,250);
    p4_control_snapshot(&f.c,&s);
    CHECK(s.wheel_coasting&&s.wheel_coast_remaining_s<1.5&&f.c.wheel.coast_started_us==started);
    CHECK(f.c.wheel.target_mm>origin);
    const double grab=f.c.wheel.target_mm;
    wheel_update(&f,P4_WHEEL_TRACK,2,0.,0.);wheel_ticks(&f,300);
    CHECK(f.c.wheel.target_mm==grab&&f.c.wheel.coast_initial_mm_s==0.);
    wheel_update(&f,P4_WHEEL_TRACK,2,.5,2.);wheel_ticks(&f,70);
    const double released=f.c.wheel.target_mm;
    wheel_update(&f,P4_WHEEL_COAST,2,.5,2.);
    const double release_speed=f.c.wheel.coast_initial_mm_s;
    CHECK(release_speed>0.);
    wheel_ticks(&f,1499);
    CHECK(f.c.wheel.target_mm>released&&f.c.wheel.target_mm<=released+.75*release_speed+1e-9);
    finish(&f);
    CHECK(!f.c.wheel.action&&f.c.mode==P4_CONTROL_HOLD);

    wheel_setup(&f,5.,0.);
    wheel_update(&f,P4_WHEEL_TRACK,1,50.,20.);
    const double edge=f.c.motion[0].config.max_mm;
    CHECK(f.c.wheel.target_mm==edge);
    wheel_update(&f,P4_WHEEL_TRACK,1,49.75,-10.);
    CHECK(f.c.wheel.target_mm==edge-.25);
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);
    CHECK(tick(&f)==0&&!f.c.wheel.action&&!f.c.enable_mask&&!f.out.velocity[0]);

    wheel_setup(&f,P4_WHEEL_P_MAX,1.5);f.r.wheel_d=P4_WHEEL_D_MAX;
    P4ControlLimits box={.revision=1,.min_count={0,0,0},
        .max_count={20*1280+640,65*1280,16000},.z_guard=true};
    CHECK(p4_control_set_limits(&f.c,42,&box)==0);
    wheel_update(&f,P4_WHEEL_TRACK,1,5.,12.);wheel_ticks(&f,2500);
    p4_control_snapshot(&f.c,&s);
    CHECK(s.wheel_target_mm==20.5&&llabs(s.position_count[0]-box.max_count[0])<16);
    wheel_update(&f,P4_WHEEL_TRACK,1,4.8,-2.);wheel_ticks(&f,1500);
    p4_control_snapshot(&f.c,&s);CHECK(fabs(s.wheel_target_mm-20.3)<1e-9);
    CHECK(llabs(s.position_count[0]-20*1280-384)<16);

    wheel_setup(&f,5.,1.);
    box.max_count[0]=19*1280;CHECK(p4_control_set_limits(&f.c,42,&box)==0);
    f.r.axis=2;
    wheel_update(&f,P4_WHEEL_TRACK,1,-1.,-5.);wheel_ticks(&f,300);
    p4_control_snapshot(&f.c,&s);
    CHECK(s.wheel_target_mm==12.5&&s.position_count[2]==16000&&s.output_velocity[2]==0.);
}
static void basic_and_homing(void){
    Fixture f;initialize(&f);CHECK(tick(&f)==0);CHECK(request(&f,P4_CONTROL_VELOCITY,1,0,1.)<0);CHECK(f.c.fault&&!f.c.home.reference_mask);for(unsigned a=0;a<3;a++)CHECK(!f.out.velocity[a]);
    initialize(&f);home(&f);P4ControlSnapshot s;p4_control_snapshot(&f.c,&s);CHECK(s.reference_mask==7&&s.position_count[0]==51200&&s.position_count[2]==16000);
    absolute_start(&f,2,0,20*1280,10.);finish(&f);CHECK(llabs(f.c.raw_count[0]-f.c.origin_count[0]-20*1280)<13);
    CHECK(request(&f,P4_CONTROL_HOLD,0,-1,0.)==0);CHECK(tick(&f)==0);
    CHECK(request(&f,P4_CONTROL_VELOCITY,3,1,10.)==0);
    for(unsigned i=0;i<400;i++){if(i%20==0)renew(&f);CHECK(tick(&f)==0);}
    p4_control_snapshot(&f.c,&s);CHECK(s.axis==1&&s.status_step==P4_PHASE_MANUAL_DRIVING);
    f.r.velocity_mm_s=0.;renew(&f);double previous=f.c.motion[1].output_velocity;
    p4_control_snapshot(&f.c,&s);CHECK(s.axis==1&&s.status_step==P4_PHASE_MANUAL_BRAKING);
    for(unsigned i=0;i<2000&&!f.c.finished;i++){
        if(i%20==0)renew(&f);CHECK(tick(&f)==0);
        CHECK(f.c.motion[1].output_velocity>=0.&&f.c.motion[1].output_velocity<=previous+1e-9);previous=f.c.motion[1].output_velocity;
    }
    CHECK(f.c.finished&&f.c.home.reference_mask==7);
    renew(&f);CHECK(tick(&f)==0&&f.c.mode==P4_CONTROL_HOLD&&f.c.home.reference_mask==7); /* The20ms publisher can renew once after native completion. */
    uint64_t seq=f.out.sequence;CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);CHECK(tick(&f)==0);CHECK(!f.c.stop_confirmed);CHECK(tick(&f)==0);CHECK(!f.c.home.reference_mask&&!f.c.enable_mask&&f.c.stop_confirmed);
    CHECK(f.out.sequence>seq);P4ControlRequest old=f.r;old.mode=P4_CONTROL_VELOCITY;old.id=3;old.axis=1;old.velocity_mm_s=1.;old.sequence=f.c.sequence+1;
    CHECK(p4_control_request(&f.c,&old)<0);CHECK(!f.c.home.reference_mask);
}
static void repeat_home_and_manual_limit(void){
    Fixture f;initialize(&f);home(&f);
    CHECK(request(&f,P4_CONTROL_HOME,2,-1,0.)==0);
    P4ControlSnapshot s;p4_control_snapshot(&f.c,&s);
    CHECK(!s.finished&&s.mode==P4_CONTROL_HOME&&s.axis==2&&s.status_step==P4_PHASE_PREPARE);
    unsigned visited=0;
    for(unsigned i=0;i<20000&&f.c.home.active;i++){
        p4_control_snapshot(&f.c,&s);
        CHECK(!s.finished&&s.axis>=0&&s.axis<3&&s.homing_phase==s.status_step);
        visited|=1U<<s.axis;
        if(i%20==0)renew(&f);
        CHECK(tick(&f)==0);
    }
    CHECK(visited==7&&f.c.finished&&f.c.mode==P4_CONTROL_HOLD);
    renew(&f);p4_control_snapshot(&f.c,&s);CHECK(s.mode==P4_CONTROL_HOLD&&s.status_step==P4_PHASE_UNKNOWN);
    CHECK(request(&f,P4_CONTROL_VELOCITY,3,0,2.)==0);
    for(unsigned i=0;i<5;i++)CHECK(tick(&f)==0);
    p4_control_snapshot(&f.c,&s);
    CHECK(s.axis==0&&s.status_step==P4_PHASE_MANUAL_LIMIT&&!s.fault&&!s.output.velocity[0]);
}
static int jog_vector(Fixture *f,uint64_t id,double x,double y,double z,bool touch){
    f->r=(P4ControlRequest){.epoch=42,.sequence=f->c.sequence+1,.id=id,
        .deadline_us=f->c.sample_us+200000,.mode=P4_CONTROL_JOG,.axis=-1,
        .jog_velocity_mm_s={x,y,z},.jog_touch=touch};
    return p4_control_request(&f->c,&f->r);
}
static int jog(Fixture *f,uint64_t id,double x,double y,double z){return jog_vector(f,id,x,y,z,false);}
static void jog_ticks(Fixture *f,unsigned cycles){
    for(unsigned n=0;n<cycles;n++){
        if(n%20==0)renew(f);
        CHECK(tick(f)==0);
    }
}
static void parallel_jog(void){
    Fixture f;initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog(&f,2,-4.,0.,0.)==0);jog_ticks(&f,100);
    CHECK(f.c.jog_mask==1&&f.out.velocity[0]<0&&f.out.control[1]==5&&f.out.control[2]==5);
    const uint64_t x_id=f.c.motion[0].command_id;
    const double x_target=f.c.motion[0].target_mm,x_velocity=f.c.motion[0].output_velocity;
    CHECK(jog(&f,3,-4.,5.,0.)==0);
    CHECK(f.c.jog_mask==3&&f.c.motion[0].command_id==x_id&&f.c.motion[0].target_mm==x_target&&f.c.motion[0].output_velocity==x_velocity);
    jog_ticks(&f,100);
    CHECK(f.out.velocity[0]<0&&f.out.velocity[1]>0&&f.out.control[2]==5);
    CHECK(jog(&f,4,-4.,5.,-3.)==0);jog_ticks(&f,100);
    P4ControlSnapshot s;p4_control_snapshot(&f.c,&s);
    CHECK(s.mode==P4_CONTROL_JOG&&s.axis==-1&&s.jog_mask==7&&s.status_step==P4_PHASE_MANUAL_DRIVING);
    CHECK(s.output.velocity[0]<0&&s.output.velocity[1]>0&&s.output.velocity[2]<0);
    const uint64_t y_id=f.c.motion[1].command_id;
    CHECK(jog(&f,5,0.,5.,-3.)==0);
    double previous_x=f.c.motion[0].output_velocity;
    unsigned n=0;
    for(;n<1000&&(f.c.jog_mask&1);n++){
        if(n%20==0)renew(&f);
        CHECK(tick(&f)==0);
        CHECK(f.c.motion[0].output_velocity>=previous_x-1e-12&&f.out.velocity[0]<=0);
        CHECK(f.out.velocity[1]>0&&f.out.velocity[2]<0&&f.c.motion[1].command_id==y_id);
        previous_x=f.c.motion[0].output_velocity;
    }
    CHECK(n>0&&n<1000&&f.c.jog_mask==6&&f.out.control[0]==5&&!f.out.velocity[0]);
    CHECK(tick(&f)==0&&f.c.input.actual_control[0]==5&&!f.c.input.actual_velocity[0]);
    CHECK(jog(&f,6,2.,5.,-3.)==0);jog_ticks(&f,20);
    CHECK(f.c.jog_mask==7&&f.c.motion[0].command_id>x_id&&f.out.velocity[0]>0);
    CHECK(jog(&f,7,0.,0.,0.)==0);
    for(n=0;n<1000&&f.c.mode==P4_CONTROL_JOG;n++){
        if(n%20==0)renew(&f);
        CHECK(tick(&f)==0);
    }
    CHECK(n>0&&n<1000&&f.c.mode==P4_CONTROL_HOLD&&f.c.finished&&!f.c.jog_mask);
    renew(&f);CHECK(tick(&f)==0&&f.c.home.reference_mask==7);
    for(unsigned a=0;a<3;a++)CHECK(f.out.control[a]==5&&!f.out.velocity[a]);
    CHECK(jog(&f,7,-4.,5.,0.)<0&&f.c.fault&&!f.c.jog_mask); /* No reuse of a terminal ID. */
}
static void parallel_jog_protection(void){
    Fixture f;initialize(&f);home(&f);f.use_switches=false;
    /* X is already at its positive machine face. Y still follows its own request. */
    CHECK(jog(&f,2,2.,5.,0.)==0);jog_ticks(&f,100);
    CHECK(!f.out.velocity[0]&&f.out.velocity[1]>0&&f.out.control[2]==5);
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0&&tick(&f)==0);
    CHECK(f.c.mode==P4_CONTROL_STOP&&!f.c.jog_mask&&!f.c.home.reference_mask);
    for(unsigned a=0;a<3;a++)CHECK(!f.out.control[a]&&!f.out.velocity[a]);
    initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog(&f,2,-2.,f.c.config.motion[1].max_speed+1.,0.)<0);
    CHECK(f.c.fault&&f.c.fault_axis==1&&!f.c.jog_mask&&!f.out.velocity[0]);
    initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog(&f,2,-2.,5.,0.)==0);jog_ticks(&f,100);
    CHECK(jog(&f,2,-2.,0.,0.)<0&&f.c.fault&&!f.c.jog_mask); /* A renewal cannot change the vector. */
    initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog(&f,2,-2.,0.,0.)==0);jog_ticks(&f,50);
    CHECK(jog(&f,3,0.,5.,0.)==0);jog_ticks(&f,5);
    CHECK(jog(&f,4,-2.,5.,0.)<0&&f.c.fault&&!f.c.jog_mask); /* X is still braking. */
}
static void parallel_touch_jog(void){
    Fixture f;initialize(&f);home(&f);f.use_switches=false;
    const double z_position=f.physical[2];
    CHECK(jog_vector(&f,2,-4.,5.,0.,true)==0);
    for(unsigned a=0;a<2;a++){
        CHECK(f.c.motion[a].config.acceleration==f.c.config.acceleration_cap[a]);
        CHECK(f.c.motion[a].config.deceleration==f.c.config.deceleration_cap[a]);
    }
    jog_ticks(&f,100);
    P4ControlSnapshot s;p4_control_snapshot(&f.c,&s);
    CHECK(s.mode==P4_CONTROL_JOG&&s.jog_touch&&s.jog_mask==3&&s.output.velocity[0]<0&&s.output.velocity[1]>0);
    const uint64_t x_id=f.c.motion[0].command_id,y_id=f.c.motion[1].command_id;
    CHECK(jog_vector(&f,3,0.,5.,0.,true)==0);jog_ticks(&f,3);
    CHECK(f.c.jog_mask==3&&f.c.motion[0].target_velocity==0.&&f.out.velocity[0]<0);
    const double x_target=f.c.motion[0].target_mm,x_velocity=f.c.motion[0].output_velocity;
    CHECK(jog_vector(&f,4,2.,5.,0.,true)==0);
    CHECK(f.c.motion[0].command_id==x_id&&f.c.motion[0].target_mm==x_target&&f.c.motion[0].output_velocity==x_velocity);
    for(unsigned n=0;n<40;n++){
        if(n%20==0)renew(&f);
        CHECK(tick(&f)==0);
        CHECK(f.out.velocity[1]>0&&f.c.motion[1].command_id==y_id);
        CHECK(f.out.control[2]==5&&!f.out.velocity[2]);
    }
    CHECK(f.out.velocity[0]>0&&f.physical[2]==z_position);
    CHECK(jog_vector(&f,5,0.,5.,0.,true)==0);
    for(unsigned n=0;n<100&&(f.c.jog_mask&1);n++)CHECK(tick(&f)==0);
    CHECK(f.c.jog_mask==2&&f.c.output.control[0]==5&&f.c.input.actual_control[0]==1&&!f.c.input.actual_velocity[0]);
    p4_control_snapshot(&f.c,&s);CHECK(s.jog_touch_hold_pending==1);
    CHECK(jog_vector(&f,6,-2.,5.,0.,true)==0);jog_ticks(&f,20);
    CHECK(f.c.jog_mask==3&&f.out.velocity[0]<0&&f.out.velocity[1]>0&&f.c.motion[1].command_id==y_id);
    CHECK(jog_vector(&f,7,0.,0.,0.,true)==0);finish(&f);renew(&f);
    p4_control_snapshot(&f.c,&s);
    CHECK(s.mode==P4_CONTROL_HOLD&&!s.jog_touch&&!s.jog_mask&&!s.jog_touch_hold_pending);
    CHECK(jog(&f,7,0.,0.,0.)<0&&f.c.error.id==P4_MSG_CONTROL_MOTION_ID);

    initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog_vector(&f,2,-2.,5.,0.,true)==0);jog_ticks(&f,20);
    CHECK(jog_vector(&f,3,-2.,5.,-1.,true)==0);jog_ticks(&f,20);
    CHECK(f.c.jog_mask==7&&f.out.velocity[0]<0&&f.out.velocity[1]>0&&f.out.velocity[2]<0);
    CHECK(f.c.motion[2].config.acceleration==f.c.config.acceleration_cap[2]);
    CHECK(f.c.motion[2].config.deceleration==f.c.config.deceleration_cap[2]);
    CHECK(jog_vector(&f,4,-2.,5.,0.,true)==0);jog_ticks(&f,20);
    CHECK(f.c.jog_mask==3&&f.out.velocity[0]<0&&f.out.velocity[1]>0&&f.out.control[2]==5&&!f.out.velocity[2]);
    CHECK(jog_vector(&f,5,0.,0.,-1.,true)==0);jog_ticks(&f,100);
    CHECK(f.c.jog_mask==4&&f.out.control[0]==5&&f.out.control[1]==5&&f.out.velocity[2]<0);
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);CHECK(tick(&f)==0);
    CHECK(!f.c.jog_mask&&!f.c.enable_mask&&!f.out.control[2]&&!f.out.velocity[2]);

    initialize(&f);home(&f);f.use_switches=false;
    P4ControlLimits safeguarded={.revision=1,.min_count={0,0,0},.max_count={30*1280,65*1280,16000},.z_guard=true};
    CHECK(p4_control_set_limits(&f.c,42,&safeguarded)==0);
    CHECK(jog_vector(&f,2,-2.,5.,-1.,true)==0);
    for(unsigned n=0;n<50;n++){
        if(n%20==0)renew(&f);
        CHECK(tick(&f)==0&&!f.out.velocity[2]);
    }
    CHECK(f.out.velocity[0]<0&&f.out.velocity[1]>0&&f.c.motion[2].config.block_negative);

    initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog_vector(&f,2,-2.,5.,0.,true)==0);jog_ticks(&f,20);
    CHECK(jog(&f,3,-2.,5.,0.)<0&&f.c.error.id==P4_MSG_CONTROL_MOTION_ID&&!f.c.jog_mask);
    initialize(&f);home(&f);f.use_switches=false;
    CHECK(jog_vector(&f,2,-2.,0.,0.,true)==0);jog_ticks(&f,20);
    CHECK(jog_vector(&f,3,0.,0.,0.,true)==0);
    for(unsigned n=0;n<100&&f.c.jog_mask;n++)CHECK(tick(&f)==0);
    CHECK(f.c.mode==P4_CONTROL_HOLD&&f.c.output.control[0]==5&&f.c.input.actual_control[0]==1);
    p4_control_snapshot(&f.c,&s);CHECK(s.jog_touch_hold_pending==1);
    CHECK(jog(&f,4,-2.,0.,0.)<0&&f.c.error.id==P4_MSG_CONTROL_MOTION_BUSY&&!f.c.jog_mask);
}
static void faults_and_recovery(void){
    Fixture f;initialize(&f);home(&f);
    f.in.fresh=false;CHECK(tick(&f)<0);CHECK(f.c.fault&&f.c.error.id==P4_MSG_CONTROL_BUS_LOSS);for(unsigned a=0;a<3;a++)CHECK(!f.out.control[a]&&!f.out.velocity[a]);
    f.in.fresh=true;CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);CHECK(tick(&f)<0);CHECK(f.c.stop_confirmed&&f.c.fault);
    CHECK(request(&f,P4_CONTROL_RECOVER,2,-1,0.)==0);unsigned pulse=0;
    for(unsigned i=0;i<80&&f.c.recovery_phase!=P4_RECOVERY_COMPLETE;i++){
        if(i%20==0)renew(&f);tick(&f);
        for(unsigned a=0;a<3;a++)CHECK(!f.out.velocity[a]&&!(f.out.control[a]&1U));
        if(f.out.reset_authorized){pulse++;CHECK(f.out.control[0]==2&&f.out.aux_mask==0);}
    }
    CHECK(!f.c.fault&&f.c.recovery_phase==P4_RECOVERY_COMPLETE&&pulse>=20&&!f.c.home.reference_mask);
    initialize(&f);home(&f);f.in.sample_us+=11000;CHECK(tick(&f)<0&&f.c.error.id==P4_MSG_CONTROL_CYCLE_GAP);
    initialize(&f);home(&f);f.in.counter[0]+=3;f.physical[0]+=3./1280.;CHECK(tick(&f)<0&&f.c.error.id==P4_MSG_CONTROL_HELD_COUNTER);
    initialize(&f);home(&f);f.physical[1]=0.;CHECK(tick(&f)<0); /* New unrelated switch/movement is latched. */
    initialize(&f);home(&f);for(unsigned i=0;i<250;i++)tick(&f);CHECK(f.c.fault&&f.c.error.id==P4_MSG_CONTROL_DEADLINE);
    initialize(&f);home(&f);f.ready=false;CHECK(tick(&f)<0&&f.c.error.id==P4_MSG_CONTROL_DRIVE);
    initialize(&f);home(&f);CHECK(request(&f,P4_CONTROL_VELOCITY,2,1,1.)==0);for(unsigned i=0;i<20;i++)CHECK(tick(&f)==0);
    CHECK(request(&f,P4_CONTROL_HOME,1,-1,0.)<0&&f.c.fault&&!f.c.home.reference_mask); /* Completed HOME replay never becomes HOLD over new motion. */
    initialize(&f);f.ready=false;CHECK(tick(&f)==0);CHECK(request(&f,P4_CONTROL_HOME,1,-1,0.)==0);
    for(unsigned i=0;i<520&&!f.c.fault;i++){if(i%20==0)renew(&f);tick(&f);}CHECK(f.c.fault&&!f.c.home.reference_mask);
}
static void limits_and_identity(void){
    Fixture f;initialize(&f);home(&f);P4ControlLimits l={.revision=1,.min_count={0,0,0},.max_count={30*1280,65*1280,16000},.z_guard=true};
    CHECK(p4_control_set_limits(&f.c,42,&l)==0);CHECK(f.c.home.reference_mask==7); /* Outside-set is legal. */
    CHECK(request(&f,P4_CONTROL_VELOCITY,2,2,-1.)==0);for(unsigned i=0;i<50;i++){if(i%20==0)renew(&f);CHECK(tick(&f)==0);CHECK(f.out.velocity[2]==0);}
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);tick(&f);
    uint64_t before=f.c.output_sequence;P4ControlConfig cfg=config();CHECK(p4_control_init(&f.c,43,&cfg));CHECK(f.c.output_sequence==before);
    P4ControlRequest stale={.epoch=42,.sequence=100,.id=100,.mode=P4_CONTROL_HOME,.axis=-1};CHECK(p4_control_request(&f.c,&stale)<0);CHECK(!f.c.home.active);
    CHECK(!p4_control_init(&f.c,43,&cfg));cfg.counts_per_mm[0]=0;CHECK(!p4_control_config_valid(&cfg));
}
static void counters_and_rejections(void){
    for(int sign=-1;sign<=1;sign+=2){
        P4Control c={0};P4ControlConfig cfg=config();P4ControlInput in={.fresh=true,.operational=true,.sample_us=1000,.counter={65530,0,0},.status={1,1,1}};P4ControlOutput out;
        CHECK(p4_control_init(&c,42,&cfg));CHECK(p4_control_step(&c,&in,&out)==0);
        /* A fullstep phase buffer is consumed once, not anew every cycle or
         * STOP. Persistent 129 instead of 128 counts/ms trips at cycle65. */
        for(unsigned n=1;n<=65;n++){
            if(n==33){P4ControlRequest stop={.epoch=42,.sequence=1,.axis=-1};CHECK(p4_control_request(&c,&stop)==0);}
            in.sample_us+=1000;in.counter[0]=(uint16_t)(in.counter[0]+sign*129);
            int r=p4_control_step(&c,&in,&out);CHECK(n<65?r==0:r<0);
            CHECK(!out.control[0]&&!out.velocity[0]);
            if(n<65)CHECK(c.raw_count[0]==sign*(int64_t)(n*129));
        }
        CHECK(c.error.id==P4_MSG_CONTROL_COUNTER_JUMP);
        c=(P4Control){0};CHECK(p4_control_init(&c,42,&cfg));in=(P4ControlInput){.fresh=true,.operational=true,.sample_us=1000,.status={1,1,1}};CHECK(p4_control_step(&c,&in,&out)==0);
        const int phase[]={120,136,128};
        for(unsigned n=0;n<300;n++){in.sample_us+=1000;in.counter[0]=(uint16_t)(in.counter[0]+sign*phase[n%3]);CHECK(p4_control_step(&c,&in,&out)==0);}
        CHECK(c.raw_count[0]==sign*38400&&c.phase_debt[0]<=8.);
    }
    Fixture f;initialize(&f);home(&f);P4ControlRequest bad={.epoch=42,.sequence=f.c.sequence+1,.id=2,.deadline_us=f.c.sample_us+250001,.mode=P4_CONTROL_VELOCITY,.axis=0,.velocity_mm_s=-1.,.acceleration=20.,.deceleration=20.};
    CHECK(p4_control_request(&f.c,&bad)<0&&f.c.fault&&!f.c.home.reference_mask);
    initialize(&f);home(&f);bad=(P4ControlRequest){.epoch=42,.sequence=f.c.sequence+1,.id=2,.deadline_us=f.c.sample_us+200000,.mode=P4_CONTROL_VELOCITY,.axis=0,.velocity_mm_s=NAN,.acceleration=20.,.deceleration=20.};
    CHECK(p4_control_request(&f.c,&bad)<0&&f.c.fault);
    initialize(&f);home(&f);bad.velocity_mm_s=-1.;bad.acceleration=251.;bad.sequence=f.c.sequence+1;bad.deadline_us=f.c.sample_us+200000;
    CHECK(p4_control_request(&f.c,&bad)<0&&f.c.fault);
    /* Native AUX-only swaps/renewals work with already nonzero DO; explicit
     * STOP always clears outputs without inventing an expiry fault. */
    initialize(&f);CHECK(tick(&f)==0);CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);CHECK(tick(&f)==0&&f.c.stop_confirmed);
    CHECK(request(&f,P4_CONTROL_AUX,0,-1,0.)==0);
    for(unsigned mask=0;mask<4;mask++){f.r.aux_mask=(uint8_t)mask;renew(&f);CHECK(tick(&f)==0&&f.out.aux_mask==mask);renew(&f);CHECK(tick(&f)==0&&f.out.aux_mask==mask);}
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);CHECK(tick(&f)==0&&!f.out.aux_mask&&!f.c.fault);
    /* Real HOME has already crossed signed/raw wraps; explicitly traverse
     * the 65536 boundary again with repeated exact absolute-goal renewals. */
    initialize(&f);home(&f);absolute_start(&f,2,1,60*1280,30.);finish(&f);CHECK(llabs(f.c.raw_count[1]-f.c.origin_count[1]-60*1280)<13);
    absolute_start(&f,3,1,10*1280,30.);finish(&f);CHECK(llabs(f.c.raw_count[1]-f.c.origin_count[1]-10*1280)<13);
}
static void zero_output_paths(void){
    /* Canonical integer PDO zero must leave signed native zero untouched. */
    Fixture f;initialize(&f);
    for(unsigned a=0;a<3;a++)f.c.motion[a].output_velocity=-0.;
    CHECK(tick(&f)==0);for(unsigned a=0;a<3;a++)CHECK(!f.out.control[a]&&!f.out.velocity[a]&&signbit(f.c.motion[a].output_velocity));
    initialize(&f);home(&f);
    for(unsigned a=0;a<3;a++)f.c.motion[a].output_velocity=-0.;
    CHECK(tick(&f)==0);for(unsigned a=0;a<3;a++)CHECK(f.out.control[a]==5&&!f.out.velocity[a]&&signbit(f.c.motion[a].output_velocity));
    /* These direct corruptions are outside the validated configuration API,
     * but the zero optimization must still retain the old fault behavior. */
    const double invalid[]={0.,-0.,NAN};
    for(unsigned a=0;a<3;a++)for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++){
        initialize(&f);f.c.config.velocity_full_scale_mm_s[a]=invalid[i];
        CHECK(tick(&f)<0&&f.c.fault&&f.c.error.id==P4_MSG_CONTROL_SPEED_LIMIT);
        for(unsigned k=0;k<3;k++)CHECK(!f.out.control[k]&&!f.out.velocity[k]);
    }
    initialize(&f);f.c.config.velocity_full_scale_mm_s[0]=INFINITY;CHECK(tick(&f)==0&&!f.c.fault&&!f.out.velocity[0]);
    initialize(&f);f.c.config.motion[0].max_speed=NAN;CHECK(tick(&f)==0&&!f.c.fault&&!f.out.velocity[0]);
    initialize(&f);f.c.config.motion[0].max_speed=0.;CHECK(tick(&f)==0&&!f.c.fault&&!f.out.velocity[0]);
    /* Zero-only output must not prevent late binding of a revised, exact POS
     * box or change Zguard state when XY leaves/re-enters it. */
    initialize(&f);home(&f);P4ControlLimits l={.revision=1,.min_count={0,0,0},.max_count={20*1280,65*1280,16000},.z_guard=true};
    CHECK(p4_control_set_limits(&f.c,42,&l)==0&&f.c.motion[2].config.block_negative);
    CHECK(tick(&f)==0&&f.c.motion[2].config.block_negative&&f.c.home.reference_mask==7);
    l.revision++;l.z_guard=false;CHECK(p4_control_set_limits(&f.c,42,&l)==0);CHECK(tick(&f)==0&&!f.c.motion[2].config.block_negative);
    l.revision++;l.z_guard=true;l.max_count[0]=51200;CHECK(p4_control_set_limits(&f.c,42,&l)==0);CHECK(tick(&f)==0&&!f.c.motion[2].config.block_negative);
}
typedef struct {TrajectorySegment segments[192];unsigned count;} ProgramSource;
static bool segment_at(void *context,unsigned index,TrajectorySegment *out){
    CHECK(!cpu1);ProgramSource *s=context;if(index>=s->count)return false;*out=s->segments[index];return true;
}
static P4Stream *prepare_stream(Fixture *f,ProgramSource *source,uint64_t id){
    P4ControlLimits box={.revision=1,.min_count={0,0,0},.max_count={51200,83200,16000}};
    CHECK(p4_control_set_limits(&f->c,42,&box)==0);
    void *memory=calloc(1,p4_stream_size());CHECK(memory&&((uintptr_t)memory%p4_stream_alignment())==0);
    P4StreamConfig cfg={.id=id,.epoch=42,.limits_revision=1,.motion_count=source->count,.config=f->c.config.trajectory,
        .acceleration=100.,.deceleration=100.,.override_percent=100.,.get_segment=segment_at,.source=source};
    P4Stream *p=p4_stream_init(memory,p4_stream_size(),&cfg);CHECK(p);
    unsigned n=0;int ready=0;while(!ready&&n++<100000){ready=p4_stream_prepare_step(p,32);CHECK(ready>=0);}
    CHECK(ready==1&&n<100000);f->producer=p;return p;
}
static void dispose_stream(Fixture *f){
    if(!f->producer)return;
    p4_control_abort(&f->c,p4_message(P4_MSG_CONTROL_EXTERNAL_STOP));p4_stream_cancel(f->producer);
    unsigned n=0;while(!p4_stream_producer_done(f->producer)&&n++<10000)(void)p4_stream_prepare_step(f->producer,32);
    CHECK(n<10000&&!f->c.stream);free(f->producer);f->producer=NULL;
}
static void programs(void){
    Fixture f;initialize(&f);home(&f);
    /* Event-only M0 must not manufacture a zero-distance motion. */
    ProgramEventsState *e=calloc(1,sizeof(*e));CHECK(e!=NULL);
    CHECK(program_events_begin(e,2,0,1)==0);CHECK(program_events_append(e,2,0,(ProgramEventSpec){.boundary=0,.source_line=1,.instruction_index=1,.kind=PROGRAM_EVENT_WAIT})==0);CHECK(program_events_commit(e,2)==0);
    CHECK(p4_control_attach_program(&f.c,NULL,e)==0);CHECK(request(&f,P4_CONTROL_PROGRAM,2,-1,0.)==0);
    for(unsigned i=0;i<10;i++)CHECK(tick(&f)==0);CHECK(e->waiting&&!e->finished);CHECK(!p4_control_detach_program(&f.c));
    f.r.pause=false;renew(&f);CHECK(tick(&f)==0&&e->waiting);
    P4ControlRequest ack={.epoch=42,.sequence=f.c.sequence+1,.id=2,.deadline_us=f.c.sample_us+200000,.mode=P4_CONTROL_EVENT_ACK,.axis=-1,.event_index=e->index,.event_nonce=e->wait_nonce};
    CHECK(p4_control_request(&f.c,&ack)==0);for(unsigned i=0;i<10;i++)CHECK(tick(&f)==0);CHECK(e->finished&&f.c.mode==P4_CONTROL_HOLD&&f.c.home.reference_mask==7);
    CHECK(request(&f,P4_CONTROL_STOP,0,-1,0.)==0);CHECK(tick(&f)==0);free(e);
    /* A native stream in machine coordinates, with nonzero raw HOME origin.
     * CPU0 replenishes separately; the callback asserts no CPU1 plan access. */
    initialize(&f);home(&f);ProgramSource source={.count=1};
    source.segments[0]=(TrajectorySegment){.kind=1,.plane=17,.source_line=12,.start={40.,0.,12.5},.end={20.,20.,10.},.feed=10.};
    P4Stream *p=prepare_stream(&f,&source,2);e=calloc(1,sizeof(*e));CHECK(e);
    CHECK(program_events_begin(e,2,1,0)==0&&program_events_commit(e,2)==0);CHECK(p4_control_attach_program(&f.c,p,e)==0);
    CHECK(request(&f,P4_CONTROL_PROGRAM,2,-1,0.)==0);
    for(unsigned i=0;i<600;i++){
        if(i%20==0)renew(&f);
        if(i==200){
            CHECK(p4_control_override_ready(&f.c)&&!f.c.program_pause&&!f.c.stream_state.paused);
            CHECK(p4_control_override_begin(&f.c,41,2,1,50.)<0&&p4_control_override_begin(&f.c,42,3,1,50.)<0);
            P4ControlSnapshot before,after;p4_control_snapshot(&f.c,&before);
            CHECK(p4_control_override_begin(&f.c,42,2,1,50.)==0&&f.c.stream_state.override_revision==1);
            p4_control_snapshot(&f.c,&after);
            CHECK(before.program_total_known&&isfinite(before.program_progress_fraction));
            CHECK(after.program_progress_fraction==before.program_progress_fraction&&after.program_elapsed_seconds==before.program_elapsed_seconds&&
                  after.program_total_seconds>before.program_total_seconds);
            CHECK(!f.c.program_pause&&!f.c.stream_state.paused&&!f.c.stream_state.override_preparing);
        }
        CHECK(tick(&f)==0);
    }
    CHECK(f.c.stream_state.active&&!f.c.stream_state.finished);f.r.pause=true;renew(&f);
    unsigned pause_cycles=0;while(!f.c.stream_state.paused&&pause_cycles++<5000){if(pause_cycles%20==0)renew(&f);CHECK(tick(&f)==0);}
    CHECK(pause_cycles<5000&&p4_control_override_ready(&f.c)&&f.c.home.reference_mask==7);
    double cursor=f.c.stream_state.progress;CHECK(p4_control_override_begin(&f.c,42,2,2,75.)==0);
    CHECK(!p4_control_detach_program(&f.c));
    for(unsigned i=0;i<100;i++){if(i%20==0)renew(&f);CHECK(tick(&f)==0);CHECK(f.c.stream_state.paused&&f.c.stream_state.progress==cursor);}
    P4ControlSnapshot applied;p4_control_snapshot(&f.c,&applied);CHECK(applied.override_percent==75.&&applied.override_applied_revision==2&&!applied.override_preparing);
    CHECK(source.segments[0].feed==10.);f.r.pause=false;renew(&f);unsigned n=0;
    for(;n<30000&&!e->finished;n++){if(n%20==0)renew(&f);int r=tick(&f);if(r)fprintf(stderr,"program fault %u stream%u e%s\n",f.c.error.id,f.c.stream_state.error.id,e->error);CHECK(r==0);}
    CHECK(n<30000&&f.c.stream_state.finished&&e->finished&&f.c.home.reference_mask==7);
    for(unsigned a=0;a<3;a++)CHECK(fabs((double)(f.c.raw_count[a]-f.c.origin_count[a])/1280.-source.segments[0].end[a])<=.01);
    P4ControlSnapshot s;p4_control_snapshot(&f.c,&s);CHECK(s.program_finished&&s.program_streaming&&s.program_source_line==12&&s.program_total_known&&s.program_total_seconds>0.);
    P4ControlLimits box={.revision=1,.min_count={0,0,0},.max_count={51200,83200,16000}};
    CHECK(p4_control_set_limits(&f.c,42,&box)==0&&f.c.home.reference_mask==7);
    CHECK(request(&f,P4_CONTROL_HOLD,0,-1,0.)==0);CHECK(tick(&f)==0);
    P4ControlSnapshot before_detach;p4_control_snapshot(&f.c,&before_detach);f.c.input.actual_aux_mask=1;CHECK(!p4_control_detach_program(&f.c));f.c.input.actual_aux_mask=0;
    CHECK(p4_control_detach_program(&f.c));CHECK(p4_control_detach_program(&f.c));
    P4ControlSnapshot after_detach;p4_control_snapshot(&f.c,&after_detach);
    CHECK(!after_detach.program_attached&&after_detach.reference_mask==7&&after_detach.enable_mask==7&&after_detach.command_id==before_detach.command_id&&after_detach.deadline_us==before_detach.deadline_us);
    CHECK(!memcmp(before_detach.origin_count,after_detach.origin_count,sizeof(before_detach.origin_count))&&!memcmp(&before_detach.output,&after_detach.output,sizeof(before_detach.output)));
    dispose_stream(&f);free(e);
    /* More than two rolling windows, a real M0 at global boundary80 and G4 at
     * 100. No source index reset, hidden M0 ACK or G64 through events. */
    initialize(&f);home(&f);source=(ProgramSource){.count=160};
    for(unsigned i=0;i<source.count;i++)source.segments[i]=(TrajectorySegment){.kind=1,.plane=17,.source_line=100+i,
        .start={40.,i*.1,12.5},.end={40.,(i+1)*.1,12.5},.feed=2.,.blend_tolerance_mm=.002,
        .barrier_after=i==79||i==99||i==159};
    p=prepare_stream(&f,&source,2);e=calloc(1,sizeof(*e));CHECK(e);
    CHECK(program_events_begin(e,2,160,4)==0);
    CHECK(program_events_append(e,2,0,(ProgramEventSpec){.boundary=0,.source_line=1,.instruction_index=1,.kind=PROGRAM_EVENT_AUX,.aux_mask=1})==0);
    CHECK(program_events_append(e,2,1,(ProgramEventSpec){.boundary=80,.source_line=2,.instruction_index=2,.kind=PROGRAM_EVENT_WAIT})==0);
    CHECK(program_events_append(e,2,2,(ProgramEventSpec){.boundary=100,.source_line=3,.instruction_index=3,.kind=PROGRAM_EVENT_DWELL,.seconds=.01})==0);
    CHECK(program_events_append(e,2,3,(ProgramEventSpec){.boundary=160,.source_line=4,.instruction_index=4,.kind=PROGRAM_EVENT_AUX})==0);
    CHECK(program_events_commit(e,2)==0&&p4_control_attach_program(&f.c,p,e)==0);CHECK(request(&f,P4_CONTROL_PROGRAM,2,-1,0.)==0);
    bool saw_wait=false,saw_dwell=false;unsigned previous_boundary=0;
    for(n=0;n<20000&&!e->finished;n++){
        if(n%20==0)renew(&f);int r=tick(&f);if(r)fprintf(stderr,"rolling control %u / %u\n",f.c.error.id,f.c.stream_state.error.id);CHECK(r==0);
        CHECK(f.c.stream_state.boundary>=previous_boundary);previous_boundary=f.c.stream_state.boundary;
        if(e->waiting&&!saw_wait){
            saw_wait=true;CHECK(f.c.stream_state.boundary==80&&f.out.aux_mask==1&&f.c.home.reference_mask==7);
            uint64_t nonce=e->wait_nonce;CHECK(nonce);f.r.pause=false;renew(&f);
            for(unsigned j=0;j<5;j++){CHECK(tick(&f)==0&&e->waiting&&e->wait_nonce==nonce);for(unsigned a=0;a<3;a++)CHECK(f.out.control[a]==5&&!f.out.velocity[a]);}
            CHECK(!p4_control_override_ready(&f.c));
            ack=(P4ControlRequest){.epoch=42,.sequence=f.c.sequence+1,.id=2,.deadline_us=f.c.sample_us+200000,.mode=P4_CONTROL_EVENT_ACK,.axis=-1,.event_index=e->index,.event_nonce=nonce};
            CHECK(p4_control_request(&f.c,&ack)==0);
        }
        if(e->phase==PROGRAM_EVENTS_DWELL)saw_dwell=true;
    }
    CHECK(n<20000&&saw_wait&&saw_dwell&&e->finished&&f.c.stream_state.finished&&f.c.stream_state.windows_consumed>1&&f.c.stream_state.source_index==159);
    CHECK(f.c.home.reference_mask==7&&!f.out.aux_mask);for(unsigned a=0;a<3;a++)CHECK(f.out.control[a]==5&&!f.out.velocity[a]);
    CHECK(p4_control_detach_program(&f.c));dispose_stream(&f);free(e);
    /* Bad initial position must reject BEFORE boundary0 can turn AUX on. */
    initialize(&f);home(&f);source=(ProgramSource){.count=1};source.segments[0]=(TrajectorySegment){.kind=1,.plane=17,.start={40.-3./1280.,0.,12.5},.end={38.,0.,12.5},.feed=2.};
    p=prepare_stream(&f,&source,2);e=calloc(1,sizeof(*e));CHECK(e);CHECK(program_events_begin(e,2,1,1)==0);
    CHECK(program_events_append(e,2,0,(ProgramEventSpec){.source_line=1,.instruction_index=1,.kind=PROGRAM_EVENT_AUX,.aux_mask=1})==0&&program_events_commit(e,2)==0);
    CHECK(p4_control_attach_program(&f.c,p,e)<0&&!f.out.aux_mask&&!f.c.events&&f.c.home.reference_mask==7);dispose_stream(&f);free(e);
    /* Preserve the independent start recheck AFTER boundary0 M0. Two counts
     * at admission plus another allowed two-count HOLD drift must not become
     * a four-count start allowance when the operator explicitly continues. */
    initialize(&f);home(&f);source=(ProgramSource){.count=1};source.segments[0]=(TrajectorySegment){.kind=1,.plane=17,
        .start={40.-2./1280.,0.,12.5},.end={38.,0.,12.5},.feed=2.};
    p=prepare_stream(&f,&source,2);e=calloc(1,sizeof(*e));CHECK(e);CHECK(program_events_begin(e,2,1,1)==0);
    CHECK(program_events_append(e,2,0,(ProgramEventSpec){.source_line=1,.instruction_index=1,.kind=PROGRAM_EVENT_WAIT})==0&&program_events_commit(e,2)==0);
    CHECK(p4_control_attach_program(&f.c,p,e)==0&&request(&f,P4_CONTROL_PROGRAM,2,-1,0.)==0);
    for(unsigned i=0;i<5;i++)CHECK(tick(&f)==0);CHECK(e->waiting&&!f.c.stream_state.ever_started&&f.c.home.reference_mask==7);
    f.physical[0]+=2./1280.;CHECK(tick(&f)==0&&e->waiting&&f.c.home.reference_mask==7&&!f.c.fault);
    ack=(P4ControlRequest){.epoch=42,.sequence=f.c.sequence+1,.id=2,.deadline_us=f.c.sample_us+200000,
        .mode=P4_CONTROL_EVENT_ACK,.axis=-1,.event_index=e->index,.event_nonce=e->wait_nonce};
    CHECK(p4_control_request(&f.c,&ack)==0);CHECK(tick(&f)<0&&f.c.fault&&f.c.error.id==P4_MSG_CONTROL_PROGRAM_START&&!f.c.home.reference_mask);
    for(unsigned a=0;a<3;a++)CHECK(!f.out.control[a]&&!f.out.velocity[a]);dispose_stream(&f);free(e);
    /* An asynchronous operator STOP cancels publication before the native
     * tick. It must turn everything OFF without inventing a recovery fault. */
    initialize(&f);home(&f);source=(ProgramSource){.count=1};source.segments[0]=(TrajectorySegment){.kind=1,.plane=17,.start={40.,0.,12.5},.end={30.,0.,12.5},.feed=2.};
    p=prepare_stream(&f,&source,2);e=calloc(1,sizeof(*e));CHECK(e);CHECK(program_events_begin(e,2,1,0)==0&&program_events_commit(e,2)==0);
    CHECK(p4_control_attach_program(&f.c,p,e)==0&&request(&f,P4_CONTROL_PROGRAM,2,-1,0.)==0);CHECK(tick(&f)==0);
    p4_stream_cancel(p);f.producer=NULL;CHECK(tick(&f)==0&&!f.c.fault&&!f.c.stream&&!f.c.events&&!f.c.home.reference_mask&&!f.out.aux_mask);
    for(unsigned a=0;a<3;a++)CHECK(!f.out.control[a]&&!f.out.velocity[a]);f.producer=p;dispose_stream(&f);free(e);
}

static void nc_reconfiguration(void){
    Fixture f;initialize(&f);home(&f);P4Control old=f.c;P4ControlConfig next=f.c.config;
    next.motion[0].max_speed=90.;next.trajectory.max_speed[0]=90.;
    next.motion[1].acceleration=30.;next.home[2].release_speed=1.;
    CHECK(p4_control_reconfigure(&f.c,42,42,&next,true)==0);
    CHECK(f.c.epoch==42&&f.c.home.reference_mask==7&&f.c.enable_mask==7&&f.c.mode==P4_CONTROL_HOLD);
    CHECK(f.c.sequence==old.sequence&&f.c.command_id==old.command_id&&f.c.output_sequence==old.output_sequence&&f.c.deadline_us==old.deadline_us);
    CHECK(!memcmp(f.c.raw_count,old.raw_count,sizeof(old.raw_count))&&!memcmp(f.c.origin_count,old.origin_count,sizeof(old.origin_count)));
    CHECK(!memcmp(f.c.hold_anchor,old.hold_anchor,sizeof(old.hold_anchor))&&!memcmp(f.c.previous_raw,old.previous_raw,sizeof(old.previous_raw)));
    CHECK(f.c.motion[0].config.max_speed==90.&&f.c.motion[1].config.acceleration==30.&&f.c.home.config[2].release_speed==1.);
    CHECK(!f.c.limits_revision);CHECK(tick(&f)==0);
    for(unsigned a=0;a<3;a++)CHECK(f.out.control[a]==5&&f.out.velocity[a]==0);
    /* A new frame discards REF and disables, but the raw counter phase and
     * high-water marks survive. No old request is reinterpreted in that frame. */
    next=f.c.config;next.max_count[0]+=640;next.home_count[0]+=640;
    next.home[0].max_mm+=.5;next.home[0].home_mm+=.5;next.trajectory.max[0]+=.5;
    old=f.c;CHECK(p4_control_reconfigure(&f.c,42,42,&next,true)<0&&!memcmp(&old,&f.c,sizeof(old)));
    CHECK(p4_control_reconfigure(&f.c,42,43,&next,false)==0);
    CHECK(f.c.epoch==43&&!f.c.home.reference_mask&&!f.c.enable_mask&&f.c.mode==P4_CONTROL_STOP&&!f.c.deadline_us);
    CHECK(f.c.sequence==old.sequence&&f.c.command_id==old.command_id&&f.c.output_sequence==old.output_sequence);
    CHECK(!memcmp(f.c.raw_count,old.raw_count,sizeof(old.raw_count))&&!memcmp(f.c.previous_raw,old.previous_raw,sizeof(old.previous_raw)));
    for(unsigned a=0;a<3;a++)CHECK(!f.c.output.control[a]&&!f.c.output.velocity[a]);
    P4ControlRequest stale=f.r;stale.sequence=f.c.sequence+1;old=f.c;
    CHECK(p4_control_request(&f.c,&stale)<0&&!memcmp(&old,&f.c,sizeof(old)));CHECK(tick(&f)==0);
    for(unsigned a=0;a<3;a++)CHECK(!f.out.control[a]&&!f.out.velocity[a]);
    initialize(&f);home(&f);P4Control quiet=f.c;
    for(unsigned invalid=0;invalid<13;invalid++){
        f.c=quiet;next=f.c.config;uint64_t epoch=42,new_epoch=42;bool preserve=true;
        switch(invalid){
            case 0:epoch++;break;case 1:new_epoch++;break;case 2:preserve=false;break;
            case 3:f.c.fault=true;break;case 4:f.c.home.active=true;break;
            case 5:f.c.recovery_active=true;break;case 6:f.c.output.aux_mask=1;break;
            case 7:f.c.input.actual_aux_mask=1;break;case 8:f.c.motion[0].ramp_velocity=.1;break;
            case 9:f.c.input.actual_velocity[0]=1;break;case 10:f.c.input.actual_control[0]=0;break;
            case 11:f.c.stream=(P4Stream*)(uintptr_t)1;break;case 12:next.counts_per_mm[0]=0;break;
        }
        old=f.c;CHECK(p4_control_reconfigure(&f.c,epoch,new_epoch,&next,preserve)<0&&!memcmp(&old,&f.c,sizeof(old)));
    }
    initialize(&f);next=f.c.config;next.motion[0].acceleration=25.;
    CHECK(p4_control_reconfigure(&f.c,42,42,&next,true)==0&&!f.c.home.reference_mask&&!f.c.have_sample);
    initialize(&f);home(&f);f.use_switches=false;f.in.status[0]|=1U<<11;
    f.c.input=f.in;f.c.reference_inputs=f.c.previous_references=1;
    next=f.c.config;next.max_count[0]+=640;next.home_count[0]+=640;
    next.home[0].max_mm+=.5;next.home[0].home_mm+=.5;next.trajectory.max[0]+=.5;
    CHECK(p4_control_reconfigure(&f.c,42,43,&next,false)==0&&f.c.previous_references==1);
    /* Keep the already sampled switch level: frame changes are not DI edges. */
    P4ControlInput in=f.c.input;in.sample_us+=1000;P4ControlOutput out;
    CHECK(p4_control_step(&f.c,&in,&out)==0&&!f.c.fault);
    in.sample_us+=1000;in.actual_control[0]=in.actual_control[1]=in.actual_control[2]=0;
    in.status[0]&=(uint16_t)~(1U<<11);CHECK(p4_control_step(&f.c,&in,&out)==0);
    in.sample_us+=1000;in.status[0]|=1U<<11;CHECK(p4_control_step(&f.c,&in,&out)<0&&f.c.fault&&f.c.error.id==P4_MSG_CONTROL_REFERENCE_EDGE);
}
static void numeric_home_cause(void){
    Fixture f;initialize(&f);CHECK(tick(&f)==0);CHECK(request(&f,P4_CONTROL_HOME,1,-1,0.)==0);
    f.in.sample_us+=1000;f.in.status[0]|=1U<<11;
    CHECK(p4_control_step(&f.c,&f.in,&f.out)<0);P4ControlSnapshot view;p4_control_snapshot(&f.c,&view);
    CHECK(view.error.id==P4_MSG_CONTROL_FOREIGN_REFERENCE&&view.homing_error.id==view.error.id);
    CHECK(view.error.axis==2&&(view.error.fields&P4_MSG_PARAM_AXIS));
    CHECK(!memcmp(&view.error,&view.homing_error,sizeof(view.error)));
    p4_control_abort(&f.c,p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));p4_control_snapshot(&f.c,&view);
    CHECK(view.homing_error.id==P4_MSG_CONTROL_FOREIGN_REFERENCE&&view.homing_error.axis==2);
}
int main(void){numeric_home_cause();basic_and_homing();handwheel();repeat_home_and_manual_limit();parallel_jog();parallel_jog_protection();parallel_touch_jog();faults_and_recovery();limits_and_identity();counters_and_rejections();zero_output_paths();programs();nc_reconfiguration();printf("P4 control: %u checks passed; no SDK, network or hardware\n",checks);return 0;}
