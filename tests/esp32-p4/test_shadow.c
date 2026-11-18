/* Local-only shadow test: REAL INI parser, C compiler, program preparation and
 * controller. No SDK/hardware symbols or physical output API are linked.
 * Supply normal cJSON/OpenSSL compiler/linker flags on your host:
 * cc -std=c11 -O2 -Wall -Wextra -Werror [JSON/SSL includes] \
 *   tests/esp32-p4/test_shadow.c src/firmware/main/p4_shadow.c \
 *   src/firmware/main/p4_control.c src/firmware/main/p4_program.c \
 *   src/firmware/main/p4_settings.c src/backend/programs.c [cJSON library] \
 *   -lcrypto -lm -o /tmp/p4-shadow && /tmp/p4-shadow
 * Same command with -O1 -g -fsanitize=address,undefined
 * -fno-sanitize-recover=all -fno-omit-frame-pointer verifies memory/arithmetic.
 */
#include "../../src/firmware/main/p4_shadow.h"
#include "fixture_machine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(v) do{checks++;if(!(v)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#v);abort();}}while(0)
static unsigned clock_calls,clock_length;
static int64_t clock_values[5];
static const P4Shadow *clock_shadow;
static int64_t scripted_clock(void){
    CHECK(clock_calls<clock_length);
    if(clock_shadow){
        if(clock_calls==0)CHECK(clock_shadow->last_us==0&&clock_shadow->control.sample_us==0);
        if(clock_calls==1)CHECK(clock_shadow->input.sample_us==1000&&clock_shadow->control.sample_us==0);
        if(clock_calls==2)CHECK(clock_shadow->control.sample_us==1000&&clock_shadow->status.cycles==0);
        if(clock_calls==3)CHECK(clock_shadow->status.cycles==1&&clock_shadow->control.command_id==0);
        if(clock_calls==4)CHECK(clock_shadow->control.command_id==1&&clock_shadow->control.mode==P4_CONTROL_HOME);
    }
    return clock_values[clock_calls++];
}
static int64_t tick_clock(void){return (int64_t)++clock_calls*10;}
static void clock_script(const int64_t *values,unsigned length){
    CHECK(length<=5);memcpy(clock_values,values,length*sizeof(*values));clock_length=length;clock_calls=0;p4_shadow_set_clock(scripted_clock);
}
static P4MachineSettings machine(void){
    char error[160];P4MachineSettings m;CHECK(p4_test_machine_fixture(&m,"src/firmware/Machine.example.ini",error,sizeof(error)));CHECK(m.motion_config_valid);return m;
}
static P4ControlConfig config(const P4MachineSettings *m){
    P4ControlConfig c={0};
    for(unsigned i=0;i<3;i++){
        const P4AxisSettings *a=&m->axis[i];
        c.counts_per_mm[i]=a->counts_per_mm;c.min_count[i]=a->min_count;c.max_count[i]=a->max_count;c.home_count[i]=a->home_count;
        c.velocity_full_scale_mm_s[i]=a->velocity_full_scale_mm_s;c.acceleration_cap[i]=a->acceleration_cap;c.deceleration_cap[i]=a->deceleration_cap;
        c.motion[i]=(MotionConfig){.max_speed=a->max_speed,.acceleration=a->acceleration,.deceleration=a->deceleration,.kv=a->kv,.max_error=a->max_error,.tolerance=a->tolerance,.limit_epsilon=2./a->counts_per_mm};
        c.home[i]=(HomingConfig){.di_bit=i,.debounce_cycles=a->home_debounce,.seek_sign=a->home_seek_sign,.seek_speed=a->home_seek_mm_s,.release_speed=a->home_release_mm_s,
            .acceleration=a->home_acceleration,.search_mm=a->home_search_mm,.release_mm=a->home_release_mm,.home_mm=(double)a->home_count/a->counts_per_mm,
            .min_mm=(double)a->min_count/a->counts_per_mm,.max_mm=(double)a->max_count/a->counts_per_mm};
        c.trajectory.min[i]=(double)a->min_count/a->counts_per_mm;c.trajectory.max[i]=(double)a->max_count/a->counts_per_mm;
        c.trajectory.max_speed[i]=a->max_speed;c.trajectory.kv[i]=a->path_kv;c.trajectory.max_error[i]=a->max_error;c.trajectory.tracking_tolerance[i]=a->path_deadband;
        c.trajectory.tolerance[i]=a->path_tolerance;c.trajectory.acceleration[i]=a->acceleration_cap;c.trajectory.deceleration[i]=a->deceleration_cap;c.trajectory.position_epsilon[i]=2./a->counts_per_mm;
    }
    CHECK(p4_control_config_valid(&c));return c;
}
static void full_run(unsigned lag){
    P4MachineSettings m=machine();P4ControlConfig cfg=config(&m);P4Shadow s={0};
    /* A real-workspace exclusion must not alter this private synthetic test
     * or the original caller's config/offsets. */
    cfg.work_enabled=true;
    for(unsigned a=0;a<3;a++){cfg.work.min[a]=cfg.home[a].min_mm;cfg.work.max[a]=cfg.home[a].max_mm;cfg.work.epsilon[a]=2./cfg.counts_per_mm[a];}
    P4ControlConfig original=cfg;P4MachineSettings saved=m;
    clock_calls=0;p4_shadow_set_clock(lag==4?tick_clock:NULL);
    bool prepared=p4_shadow_prepare(&s,&cfg,&m);if(!prepared)fprintf(stderr,"shadow prepare: %u\n",(unsigned)s.status.error.id);CHECK(prepared);CHECK(s.program.motion_count==244&&s.program.event_count>=2&&s.program.ready);
    CHECK(!memcmp(&original,&cfg,sizeof(cfg))&&!memcmp(&saved,&m,sizeof(m)));CHECK(!s.config.work_enabled);
    CHECK(!p4_shadow_begin(&s,0,lag));CHECK(!p4_shadow_begin(&s,1000,0));CHECK(p4_shadow_begin(&s,1000,lag));CHECK(!p4_shadow_begin(&s,1000,lag));
    for(uint64_t now=1000;s.status.active&&now<=30001000;now+=1000){
        (void)p4_shadow_produce_step(&s,32);
        bool ok=p4_shadow_step(&s,now);if(!ok){TrajectorySegment first;if(p4_program_segment(&s.program,0,&first))for(unsigned a=0;a<3;a++)fprintf(stderr,"shadow start axis%u actual%.9f expected%.9f limits%llu\n",a,(double)(s.control.raw_count[a]-s.control.origin_count[a])/s.config.counts_per_mm[a],first.start[a],(unsigned long long)s.control.limits_revision);}if(!ok)fprintf(stderr,"shadow lag%u cycle%u phase%u: %u\n",lag,s.status.cycles,(unsigned)s.status.phase_name,(unsigned)s.status.error.id);CHECK(ok);
        for(unsigned a=0;a<3;a++)CHECK(s.output.control[a]==0||s.output.control[a]==1||s.output.control[a]==5);
        CHECK(!s.output.aux_mask&&!s.output.reset_authorized);
        p4_shadow_record_timing(&s,12+(s.status.cycles%5));
    }
    P4ShadowSnapshot snapshot;p4_shadow_snapshot(&s,&snapshot);
    CHECK(snapshot.passed&&!snapshot.active&&!snapshot.failed&&snapshot.reference_mask==7&&snapshot.cycles<30000&&snapshot.cycles>5000);
    CHECK(snapshot.planes_seen==7&&snapshot.event_acks==1&&snapshot.window_handoffs>=2&&snapshot.max_step_us==16);
    for(unsigned i=0;i<4;i++)CHECK(snapshot.phase_last_us[i]==(lag==4?10U:0U)&&snapshot.phase_max_us[i]==(lag==4?10U:0U));
    CHECK(clock_calls==(lag==4?snapshot.cycles*5U:0U));
    CHECK((snapshot.modes_seen&(1U<<P4_CONTROL_HOME))&&(snapshot.modes_seen&(1U<<P4_CONTROL_PROGRAM))&&(snapshot.modes_seen&(1U<<P4_CONTROL_ABSOLUTE)));
    for(unsigned a=0;a<3;a++)CHECK(snapshot.control[a]==5&&!snapshot.velocity[a]);
    CHECK(snapshot.max_following_mm<.25);CHECK(!p4_shadow_step(&s,50000000));
    CHECK(s.program.handed_off);p4_shadow_dispose(&s);CHECK(!s.program.stream&&!s.program.events&&!s.status.prepared);p4_shadow_set_clock(NULL);
}
static void phase_timing(void){
    P4MachineSettings m=machine();P4ControlConfig cfg=config(&m);P4Shadow s={0};P4ShadowSnapshot snap;
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,4));
    const int64_t first[]={100,111,133,166,210};clock_script(first,5);
    clock_shadow=&s;CHECK(p4_shadow_step(&s,1000)&&clock_calls==5);clock_shadow=NULL;p4_shadow_snapshot(&s,&snap);
    for(unsigned i=0;i<4;i++)CHECK(snap.phase_last_us[i]==11U*(i+1)&&snap.phase_max_us[i]==11U*(i+1));
    CHECK(s.control.mode==P4_CONTROL_HOME&&s.status.cycles==1); /* HOME admission was inside phase3. */
    const int64_t next[]={500,505,530,540,590};const uint32_t last[]={5,25,10,50},peak[]={11,25,33,50};clock_script(next,5);
    CHECK(p4_shadow_step(&s,2000)&&clock_calls==5);p4_shadow_snapshot(&s,&snap);
    for(unsigned i=0;i<4;i++)CHECK(snap.phase_last_us[i]==last[i]&&snap.phase_max_us[i]==peak[i]);
    /* A failed control stage keeps its own elapsed value; later, unexecuted
     * phases stay zero and their earlier maxima remain available. */
    s.physical_count[0]+=1000.;const int64_t failed[]={1000,1012,1035};clock_script(failed,3);
    CHECK(!p4_shadow_step(&s,3000)&&clock_calls==3);p4_shadow_snapshot(&s,&snap);
    CHECK(snap.failed&&snap.error.id==P4_MSG_CONTROL_COUNTER_JUMP&&snap.phase_last_us[0]==12&&snap.phase_last_us[1]==23);
    CHECK(!snap.phase_last_us[2]&&!snap.phase_last_us[3]&&snap.phase_max_us[0]==12&&snap.phase_max_us[1]==25&&snap.phase_max_us[2]==33&&snap.phase_max_us[3]==50);
    P4ShadowSnapshot preserved=snap;p4_shadow_abort(&s,p4_message(P4_MSG_RUNTIME_PUBLICATION_EXCEEDED_1MS));p4_shadow_snapshot(&s,&snap);
    CHECK(!memcmp(snap.phase_last_us,preserved.phase_last_us,sizeof(snap.phase_last_us))&&!memcmp(snap.phase_max_us,preserved.phase_max_us,sizeof(snap.phase_max_us)));
    CHECK(!p4_shadow_step(&s,4000)&&clock_calls==3);p4_shadow_dispose(&s);
    /* Admission failure must finish phase3, too; time-gap rejection before
     * a phase begins must not erase the last useful timings. */
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,1));s.control.home.id=1;
    clock_script(first,5);CHECK(!p4_shadow_step(&s,1000)&&clock_calls==5);p4_shadow_snapshot(&s,&snap);
    CHECK(snap.failed&&snap.phase_last_us[3]==44&&snap.phase_max_us[3]==44);p4_shadow_dispose(&s);
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,1));clock_script(first,5);CHECK(p4_shadow_step(&s,1000));
    p4_shadow_snapshot(&s,&preserved);CHECK(!p4_shadow_step(&s,12000)&&clock_calls==5);p4_shadow_snapshot(&s,&snap);
    CHECK(!memcmp(snap.phase_last_us,preserved.phase_last_us,sizeof(snap.phase_last_us)));p4_shadow_dispose(&s);
    /* Diagnostic clocks cannot overflow or alter the synthetic control time. */
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,1));
    const int64_t edge[]={-1,0,INT64_MAX,INT64_MAX-1,INT64_MAX};clock_script(edge,5);CHECK(p4_shadow_step(&s,1000));p4_shadow_snapshot(&s,&snap);
    CHECK(snap.phase_last_us[0]==0&&snap.phase_last_us[1]==UINT32_MAX&&snap.phase_last_us[2]==0&&snap.phase_last_us[3]==1);
    CHECK(s.control.sample_us==1000&&s.control.mode==P4_CONTROL_HOME);p4_shadow_abort(&s,p4_message(P4_MSG_SHADOW_ABORTED));p4_shadow_dispose(&s);p4_shadow_set_clock(NULL);
}
static void failures(void){
    P4MachineSettings m=machine();P4ControlConfig cfg=config(&m);P4Shadow s={0};P4ShadowSnapshot snap;
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,4));CHECK(p4_shadow_step(&s,1000));
    CHECK(!p4_shadow_step(&s,12000));p4_shadow_snapshot(&s,&snap);CHECK(snap.failed&&!snap.passed&&snap.error.id==P4_MSG_SHADOW_TIME_GAP);p4_shadow_dispose(&s);
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,1));CHECK(!p4_shadow_step(&s,30001000));CHECK(s.status.error.id==P4_MSG_SHADOW_THIRTY_SECOND_LIMIT);p4_shadow_dispose(&s);
    CHECK(p4_shadow_prepare(&s,&cfg,&m));CHECK(p4_shadow_begin(&s,1000,2));CHECK(p4_shadow_step(&s,1000));p4_shadow_abort(&s,p4_message(P4_MSG_MASTER_WKC));
    CHECK(s.status.failed&&!s.status.passed&&!s.status.active&&s.status.error.id==P4_MSG_MASTER_WKC);for(unsigned a=0;a<3;a++)CHECK(!s.control.output.control[a]&&!s.control.output.velocity[a]);p4_shadow_dispose(&s);
    /* IDs and every observed parameter cross the shadow/runtime boundary by
     * value; no text lifetime, formatting or partial first-cause copy. */
    P4Message cause={.id=P4_MSG_MASTER_WKC,.child_id=P4_MSG_MASTER_RX_DEADLINE,
        .fields=P4_MSG_PARAM_AXIS|P4_MSG_PARAM_SLAVE|P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED|P4_MSG_PARAM_SEQUENCE,
        .axis=2,.slave=6,.actual=-1,.expected=12,.sequence=UINT64_MAX};
    p4_shadow_abort(&s,cause);p4_shadow_snapshot(&s,&snap);
    CHECK(!memcmp(&snap.error,&cause,sizeof(cause))&&snap.phase_name==P4_PHASE_FAILED);
    p4_shadow_dispose(&s);p4_shadow_abort(&s,p4_message(P4_MSG_NONE));
    CHECK(s.status.error.id==P4_MSG_SHADOW_ABORTED);p4_shadow_dispose(&s);
    m.motion_config_valid=false;CHECK(!p4_shadow_prepare(&s,&cfg,&m));CHECK(s.status.failed&&s.status.error.id==P4_MSG_SHADOW_CONFIG);p4_shadow_dispose(&s);
    p4_shadow_snapshot(NULL,&snap);CHECK(!snap.passed&&!snap.active);
}
int main(void){for(unsigned lag=1;lag<=4;lag++)full_run(lag);phase_timing();failures();printf("P4 shadow: %u checks passed (real compiler/controller; no hardware)\n",checks);return 0;}
