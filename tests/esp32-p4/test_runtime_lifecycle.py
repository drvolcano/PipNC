"""Execute production runtime lifecycle functions without SDK or hardware.

The C bodies, including the complete CPU1 worker, are extracted verbatim from
p4_main.c. SDK scheduling, storage and native-controller boundaries are mocked;
there is no copied runtime admission or restart algorithm in this test.

python3 tests/esp32-p4/test_runtime_lifecycle.py -v
python3 tests/esp32-p4/test_runtime_lifecycle.py --sanitize -v
"""
from pathlib import Path
import os
import re
import shlex
import subprocess
import sys
import tempfile
import unittest

from test_runtime_broker import ROOT, MAIN, function, lifecycle_types

SANITIZE = os.environ.get("P4_LIFECYCLE_SANITIZE") == "1"

PRELUDE = r'''
#define _POSIX_C_SOURCE 200809L
#include "p4_runtime.h"
#include "p4_shadow.h"
#include "p4_config.h"
#include "p4_storage.h"
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* lifecycle types */
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);abort();}}while(0)
static int state_lock,lock_depth;
static int64_t mock_now=1000000,lock_exit_cost;
static void esp_fill_random(void *out,size_t size){memset(out,0x5a,size);}
static unsigned lock_exit_countdown;static void (*lock_enter_hook)(void),(*unlock_hook)(void);
#define portENTER_CRITICAL(p) do{(void)(p);CHECK(!lock_depth);if(lock_enter_hook){void(*hook)(void)=lock_enter_hook;lock_enter_hook=NULL;hook();}lock_depth++;}while(0)
#define portEXIT_CRITICAL(p) do{(void)(p);CHECK(lock_depth==1);lock_depth--;if(lock_exit_countdown&&!--lock_exit_countdown)mock_now+=lock_exit_cost;if(unlock_hook){void(*hook)(void)=unlock_hook;unlock_hook=NULL;hook();}}while(0)
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY 0xffffffffU
#define pdMS_TO_TICKS(x) (x)
#define IRAM_ATTR
#define ESP_OK 0
#define ESP_ERROR_CHECK(x) CHECK((x)==0)
#define ESP_LOGE(...) ((void)0)
#define GPTIMER_CLK_SRC_DEFAULT 0
#define GPTIMER_COUNT_UP 0
typedef int esp_err_t;
typedef int BaseType_t;
typedef void *gptimer_handle_t;
typedef void *SemaphoreHandle_t;
typedef struct {uint64_t count_value,alarm_value;} gptimer_alarm_event_data_t;
typedef struct {int clk_src,direction,resolution_hz;} gptimer_config_t;
typedef struct {bool(*on_alarm)(gptimer_handle_t,const gptimer_alarm_event_data_t*,void*);} gptimer_event_callbacks_t;
typedef struct {uint64_t alarm_count,reload_count;struct{bool auto_reload_on_alarm;}flags;} gptimer_alarm_config_t;
static P4RuntimeSnapshot state;
static P4Mode update_origin;
static LifecycleAdmission lifecycle;
static BusService bus_service;
static DIService di_service;
static uint32_t lifecycle_highwater,shadow_revision,shadow_cleanup_revision,shadow_worker_revision,shadow_detached_revision;
static bool shadow_preparing,shadow_producer_active,boot_autostart_pending;
static P4MachineSettings machine;
static P4Control controller;
static P4ControlSnapshot terminal_result,native_snapshot;
static bool terminal_result_valid;
static P4ControlConfig controller_config,workspace_config;
static NCConfiguration nc_configuration;
static unsigned nc_applies,caps_prepares,caps_applies,master_configures;
static bool nc_apply_ok,caps_apply_ok;static void(*nc_storage_hook)(void),(*nc_apply_hook)(void);
static P4ControlLimits workspace_limits;
static bool workspace_pending;
static uint64_t workspace_epoch;
static P4Shadow shadow;
static P4Program program;
static ProgramClaim program_claim;
static uint64_t program_generation,program_preparation_generation;
static bool program_producer_active,override_begin_pending;
static uint64_t override_revision,override_epoch,override_id,override_generation;static double override_percent;
static P4Stream *published_stream;
static char *program_document;
struct P4Stream {bool done,cancelled;unsigned produced;};
static struct P4Stream fake_stream;
static void *program_lock=(void*)1,*files_lock=(void*)2,*commands=(void*)3,*realtime_task;
static char owner_token[33];
static char override_owner[sizeof(owner_token)];
static uint64_t owner_until,client_sequence,request_sequence,command_id,controller_epoch,preparation_generation,last_preparation_id;
static P4ControlRequest active_request,pending_request,event_ack_request;
static bool have_request,request_pending,event_ack_pending,reconfigure_pending;
static bool touch_input_limited;static uint64_t touch_input_until_us,touch_jog_until_us[3];
static atomic_uint stop_requested;
static atomic_uint alarm_max_lateness;
static jmp_buf worker_exit;
static int scene,queue_calls,init_calls,abort_calls,master_stops,permission_off;
static int request_calls,detach_calls,dispose_calls,task_calls,notify_calls,limit_calls;
static unsigned attach_calls;static bool stop_during_program_attach,stop_during_program_request;
static bool hold_stage_valid;
static unsigned storage_saves,storage_pos_saves,storage_machine_saves,storage_recovers,command_sends,master_starts;
static bool storage_save_success,storage_recover_success,last_restore;
static int files_depth;
static bool files_epoch_changes;
static P4MachineSettings disk_machine;
static uint64_t received_sequence[4];static bool received_pause[4];
static void *created_argument;
static void (*created_function)(void*);static unsigned shadow_begins,shadow_aborts;
static LifecycleCommand last_queued;static bool prepare_shadow_success;static unsigned shadow_prepares,shadow_publication_race;
static bool stop_during_shadow_dispose;
static bool benchmark_keep_mode,benchmark_missing,benchmark_invalid,benchmark_stop_read;
static unsigned benchmark_file_reads,plan_calls;
static P4Message shadow_abort_reason;
static bool service_stop_injected,bus_interrupted,old_recovery_stage;static unsigned master_cycles;
static bool timer_running,master_opened,lock_cancels_prepare,prepare_cancels,prepare_epoch_changes,stepped;
static bool boot_queue_fail,timer_initialized;static unsigned worker_ready_signals;
static bool context_oom,task_create_fail;static unsigned context_live,context_copies;static int prepared_context_value;
static bool prepare_with_stream,producer_failure,producer_stop_race;static unsigned producer_calls,program_actor_delays;
static bool override_accept;static unsigned override_calls;
enum {RESTART=1,RECOVER_RESTART,START_FAIL,MISSED_TICK,BOOT_STOP,OWNER_EXPIRY,PUBLICATION_COST,INITIAL_LIMITS,PERSISTENCE_STOP,STALE_SHADOW_START,VALID_SHADOW_START,TIMING_LOCK_COST,CONTROL_FAIL,CONTROL_BUDGET,SHADOW_BUDGET,BUS_FAIL,REINIT_FAIL,SHADOW_BEGIN_FAIL,TIMING_SUCCESS,CONTROL_FAIL_BUDGET,SHADOW_FAIL_BUDGET,LATE_START_NEW,EXPIRED_START,STOP_DURING_START,STALE_SHADOW_NEW,EXPIRE_DURING_START,OLD_EPOCH_START,OLD_OWNER_START,BOOT_AUTO,BOOT_AUTO_FAIL,BOOT_AUTO_BUS_FAIL,BOOT_AUTO_STOP_START,DIRECT_BOOT_RUNNING,DIRECT_BOOT_MAINT,DIRECT_BOOT_DI2_LOW,NC_SERVICE_STOP,NC_SERVICE_RELEASE,NC_SERVICE_IDLE_HOLD,NC_SERVICE_OFFLINE_CONFIG,MASTER_SERVICE_STOP,FULL_DURING_NC,BUS_RECONNECT,OP_DRIVE_RECOVER,OP_DRIVE_TIMEOUT,OP_DRIVE_CANCEL};
static ProgramEventsState timing_events={.id=42};
static void shadow_prepare_task(void*);
static void realtime_worker(void*);
static bool shadow_cleanup(uint32_t);
static void request_stop_locked(void);
static void boot_health_complete(bool);
static void shadow_retire(uint32_t);
static void (*delay_hook)(void);
static void vTaskDelay(unsigned ticks){CHECK(!lock_depth&&ticks==1);mock_now+=1000;if(delay_hook)delay_hook();}
static int64_t esp_timer_get_time(void){return mock_now;}
#define esp_err_to_name(code) "mock"
static int xTaskCreatePinnedToCore(void(*fn)(void*),const char *name,unsigned stack,void *arg,unsigned priority,void *handle,int core){
    created_function=fn;(void)name;(void)stack;(void)priority;(void)handle;CHECK(core==0);created_argument=arg;task_calls++;return task_create_fail?0:pdPASS;
}
static int xQueueSend(void *queue,const void *item,unsigned wait){
    CHECK(queue==commands&&item&&wait==0);last_queued=*(const LifecycleCommand*)item;command_sends++;if(boot_queue_fail)return pdFALSE;
    if(last_queued.command==P4_RUN_SHADOW&&shadow_publication_race==1){
        CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));
        state.mode=P4_IDLE;atomic_store(&stop_requested,false); /* CPU1 finished STOP/reset before send returns. */
    }
    if(last_queued.command==P4_RUN_SHADOW&&shadow_publication_race==2){
        shadow_worker_revision=last_queued.revision;lifecycle.message.revision=0;shadow.status.active=true;
    }
    return pdTRUE;
}
static void xQueueReset(void *queue){CHECK(queue==commands);}
static void vTaskDelete(void *task){CHECK(task==NULL);}
static void vTaskNotifyGiveFromISR(void *task,BaseType_t *wake){(void)task;*wake=pdFALSE;}
static int gptimer_new_timer(const gptimer_config_t *config,gptimer_handle_t *timer){CHECK(config->resolution_hz==1000000);*timer=(void*)4;return 0;}
static int gptimer_register_event_callbacks(gptimer_handle_t timer,const gptimer_event_callbacks_t *callbacks,void *arg){CHECK(timer&&callbacks->on_alarm&&arg==NULL);return 0;}
static int gptimer_set_alarm_action(gptimer_handle_t timer,const gptimer_alarm_config_t *alarm){CHECK(timer&&alarm->alarm_count==1000);return 0;}
static int gptimer_enable(gptimer_handle_t timer){CHECK(timer);timer_initialized=true;return 0;}
static int gptimer_set_raw_count(gptimer_handle_t timer,uint64_t n){CHECK(timer&&n==0);return 0;}
static int gptimer_start(gptimer_handle_t timer){CHECK(timer&&!timer_running);timer_running=true;
    if(scene==OWNER_EXPIRY){
        controller.enable_mask=controller.home.reference_mask=7;
        controller.mode=P4_CONTROL_VELOCITY;controller.sample_us=(uint64_t)mock_now;
        active_request=(P4ControlRequest){.mode=P4_CONTROL_VELOCITY,.id=88,.axis=0,.velocity_mm_s=4.,.deceleration=20.,.epoch=controller_epoch};
        controller.request=active_request;have_request=true;
        strcpy(owner_token,"new-controller-owner");owner_until=1;state.owner_active=true;
    }
    return 0;
}
static int gptimer_stop(gptimer_handle_t timer){CHECK(timer&&timer_running);timer_running=false;return 0;}
static int p4_raw_init(void){return 0;}
static uint32_t p4_raw_drops(void){return 0;}
static uint32_t ulTaskNotifyTake(int clear,unsigned timeout){
    CHECK(clear==pdTRUE);if(!timeout)return 0;CHECK(timeout==100);notify_calls++;
    if(scene==CONTROL_BUDGET){lock_exit_countdown=1;lock_exit_cost=40;}
    if(scene==DIRECT_BOOT_RUNNING||scene==DIRECT_BOOT_MAINT||scene==DIRECT_BOOT_DI2_LOW)mock_now+=1000;
    if(scene==NC_SERVICE_RELEASE||scene==NC_SERVICE_IDLE_HOLD||scene==OWNER_EXPIRY)mock_now+=1000;
    if(scene==NC_SERVICE_RELEASE&&notify_calls==2){CHECK(master_cycles==1&&controller.enable_mask==7);p4_runtime_release(owner_token);}
    if(scene==NC_SERVICE_IDLE_HOLD&&notify_calls==2){
        CHECK(master_cycles==1&&hold_stage_valid);
        CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0})&&atomic_load(&stop_requested)==STOP_IDLE_HOLD);
    }
    return scene==MISSED_TICK?0:1;
}
static int xQueueReceive(void *queue,void *item,unsigned wait){
    CHECK(queue==commands);(void)wait;queue_calls++;
    if(scene==DIRECT_BOOT_RUNNING||scene==DIRECT_BOOT_MAINT||scene==DIRECT_BOOT_DI2_LOW){
        if(queue_calls==1){CHECK(!command_sends&&!task_calls&&!state.boot_verified);boot_health_complete(true);return pdFALSE;}
        if(queue_calls==2){
            CHECK(!task_calls&&state.mode==P4_STARTING&&command_sends==1&&last_queued.command==P4_START);
            CHECK(!master_starts&&!owner_token[0]&&!state.shadow_passed&&!state.shadow_active);
            if(scene==DIRECT_BOOT_MAINT){
                P4RuntimeSnapshot view;p4_runtime_snapshot(&view);CHECK(view.maintenance_available);
                CHECK(p4_runtime_acquire_checked("maintenance-during-auto-start",controller_epoch,(char[33]){0},&(PipNcDiagnostic){0}));
                CHECK(state.maintenance_owner&&lifecycle.automatic_service);
                CHECK(p4_runtime_control(owner_token,1,NULL,true,false,&(PipNcDiagnostic){0})&&!have_request&&!request_pending);
            }
            *(LifecycleCommand*)item=last_queued;return pdTRUE;
        }
        CHECK(timer_running&&master_opened&&master_starts==1&&!master_stops);return pdFALSE;
    }
    if(scene==BOOT_AUTO||scene==BOOT_AUTO_FAIL||scene==BOOT_AUTO_BUS_FAIL||scene==BOOT_AUTO_STOP_START){
        if(queue_calls==1){CHECK(!command_sends&&!master_starts&&!state.boot_verified);boot_health_complete(true);return pdFALSE;}
        if(queue_calls==2){CHECK(command_sends==1&&last_queued.command==P4_START&&!boot_autostart_pending);*(LifecycleCommand*)item=last_queued;return pdTRUE;}
        CHECK(master_starts==1&&!boot_autostart_pending);longjmp(worker_exit,1);
    }
    if(scene==STALE_SHADOW_START){
        if(queue_calls>1){CHECK(master_starts==0);longjmp(worker_exit,1);}
        CHECK(!timer_running&&master_stops==1&&permission_off==1&&state.mode==P4_IDLE&&!atomic_load(&stop_requested));
        if(queue_calls==1){*(LifecycleCommand*)item=(LifecycleCommand){.command=P4_RUN_SHADOW,.revision=1};return pdTRUE;}
        longjmp(worker_exit,1);
    }
    if(scene==PERSISTENCE_STOP){CHECK(!timer_running&&master_stops==1&&permission_off==1&&state.mode==P4_IDLE);longjmp(worker_exit,1);}
    if(scene==BOOT_STOP){CHECK(state.mode==P4_BOOTCHECK&&!state.boot_verified);CHECK(master_stops==1);longjmp(worker_exit,1);}
    if((scene==LATE_START_NEW||scene==STALE_SHADOW_NEW)&&queue_calls==2){*(LifecycleCommand*)item=lifecycle.message;return pdTRUE;}
    if((scene==OP_DRIVE_RECOVER||scene==OP_DRIVE_TIMEOUT||scene==OP_DRIVE_CANCEL)&&queue_calls>1){
        if(state.mode==P4_RECOVERING&&last_queued.command==P4_RECOVER){*(LifecycleCommand*)item=last_queued;return pdTRUE;}
        if(!timer_running){CHECK(scene==OP_DRIVE_CANCEL);longjmp(worker_exit,1);}return pdFALSE;
    }
    if(scene==OWNER_EXPIRY&&queue_calls>1)return pdFALSE;
    if(scene==BUS_RECONNECT&&queue_calls>1){
        CHECK(queue_calls<10);
        if(last_queued.command==P4_START&&state.mode==P4_STARTING){*(LifecycleCommand*)item=last_queued;return pdTRUE;}
        CHECK(!timer_running&&bus_service.episode&&state.core_events[1].pending);mock_now=(int64_t)bus_service.retry_due_us;return pdFALSE;
    }
    if((scene==NC_SERVICE_STOP||scene==NC_SERVICE_RELEASE||scene==NC_SERVICE_IDLE_HOLD||scene==NC_SERVICE_OFFLINE_CONFIG||scene==FULL_DURING_NC)&&queue_calls>1){
        if(timer_running)return pdFALSE;CHECK(scene==FULL_DURING_NC);longjmp(worker_exit,1);
    }
    if(queue_calls>1){CHECK(scene==TIMING_SUCCESS?timer_running:!timer_running);longjmp(worker_exit,1);}
    if(scene==RESTART||scene==LATE_START_NEW||scene==OWNER_EXPIRY||scene==NC_SERVICE_STOP||scene==NC_SERVICE_RELEASE||scene==NC_SERVICE_IDLE_HOLD||scene==NC_SERVICE_OFFLINE_CONFIG||scene==MASTER_SERVICE_STOP||scene==FULL_DURING_NC||scene==BUS_RECONNECT)bus_service.armed=true;
    P4Command cmd=(scene==VALID_SHADOW_START||scene==SHADOW_BUDGET||scene==SHADOW_FAIL_BUDGET||scene==SHADOW_BEGIN_FAIL||scene==STALE_SHADOW_NEW)?P4_RUN_SHADOW:scene==RECOVER_RESTART?P4_RECOVER:P4_START;
    lifecycle=(LifecycleAdmission){.message={.command=cmd,.revision=1},.epoch=controller_epoch,.previous=P4_IDLE};lifecycle_highwater=1;
    state.mode=cmd==P4_RUN_SHADOW?P4_SHADOW:cmd==P4_RECOVER?P4_RECOVERING:P4_STARTING;
    if(cmd==P4_RUN_SHADOW){shadow_revision=1;state.shadow_active=true;}
    *(LifecycleCommand*)item=lifecycle.message;
    if(scene==LATE_START_NEW||scene==STALE_SHADOW_NEW){
        lifecycle.message.revision=lifecycle_highwater=2;
        if(scene==STALE_SHADOW_NEW)shadow_revision=2;
    }
    if(scene==EXPIRED_START||scene==EXPIRE_DURING_START){
        strcpy(owner_token,"reserved-owner");strcpy(lifecycle.owner,owner_token);lifecycle.owned=true;
        owner_until=(uint64_t)mock_now+(scene==EXPIRED_START?0:100);state.owner_active=true;
    }
    if(scene==OLD_EPOCH_START)lifecycle.epoch=controller_epoch-1;
    if(scene==OLD_OWNER_START){lifecycle.owned=true;strcpy(lifecycle.owner,"previous-owner");strcpy(owner_token,"current-owner");owner_until=(uint64_t)mock_now+2000000;state.owner_active=true;}
    /* A previously sampled, stopped controller must be reinitialized AFTER
     * commissioning, not merely once at worker creation. */
    controller.sample_us=10;controller.have_sample=true;controller.finished=true;
    if(scene==RESTART||scene==RECOVER_RESTART){
        strcpy(owner_token,"pre-start-owner");owner_until=(uint64_t)mock_now+2000000;state.owner_active=true;
        have_request=request_pending=event_ack_pending=true;touch_input_limited=true;touch_input_until_us=(uint64_t)mock_now+100000;
    }
    return pdTRUE;
}
bool p4_config_control(const P4MachineSettings *m,P4ControlConfig *out){CHECK(m==&machine||m);memset(out,0,sizeof(*out));out->counts_per_mm[0]=out->counts_per_mm[1]=out->counts_per_mm[2]=1280;return true;}
bool p4_control_init(P4Control *c,uint64_t epoch,const P4ControlConfig *cfg){
    uint64_t high=c->output_sequence;memset(c,0,sizeof(*c));c->configured=true;c->epoch=epoch;c->config=*cfg;c->output_sequence=high;init_calls++;return !(scene==REINIT_FAIL&&init_calls==2);
}
void p4_control_abort(P4Control *c,P4Message reason){
    CHECK(p4_message_present(reason));abort_calls++;c->enable_mask=0;c->home.reference_mask=0;c->events=NULL;c->stream=NULL;
    if(scene==CONTROL_BUDGET){
        c->mode=P4_CONTROL_STOP;memset(&c->stream_state,0,sizeof(c->stream_state));
        if(reason.id==P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS)mock_now+=7;
    }
}
void p4_control_snapshot(const P4Control *c,P4ControlSnapshot *out){
    *out=native_snapshot;out->configured=c->configured;out->finished=c->finished;out->epoch=c->epoch;out->sample_us=c->sample_us;out->fault=c->fault;out->enable_mask=c->enable_mask;out->limits_revision=c->limits_revision;
    out->output=c->output;out->reference_mask=c->home.reference_mask;out->mode=c->mode;
    for(unsigned a=0;a<3;a++)out->position_count[a]=c->raw_count[a]-c->origin_count[a];
    if(scene==PUBLICATION_COST&&stepped&&timer_running){mock_now+=1001;stepped=false;}
    if(scene==TIMING_LOCK_COST&&stepped&&timer_running){lock_exit_countdown=3;lock_exit_cost=501;stepped=false;}
    if(scene==TIMING_SUCCESS&&stepped&&timer_running){mock_now+=40;stepped=false;}
    if(scene==INITIAL_LIMITS&&limit_calls){CHECK(c->limits_revision==1&&state.stored_limits_revision==1&&!state.workspace_pending);longjmp(worker_exit,1);}
}
bool p4_master_configure(const P4MachineSettings *m){CHECK(m);master_configures++;return true;}
bool p4_master_prepare_motion_caps(const P4MachineSettings *m,P4MasterMotionCaps *out){
    CHECK(!lock_depth&&m&&out);caps_prepares++;memset(out,0,sizeof(*out));out->run_current_ma=m->run_current_ma;out->hold_current_ma=m->hold_current_ma;
    out->supply_voltage_mv=m->supply_voltage_mv;out->full_steps_per_rev=m->full_steps_per_rev;out->velocity_range=1;
    for(unsigned a=0;a<3;a++)out->raw_velocity_limit[a]=123;return true;
}
bool p4_master_apply_motion_caps(const P4MasterMotionCaps *caps){CHECK(!lock_depth&&caps&&caps->raw_velocity_limit[0]==123);caps_applies++;return caps_apply_ok;}
int p4_control_reconfigure(P4Control *c,uint64_t old,uint64_t next,const P4ControlConfig *cfg,bool preserve){
    CHECK(!lock_depth&&c==&controller&&old==c->epoch&&cfg);nc_applies++;
    if(!nc_apply_ok)return -1;
    c->config=*cfg;c->epoch=next;c->limits_revision=0;
    if(!preserve){c->home.reference_mask=c->enable_mask=0;c->mode=P4_CONTROL_STOP;memset(&c->output,0,sizeof(c->output));}
    if(nc_apply_hook)nc_apply_hook();return 0;
}
int p4_master_start(void){
    master_starts++;master_opened=!(scene==START_FAIL||scene==BOOT_AUTO_FAIL);
    if(scene==STOP_DURING_START||scene==BOOT_AUTO_STOP_START)CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));
    if(scene==EXPIRE_DURING_START)mock_now=(int64_t)owner_until;
    return scene==START_FAIL||scene==BOOT_AUTO_FAIL?-1:0;
}
int p4_master_start_recovery(void){master_opened=true;return 0;}
static unsigned drive_reset_calls;static int drive_reset_result;
int p4_master_recover_drives(void){
 CHECK(!timer_running&&master_opened&&!controller.enable_mask&&!controller.home.reference_mask);drive_reset_calls++;
 if(scene==OP_DRIVE_CANCEL)CHECK(p4_runtime_command(P4_MASTER_STOP,&(PipNcDiagnostic){0}));
 if(scene==OP_DRIVE_TIMEOUT)old_recovery_stage=true;mock_now+=30000;return scene==OP_DRIVE_TIMEOUT?-1:drive_reset_result;
}
bool p4_master_motion_permission(bool enabled){CHECK(!enabled);old_recovery_stage=false;permission_off++;return true;}
bool p4_master_stop_aux_in_hold(void){CHECK(!lock_depth);return hold_stage_valid;}
void p4_master_stop(void){master_stops++;master_opened=false;}
void p4_master_diagnose_fault(void){}
void p4_master_cycle(void){
    CHECK(!old_recovery_stage);master_cycles++;
    if(scene==NC_SERVICE_RELEASE||scene==OWNER_EXPIRY){
        CHECK(master_cycles==(unsigned)notify_calls);
        if(scene==OWNER_EXPIRY||notify_calls==2)CHECK(!permission_off&&controller.enable_mask==7&&controller.home.reference_mask==7);
        if(scene==OWNER_EXPIRY)CHECK(request_calls==1&&controller.request.id==88&&controller.request.velocity_mm_s==0.&&!owner_token[0]);
    }
    if(scene==PUBLICATION_COST||scene==TIMING_LOCK_COST||scene==CONTROL_BUDGET||scene==SHADOW_BUDGET||scene==CONTROL_FAIL||scene==BUS_FAIL||scene==TIMING_SUCCESS||scene==CONTROL_FAIL_BUDGET||scene==SHADOW_FAIL_BUDGET)mock_now+=200;
}
void p4_master_snapshot(P4MasterSnapshot *out){
    memset(out,0,sizeof(*out));out->state=master_opened?P4_MASTER_OPERATIONAL:P4_MASTER_STOPPED;out->opened=out->mapped=out->link_up=master_opened;out->last_wkc=P4_MASTER_EXPECTED_WKC;out->aggregate_al_state=8;out->discovered_slaves=P4_MASTER_SLAVES;out->actuators_off=true;out->all_outputs_zero=!master_opened;out->outputs[0]=master_opened?P4_MASTER_ALIVE_MASK:0;out->di_valid=true;out->digital_inputs=3;out->inputs_valid=true;out->sample_time_us=(uint64_t)mock_now;
    if(scene==CONTROL_BUDGET&&timer_running&&master_cycles==1&&!stepped){lock_exit_countdown=1;lock_exit_cost=20;}
    if(scene==DIRECT_BOOT_DI2_LOW)out->digital_inputs=1;
    if((scene==START_FAIL||scene==BOOT_AUTO_FAIL)&&master_starts&&!master_stops)out->fault_reason=p4_message(P4_MSG_MASTER_COMMISSION_LINK);
    if(scene==BUS_RECONNECT&&timer_running&&master_cycles==1&&!bus_interrupted){bus_interrupted=true;out->state=P4_MASTER_FAULT;out->fault=P4_MASTER_FAULT_WKC;out->fault_reason=p4_message(P4_MSG_MASTER_LINK_LOST);}
    if((scene==BUS_FAIL||scene==BOOT_AUTO_BUS_FAIL)&&timer_running){out->state=P4_MASTER_FAULT;out->fault_reason=p4_message(P4_MSG_MASTER_WKC);}
}
bool p4_master_stage(const P4MasterOutputFrame *frame,uint64_t until){(void)frame;(void)until;CHECK(false);return false;}
int p4_control_step(P4Control *c,const P4ControlInput *input,P4ControlOutput *output){
    CHECK(input->fresh&&input->operational);memset(output,0,sizeof(*output));stepped=true;
    if(scene==PUBLICATION_COST||scene==TIMING_LOCK_COST||scene==CONTROL_FAIL||scene==TIMING_SUCCESS)mock_now+=300;
    if(scene==CONTROL_BUDGET){
        mock_now+=741;c->mode=P4_CONTROL_PROGRAM;c->events=&timing_events;c->stream=&fake_stream;
        c->stream_state.source_line=17;c->stream_state.source_index=14;c->stream_state.kind=3;
    }
    if(scene==CONTROL_FAIL_BUDGET)mock_now+=801;
    if(scene==CONTROL_FAIL||scene==CONTROL_FAIL_BUDGET){c->error=p4_message(P4_MSG_CONTROL_FOLLOWING_ERROR);c->fault=true;return -1;}
    if(scene==RESTART||scene==RECOVER_RESTART||scene==LATE_START_NEW){
        CHECK(init_calls==2&&c->epoch==2&&!c->have_sample&&c->sample_us==0&&!c->finished);
        CHECK(bus_service.armed); /* Successful explicit recovery resumes the bus service. */
        CHECK(!owner_token[0]&&!owner_until&&!state.owner_active&&!have_request&&!request_pending&&!event_ack_pending&&!touch_input_limited&&!touch_input_until_us);
        p4_runtime_release("pre-start-owner");CHECK(!atomic_load(&stop_requested)&&timer_running);longjmp(worker_exit,1);
    }
    if(scene==DIRECT_BOOT_RUNNING||scene==DIRECT_BOOT_MAINT||scene==DIRECT_BOOT_DI2_LOW){
        CHECK(master_starts==1&&!master_stops&&!shadow_begins&&!state.shadow_passed&&!state.shadow_active&&state.mode==(scene==DIRECT_BOOT_DI2_LOW&&master_cycles==2?P4_STOPPING:P4_RUNNING)&&timer_running);
        CHECK(!task_calls&&!shadow_prepares&&!dispose_calls&&command_sends==1&&init_calls==2);
        CHECK(!owner_token[0]&&!state.owner_active&&!c->enable_mask&&!c->home.reference_mask&&!attach_calls);
        CHECK(request_calls==(scene==DIRECT_BOOT_DI2_LOW?1:0));
        CHECK(state.core_events[3].pending==(scene==DIRECT_BOOT_DI2_LOW));
        CHECK(!state.core_events[2].pending&&!state.core_events[1].pending&&!state.runtime_error.id&&!c->fault);
        for(unsigned i=0;i<P4_MASTER_OUTPUT_BYTES;i++)CHECK(state.master.outputs[i]==(i==0?P4_MASTER_ALIVE_MASK:0));
        c->have_sample=true;c->sample_us=input->sample_us;
        if(master_cycles==2048)longjmp(worker_exit,1);
    }
    if(scene==OP_DRIVE_RECOVER||scene==OP_DRIVE_TIMEOUT||scene==OP_DRIVE_CANCEL){
        if(!service_stop_injected){service_stop_injected=true;CHECK(p4_runtime_command(P4_RECOVER,&(PipNcDiagnostic){0}));}
        else{
            CHECK(timer_running&&master_opened&&master_starts==1&&!master_stops&&drive_reset_calls==1&&init_calls==3&&permission_off==1&&!old_recovery_stage);
            CHECK(!owner_token[0]&&!c->enable_mask&&!c->home.reference_mask&&state.drive_recovery_required==(scene==OP_DRIVE_TIMEOUT));
            CHECK(scene==OP_DRIVE_TIMEOUT?state.runtime_error.id!=0:state.runtime_error.id==0);longjmp(worker_exit,1);
        }
    }
    if(scene==NC_SERVICE_IDLE_HOLD){
        if(master_cycles==1){
            c->mode=P4_CONTROL_HOLD;c->finished=true;c->enable_mask=c->home.reference_mask=7;
            c->sample_us=input->sample_us;c->deadline_us=input->sample_us+P4_CONTROL_LEASE_US;
            c->request.aux_mask=3;hold_stage_valid=true;
            for(unsigned axis=0;axis<3;axis++)c->output.control[axis]=5;
        }else{
            CHECK(master_cycles==(unsigned)notify_calls&&timer_running&&master_opened&&!master_stops&&!permission_off);
            CHECK(c->mode==P4_CONTROL_HOLD&&c->home.reference_mask==7&&c->enable_mask==7);
            CHECK(!c->request.aux_mask&&request_calls==1);
            if(master_cycles==3){CHECK(state.mode==P4_RUNNING);longjmp(worker_exit,1);}
            c->sample_us=input->sample_us;
        }
    }
    if(scene==NC_SERVICE_RELEASE){
        if(master_cycles==1){
            c->mode=P4_CONTROL_HOLD;c->enable_mask=c->home.reference_mask=7;
            c->deadline_us=input->sample_us+P4_CONTROL_LEASE_US;
            strcpy(owner_token,"current-service-owner");owner_until=(uint64_t)mock_now+2000000;
        }else{
            CHECK(timer_running&&master_opened&&!master_stops&&!permission_off&&c->enable_mask==7&&c->home.reference_mask==7&&!owner_token[0]);
            CHECK(c->deadline_us==input->sample_us+P4_CONTROL_LEASE_US&&!request_calls&&!atomic_load(&stop_requested));
            if(master_cycles==320)longjmp(worker_exit,1);
        }
        c->sample_us=input->sample_us;
    }
    if(scene==NC_SERVICE_STOP||scene==NC_SERVICE_OFFLINE_CONFIG||scene==MASTER_SERVICE_STOP||scene==FULL_DURING_NC){
        if(!service_stop_injected){
            service_stop_injected=true;c->enable_mask=c->home.reference_mask=7;c->raw_count[0]=12345;c->previous_references=1;c->phase_debt[0]=3.;
            strcpy(owner_token,"current-service-owner");owner_until=(uint64_t)mock_now+2000000;
            if(scene==NC_SERVICE_STOP)p4_runtime_stop(owner_token,controller_epoch);
            else CHECK(p4_runtime_command(scene==MASTER_SERVICE_STOP?P4_MASTER_STOP:P4_STOP,&(PipNcDiagnostic){0}));
            if(scene==NC_SERVICE_OFFLINE_CONFIG)state.control_configured=false;
        }else{
            CHECK(timer_running&&master_opened&&!master_stops&&permission_off==1&&!c->enable_mask&&!c->home.reference_mask);
            CHECK(scene==NC_SERVICE_STOP?p4_runtime_owned("current-service-owner"):!owner_token[0]);
            CHECK(c->raw_count[0]==12345&&c->previous_references==1&&c->phase_debt[0]==3.&&master_cycles>=2&&!bus_service.episode);longjmp(worker_exit,1);
        }
    }
    if(scene==BUS_RECONNECT&&bus_interrupted){
        CHECK(timer_running&&master_opened&&master_starts==2&&state.core_events[1].pending&&!state.core_events[1].recovering&&!bus_service.episode);
        CHECK(state.core_events[1].id==2&&state.core_events[1].cause.id==P4_MSG_MASTER_LINK_LOST&&!c->enable_mask&&!c->home.reference_mask&&!owner_token[0]);
        CHECK(!request_calls&&!attach_calls&&!task_calls);longjmp(worker_exit,1);
    }
    if(scene==OWNER_EXPIRY){CHECK(timer_running&&state.mode==P4_RUNNING&&!master_stops&&c->enable_mask==7&&c->home.reference_mask==7&&!owner_token[0]);longjmp(worker_exit,1);}
    return 0;
}
int p4_control_request(P4Control *c,const P4ControlRequest *r){
    CHECK(request_calls<4);received_sequence[request_calls]=r->sequence;received_pause[request_calls]=r->pause;request_calls++;
    if(scene==OWNER_EXPIRY)c->request=*r;
    if(r->mode==P4_CONTROL_STOP&&scene==FULL_DURING_NC)CHECK(p4_runtime_command(P4_MASTER_STOP,&(PipNcDiagnostic){0}));
    if(r->mode==P4_CONTROL_STOP){c->mode=P4_CONTROL_STOP;c->enable_mask=c->home.reference_mask=0;c->events=NULL;c->stream=NULL;c->stop_seen=true;memset(&c->output,0,sizeof(c->output));}
    if(r->mode==P4_CONTROL_HOLD)CHECK(c->mode==P4_CONTROL_HOLD&&c->finished);
    if(hold_stage_valid&&r->mode==P4_CONTROL_HOLD){CHECK(!r->aux_mask);c->request=*r;}
    if(stop_during_program_request){stop_during_program_request=false;portENTER_CRITICAL(&state_lock);request_stop_locked();portEXIT_CRITICAL(&state_lock);}
    return 0;
}
int p4_control_attach_program(P4Control *c,P4Stream *p,ProgramEventsState *e){attach_calls++;c->stream=p;c->events=e;if(stop_during_program_attach){stop_during_program_attach=false;portENTER_CRITICAL(&state_lock);request_stop_locked();portEXIT_CRITICAL(&state_lock);}return 0;}
bool p4_control_detach_program(P4Control *c){CHECK(c->mode==P4_CONTROL_HOLD&&c->finished&&c->events->finished&&(!c->stream||c->stream_state.finished));detach_calls++;c->events=NULL;c->stream=NULL;memset(&native_snapshot,0,sizeof(native_snapshot));return true;}
int p4_control_set_limits(P4Control *c,uint64_t epoch,const P4ControlLimits *limits){limit_calls++;CHECK(epoch==c->epoch);if(c->fault)return -1;c->limits_revision=limits->revision;return 0;}
bool p4_program_binding_matches(const P4Program *p,const P4ControlSnapshot *s){(void)p;(void)s;return true;}
int p4_control_override_begin(P4Control *c,uint64_t epoch,uint64_t id,uint64_t revision,double percent){
    CHECK(c==&controller&&epoch==7&&id==77&&revision==override_revision&&percent==override_percent);override_calls++;
    if(!override_accept)return -1;
    c->stream_state.override_revision=revision;c->stream_state.override_requested_percent=percent;return 0;
}
void p4_shadow_dispose(P4Shadow *s){
    CHECK(s==&shadow&&!shadow_producer_active);if(s->program.stream)CHECK(s->program.stream->done);dispose_calls++;
    if(stop_during_shadow_dispose){
        stop_during_shadow_dispose=false;CHECK(shadow_cleanup_revision==shadow_revision);
        CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));scene=PERSISTENCE_STOP;
        if(!setjmp(worker_exit))realtime_worker(NULL);
        CHECK(!shadow_aborts&&!task_calls); /* CPU1 must not touch CPU0-owned disposal. */
    }
}
void p4_shadow_snapshot(const P4Shadow *s,P4ShadowSnapshot *out){*out=s->status;}
void p4_shadow_abort(P4Shadow *s,P4Message why){shadow_aborts++;shadow_abort_reason=why;s->status.active=false;s->status.failed=true;s->status.error=why;}
bool p4_shadow_begin(P4Shadow *s,uint64_t time,unsigned lag){(void)time;(void)lag;shadow_begins++;s->status.active=true;return scene!=SHADOW_BEGIN_FAIL;}
bool p4_shadow_step(P4Shadow *s,uint64_t time){
    (void)time;
    if(scene==VALID_SHADOW_START||scene==STALE_SHADOW_NEW){
        CHECK(timer_running&&master_starts==1&&shadow_begins==1&&state.mode==P4_SHADOW);
        /* Private simulated outputs must never stage a physical frame. */
        s->status.control[0]=1;s->status.velocity[0]=100;s->status.active=false;s->status.passed=true;
    }
    if(scene==SHADOW_BUDGET||scene==SHADOW_FAIL_BUDGET){
        CHECK(timer_running&&state.mode==P4_SHADOW);mock_now+=818;s->status.cycles=1;
        for(unsigned a=0;a<4;a++){s->status.phase_last_us[a]=a+10;s->status.phase_max_us[a]=a+20;}
        if(scene==SHADOW_FAIL_BUDGET)p4_shadow_abort(s,p4_message(P4_MSG_CONTROL_COUNTER_JUMP));
    }
    return true;
}
void p4_shadow_record_timing(P4Shadow *s,uint32_t time){(void)s;(void)time;}
static int xSemaphoreTake(void *lock,unsigned timeout){
    CHECK((lock==program_lock&&timeout==portMAX_DELAY)||(lock==files_lock&&(timeout==0||timeout==portMAX_DELAY)));
    if(lock==files_lock){
        if(files_depth&&timeout==0)return 0;
        CHECK(!files_depth);files_depth++;
        if(files_epoch_changes)state.controller_epoch=++controller_epoch;
    }
    if(lock==program_lock&&lock_cancels_prepare)preparation_generation++;
    return pdTRUE;
}
static void xSemaphoreGive(void *lock){
    if(lock==(void*)5){CHECK(!lock_depth&&timer_initialized&&state.ethernet_ready&&controller.configured&&!master_starts);worker_ready_signals++;return;}
    CHECK(lock==program_lock||lock==files_lock);if(lock==files_lock){CHECK(files_depth==1);files_depth--;}
}
/* Storage is the external transaction boundary. Parser/serialization below
 * are the REAL production p4_settings.c, not a duplicate settings model. */
bool p4_storage_save_machine(const void *data,size_t length,P4MachineSettings *out,PipNcDiagnostic *error){
    CHECK(files_depth==1&&!lock_depth);CHECK(state.files_saving&&(state.mode==P4_IDLE||state.mode==P4_CONFIGURING));storage_saves++;storage_machine_saves++;
    if(nc_storage_hook)nc_storage_hook();
    if(!storage_save_success){if(error){*error=pipnc_diagnostic(PIPNC_DIAG_STORAGE_WRITE_READBACK);pipnc_diagnostic_resource(error,PIPNC_RESOURCE_MACHINE);error->payload=PIPNC_PAYLOAD_IO;error->stage=PIPNC_STAGE_WRITE;error->fields|=PIPNC_DIAG_HAS_STAGE|PIPNC_DIAG_HAS_RESULT|PIPNC_DIAG_HAS_ERRNO|PIPNC_DIAG_HAS_POSITION|PIPNC_DIAG_HAS_GOT|PIPNC_DIAG_HAS_WANT;error->data.io.result=-1;error->data.io.error=EIO;error->data.io.position=16;error->data.io.got=16;error->data.io.want=32;}return false;}
    P4MachineSettings parsed;CHECK(p4_machine_settings_parse(&parsed,data,length,error));*out=parsed;disk_machine=parsed;return true;
}
bool p4_storage_save_pos(const P4MachineSettings *candidate,P4MachineSettings *out,PipNcDiagnostic *error){
    CHECK(files_depth==1&&!lock_depth&&state.mode==P4_CONFIGURING);storage_saves++;storage_pos_saves++;
    if(!storage_save_success){if(error){*error=pipnc_diagnostic(PIPNC_DIAG_STORAGE_WRITE_READBACK);pipnc_diagnostic_resource(error,PIPNC_RESOURCE_MACHINE);error->payload=PIPNC_PAYLOAD_IO;error->stage=PIPNC_STAGE_WRITE;error->fields|=PIPNC_DIAG_HAS_STAGE|PIPNC_DIAG_HAS_RESULT|PIPNC_DIAG_HAS_ERRNO|PIPNC_DIAG_HAS_POSITION|PIPNC_DIAG_HAS_GOT|PIPNC_DIAG_HAS_WANT;error->data.io.result=-1;error->data.io.error=EIO;error->data.io.position=16;error->data.io.got=16;error->data.io.want=32;}return false;}
    P4MachineSettings parsed=*candidate,core=*candidate;char before[4097],after[4097];
    memcpy(core.position,disk_machine.position,sizeof(core.position));core.workspace=disk_machine.workspace;
    CHECK(p4_machine_settings_serialize(&core,before,sizeof(before),error));
    CHECK(p4_machine_settings_serialize(&disk_machine,after,sizeof(after),error)&&!strcmp(before,after));
    CHECK(p4_machine_settings_rederive(&parsed,error));*out=parsed;disk_machine=parsed;return true;
}
bool p4_file_service_save_machine(const void *data,size_t length,P4MachineSettings *out,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);bool ok=p4_storage_save_machine(data,length,out,error);if(ok&&commit)commit->committed=true;return ok;
}
bool p4_file_service_save_settings(P4MachineSettings *next,P4StorageCommit *commit,PipNcDiagnostic *error){
    char text[P4_SETTINGS_MAX_BYTES+1];
    return p4_machine_settings_serialize(next,text,sizeof(text),error)&&
        p4_file_service_save_machine(text,strlen(text),next,commit,error);
}
bool p4_file_service_save_pos(const P4MachineSettings *next,P4MachineSettings *out,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);bool ok=p4_storage_save_pos(next,out,error);if(ok&&commit)commit->committed=true;return ok;
}
bool p4_file_service_recover_machine(bool restore,P4MachineSettings *out,PipNcDiagnostic *error){
    CHECK(files_depth==1&&!lock_depth&&state.files_saving&&state.mode==P4_IDLE);storage_recovers++;last_restore=restore;
    if(!storage_recover_success){pipnc_diagnostic_fail(error,PIPNC_DIAG_STORAGE_RECOVERY_RECHECK);return false;}
    *out=disk_machine;return true;
}
static cJSON mock_json;
bool p4_files_tools_snapshot(cJSON **out,PipNcDiagnostic *error){(void)error;CHECK(files_depth==1&&!lock_depth);*out=&mock_json;return true;}
cJSON *cJSON_GetObjectItemCaseSensitive(const cJSON *json,const char *key){CHECK(json==&mock_json&&!strcmp(key,"selected_tool"));return NULL;}
int cJSON_IsNumber(const cJSON *json){(void)json;return 0;}
int cJSON_IsObject(const cJSON *json){return json&&json->valueint>0;}
cJSON *cJSON_Duplicate(const cJSON *json,int recursive){CHECK(json&&recursive);context_copies++;if(context_oom)return NULL;cJSON *copy=malloc(sizeof(*copy));CHECK(copy);*copy=*json;context_live++;return copy;}
void cJSON_Delete(cJSON *json){if(!json||json==&mock_json)return;CHECK(context_live);context_live--;free(json);}
void cJSON_free(void *pointer){free(pointer);}
char *cJSON_PrintUnformatted(const cJSON *json){CHECK(json==&mock_json);return strdup("{}");}
/* The compiler/document writer is a separate tested boundary. This harness
 * exercises runtime publication/lifetime, with one owned serialized snapshot. */
char *native_program_json_print(const cJSON *json){CHECK(json==&mock_json);return strdup("{}");}
void p4_stream_cancel(P4Stream *p){CHECK(p);p->cancelled=true;}
bool p4_stream_producer_done(const P4Stream *p){return p->done;}
int p4_program_produce_step(P4Program *p,unsigned budget){CHECK(!lock_depth&&budget==32);if(!p->stream)return 1;p->stream->produced++;producer_calls++;if(producer_stop_race){producer_stop_race=false;CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));p4_stream_cancel(p->stream);}if(p->stream->cancelled){p->stream->done=true;return -1;}if(producer_failure){p->message=(P4Message){.id=P4_MSG_STREAM_PREPARE,.child_id=P4_MSG_CONTROL_SOFT_LIMIT,.fields=P4_MSG_PARAM_AXIS|P4_MSG_PARAM_SEQUENCE,.axis=2,.sequence=7948};return -1;}if(p->stream->produced>=2)p->stream->done=true;return 1;}
int p4_shadow_produce_step(P4Shadow *p,unsigned budget){return p4_program_produce_step(&p->program,budget);}
void p4_shadow_cancel(P4Shadow *p){if(p->program.stream)p4_stream_cancel(p->program.stream);}
void p4_program_dispose(P4Program *p){CHECK(!p->handed_off);memset(p,0,sizeof(*p));}
bool p4_runtime_machine(P4MachineSettings *out){*out=machine;return true;}
bool p4_program_prepare_with_context(P4Program *out,const char *source,const char *name,uint64_t id,const P4MachineSettings *m,const P4ControlConfig *cfg,const P4ControlSnapshot *snap,bool admit,double percent,const cJSON *tools,int selected,const cJSON *context){
    (void)source;(void)name;(void)m;(void)cfg;(void)admit;(void)percent;(void)tools;(void)selected;
    prepared_context_value=context?context->valueint:0;out->id=id;out->epoch=snap->epoch;out->ready=true;out->document=&mock_json;
    if(prepare_with_stream)out->stream=&fake_stream;
    if(prepare_cancels){PipNcDiagnostic ignored={0};CHECK(p4_runtime_command(P4_STOP,&ignored));}
    if(prepare_epoch_changes)controller_epoch++;
    return true;
}
bool p4_shadow_prepare(P4Shadow *s,const P4ControlConfig *cfg,const P4MachineSettings *m){
    (void)s;(void)cfg;(void)m;PipNcDiagnostic error={0};shadow_prepares++;
    if(prepare_shadow_success){s->status.prepared=true;s->program.stream=&fake_stream;return true;}
    CHECK(state.shadow_active);CHECK(p4_runtime_command(P4_STOP,&error));
    state.mode=P4_IDLE; /* CPU1 has completed STOP; CPU0 is still preparing. */
    CHECK(!p4_runtime_command(P4_RUN_SHADOW,&error));
    CHECK(!p4_runtime_command(P4_START,&error)&&!p4_runtime_begin_update(true));return true;
}
void p4_benchmark_run(P4BenchmarkResult *out){
    memset(out,0,sizeof(*out));PipNcDiagnostic error={0};CHECK(state.benchmark_active);
    if(benchmark_keep_mode){out->passed=1;out->checks=321;return;}
    CHECK(p4_runtime_command(P4_STOP,&error));state.mode=P4_IDLE;
    CHECK(!p4_runtime_command(P4_START,&error)&&!p4_runtime_begin_update(true));
}
bool p4_file_service_benchmark_source(char **source,size_t *length,PipNcDiagnostic *error){
    CHECK(!lock_depth&&files_depth==1&&state.mode==P4_BENCHMARK&&state.master.state==P4_MASTER_STOPPED);
    benchmark_file_reads++;
    if(benchmark_missing){pipnc_diagnostic_fail(error,PIPNC_DIAG_FILES_GCODE_MISSING);return false;}
    *source=strdup("G0 Z0\n");CHECK(*source);*length=strlen(*source);
    if(benchmark_stop_read)CHECK(p4_runtime_command(P4_STOP,error));
    return true;
}
bool p4_plan_benchmark_run(P4PlanBenchmarkResult *out,const char *source,const P4MachineSettings *m,const P4ControlConfig *cfg){
    CHECK(!lock_depth&&!files_depth&&state.mode==P4_BENCHMARK&&state.master.state==P4_MASTER_STOPPED);
    CHECK(m!=&machine&&cfg!=&controller_config&&!memcmp(m,&machine,sizeof(*m))&&!memcmp(cfg,&controller_config,sizeof(*cfg)));
    CHECK(state.benchmark_active&&!strcmp(source,"G0 Z0\n"));plan_calls++;
    memset(out,0,sizeof(*out));out->source_bytes=(uint32_t)strlen(source);out->timing.compiler_us=100;out->timing.total_us=250;out->timing.clock_valid=true;
    out->ready=!benchmark_invalid;if(benchmark_invalid)out->error=pipnc_diagnostic(PIPNC_DIAG_SETTINGS_CALIBRATION);
    return out->ready;
}
'''

CASES = r'''
static void reset(void){
    hold_stage_valid=false;
    lock_enter_hook=NULL;
    worker_ready_signals=0;timer_initialized=false;CHECK(!context_live);drive_reset_calls=0;drive_reset_result=0;memset(&di_service,0,sizeof(di_service));service_stop_injected=bus_interrupted=old_recovery_stage=false;master_cycles=0;bus_service=(BusService){.armed=false,.revision=1,.next_event_id=2};memset(&nc_configuration,0,sizeof(nc_configuration));nc_applies=caps_prepares=caps_applies=master_configures=0;nc_apply_ok=caps_apply_ok=true;nc_storage_hook=nc_apply_hook=NULL;boot_autostart_pending=boot_queue_fail=false;unlock_hook=NULL;context_copies=0;context_oom=task_create_fail=false;prepared_context_value=0;prepare_with_stream=producer_failure=producer_stop_race=false;producer_calls=program_actor_delays=0;override_accept=true;override_calls=0;
    memset(&state,0,sizeof(state));state.master.all_outputs_zero=state.master.actuators_off=true;state.mode=P4_IDLE;state.boot_verified=true;state.network_config_valid=true;state.ethernet_ready=true;state.machine_config_valid=true;state.control_configured=true;state.shadow_passed=true;
    memset(&controller,0,sizeof(controller));memset(&controller_config,0,sizeof(controller_config));memset(&program,0,sizeof(program));
    memset(&active_request,0,sizeof(active_request));memset(&pending_request,0,sizeof(pending_request));memset(&event_ack_request,0,sizeof(event_ack_request));
    controller_epoch=preparation_generation=program_generation=program_preparation_generation=0;program_producer_active=override_begin_pending=false;published_stream=NULL;fake_stream=(struct P4Stream){0};delay_hook=NULL;memset(&program_claim,0,sizeof(program_claim));program_document=NULL;
    override_epoch=override_id=override_generation=override_revision=0;override_owner[0]=0;override_percent=0.;
    memset(&lifecycle,0,sizeof(lifecycle));boot_autostart_pending=false;lifecycle_highwater=shadow_revision=shadow_cleanup_revision=shadow_worker_revision=shadow_detached_revision=0;shadow_producer_active=false;shadow_preparing=stop_during_shadow_dispose=false;last_queued=(LifecycleCommand){0};prepare_shadow_success=false;shadow_prepares=shadow_publication_race=0;
    benchmark_keep_mode=benchmark_missing=benchmark_invalid=benchmark_stop_read=false;benchmark_file_reads=plan_calls=0;
    terminal_result_valid=false;memset(&terminal_result,0,sizeof(terminal_result));memset(&native_snapshot,0,sizeof(native_snapshot));created_argument=NULL;created_function=NULL;shadow_begins=shadow_aborts=0;shadow_abort_reason=p4_message(P4_MSG_NONE);
    owner_token[0]=0;owner_until=0;request_sequence=client_sequence=command_id=0;have_request=request_pending=event_ack_pending=reconfigure_pending=false;
    clear_touch_input_locked();
    storage_saves=storage_pos_saves=storage_machine_saves=storage_recovers=command_sends=master_starts=0;storage_save_success=storage_recover_success=false;files_depth=0;files_epoch_changes=false;memset(&machine,0,sizeof(machine));memset(&disk_machine,0,sizeof(disk_machine));
    workspace_pending=false;workspace_epoch=0;mock_now=1000000;lock_exit_cost=0;lock_exit_countdown=0;stepped=false;atomic_store(&stop_requested,false);queue_calls=init_calls=abort_calls=master_stops=permission_off=0;
    memset(&shadow,0,sizeof(shadow));
    request_calls=detach_calls=dispose_calls=task_calls=notify_calls=limit_calls=0;attach_calls=0;stop_during_program_attach=stop_during_program_request=false;timer_running=master_opened=false;lock_cancels_prepare=prepare_cancels=prepare_epoch_changes=false;CHECK(lock_depth==0);
}
static void boot_case(void){
    reset();PipNcDiagnostic error={0};state.mode=P4_BOOTCHECK;state.boot_verified=false;
    CHECK(p4_runtime_command(P4_STOP,&error));CHECK(state.mode==P4_BOOTCHECK&&!p4_runtime_begin_update(true));
    CHECK(!p4_runtime_command(P4_START,&error)&&!p4_runtime_command(P4_BENCH,&error));
    scene=BOOT_STOP;if(!setjmp(worker_exit))realtime_worker(NULL);CHECK(state.mode==P4_BOOTCHECK&&!state.boot_verified&&!timer_running);
    state.mode=P4_IDLE;CHECK(!p4_runtime_begin_update(true));state.boot_verified=true;CHECK(p4_runtime_begin_update(true)&&state.mode==P4_UPDATING);
}

/* Production boot never schedules the optional synthetic Shadow check. */
static void boot_fixture(void){
 reset();state.shadow_passed=false;state.network_config_valid=true;state.master.state=P4_MASTER_STOPPED;
 bus_service.armed=true;boot_autostart_pending=true;state.boot_verified=false;state.mode=P4_BOOTCHECK;
}
static void boot_autostart_health_case(void){
 boot_fixture();boot_autostart();CHECK(boot_autostart_pending&&!command_sends&&!master_starts);
 boot_health_complete(true);CHECK(state.boot_verified&&state.mode==P4_IDLE);
 /* Actual WLAN connection/IP are deliberately absent: they are not a bus prerequisite. */
 CHECK(!state.wifi_connected&&!state.wifi_ip[0]);boot_autostart();
 CHECK(!boot_autostart_pending&&command_sends==1&&state.mode==P4_STARTING&&last_queued.command==P4_START);
 CHECK(!lifecycle.owned&&!owner_token[0]&&!state.owner_active&&!state.shadow_active&&!state.shadow_passed&&!task_calls&&!shadow_prepares);
 CHECK(!request_calls&&!master_starts&&!state.control.enable_mask&&!state.control.reference_mask);
 boot_autostart();CHECK(command_sends==1);
 boot_fixture();boot_health_complete(false);CHECK(!state.boot_verified&&state.mode==P4_FAULT&&!boot_autostart_pending&&state.runtime_error.id);boot_autostart();CHECK(!command_sends);
 boot_fixture();runtime_fault(p4_message(P4_MSG_RUNTIME_FAULT));boot_health_complete(true);
 CHECK(state.mode==P4_FAULT&&state.runtime_error.id==P4_MSG_RUNTIME_FAULT&&!boot_autostart_pending);boot_autostart();CHECK(!command_sends);
}
static void stop_between_boot_check_and_reservation(void){
 CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));
 /* CPU1 can already have completed STOP before this old admission resumes. */
 atomic_store(&stop_requested,false);state.mode=P4_IDLE;
}
static void boot_autostart_stop_case(void){
 for(unsigned completed=0;completed<2;completed++){
  boot_fixture();CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));
  if(completed)atomic_store(&stop_requested,false);
  boot_health_complete(true);CHECK(state.mode==(completed?P4_IDLE:P4_STOPPING));boot_autostart();
  CHECK(!boot_autostart_pending&&!command_sends&&!master_starts);
 }
 boot_fixture();boot_health_complete(true);CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));boot_autostart();CHECK(!command_sends&&!boot_autostart_pending);
 boot_fixture();boot_health_complete(true);unlock_hook=stop_between_boot_check_and_reservation;boot_autostart();
 CHECK(!command_sends&&!boot_autostart_pending&&state.mode==P4_IDLE&&!atomic_load(&stop_requested));
 /* A delayed already-published START remains invalid after STOP, even after
  * its flag has been consumed and another explicit attempt owns the queue. */
 boot_fixture();boot_health_complete(true);boot_autostart();LifecycleCommand old=last_queued;
 stop_between_boot_check_and_reservation();boot_autostart();CHECK(command_sends==1);
 portENTER_CRITICAL(&state_lock);CHECK(!lifecycle_current_locked(old));portEXIT_CRITICAL(&state_lock);
 CHECK(p4_runtime_command(P4_START,&(PipNcDiagnostic){0})&&last_queued.revision>old.revision);
 portENTER_CRITICAL(&state_lock);CHECK(!lifecycle_current_locked(old)&&lifecycle_current_locked(last_queued));portEXIT_CRITICAL(&state_lock);
}
static void boot_autostart_rejection_case(void){
 for(unsigned bad=0;bad<14+25;bad++){
  boot_fixture();boot_health_complete(true);
  if(bad==0)state.machine_config_valid=false;if(bad==1)state.ethernet_ready=false;
  if(bad==2)state.network_config_valid=false;if(bad==3)strcpy(owner_token,"operator-intent");
  if(bad==4)state.master.opened=true;if(bad==5)state.master.fault=P4_MASTER_FAULT_WKC;
  if(bad==6)state.master.motion_enabled=true;if(bad==7)state.control.enable_mask=1;
  if(bad==8)state.control.reference_mask=1;if(bad==9)have_request=true;
  if(bad==10)state.program_ready=true;if(bad==11)state.program_preparing=true;
  if(bad==12)program.handed_off=true;if(bad==13)program_claim.active=true;
  if(bad>=14)state.master.outputs[bad-14]=1;
  boot_autostart();CHECK(!boot_autostart_pending&&!command_sends&&!master_starts);
  state.machine_config_valid=state.ethernet_ready=state.network_config_valid=true;state.master.opened=state.master.motion_enabled=false;
  state.master.fault=P4_MASTER_FAULT_NONE;state.control.enable_mask=state.control.reference_mask=0;owner_token[0]=0;
  have_request=state.program_ready=state.program_preparing=program.handed_off=program_claim.active=false;memset(state.master.outputs,0,sizeof(state.master.outputs));
  boot_autostart();CHECK(!command_sends); /* Repair does not re-arm boot intent. */
 }
 boot_fixture();boot_health_complete(true);boot_queue_fail=true;boot_autostart();
 CHECK(command_sends==1&&!lifecycle.message.revision&&state.mode==P4_IDLE&&!boot_autostart_pending);
 boot_queue_fail=false;boot_autostart();CHECK(command_sends==1&&!master_starts);
}
static void boot_autostart_manual_epoch_case(void){
 const P4Command explicit[]={P4_START,P4_BENCH,P4_RECOVER,P4_RUN_SHADOW};
 for(unsigned i=0;i<4;i++){
  boot_fixture();boot_health_complete(true);state.control_configured=true;
  CHECK(p4_runtime_command(explicit[i],&(PipNcDiagnostic){0}));unsigned queues=command_sends;int tasks=task_calls;
  CHECK(!boot_autostart_pending);boot_autostart();CHECK(command_sends==queues&&task_calls==tasks);
 }
 boot_fixture();portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);
 CHECK(boot_autostart_pending);boot_health_complete(true);
 portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);
 boot_autostart();CHECK(!boot_autostart_pending&&!command_sends);
 boot_fixture();boot_health_complete(true);boot_autostart();LifecycleCommand old=last_queued;
 portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();CHECK(!lifecycle_current_locked(old));portEXIT_CRITICAL(&state_lock);
 boot_autostart();CHECK(command_sends==1&&!boot_autostart_pending);
}
static void boot_autostart_worker_case(int selected){
 boot_fixture();scene=selected;
 if(!setjmp(worker_exit))realtime_worker(NULL);
 CHECK(command_sends==1&&master_starts==1&&!boot_autostart_pending&&!request_calls&&!attach_calls&&!shadow_begins);
 CHECK(!owner_token[0]&&!state.owner_active&&!state.shadow_active&&!controller.enable_mask&&!controller.home.reference_mask);
 CHECK(!state.control.enable_mask&&!state.control.reference_mask&&!state.control.output.aux_mask);
 for(unsigned i=0;i<sizeof(state.master.outputs);i++)CHECK(state.master.outputs[i]==(i==0&&state.master.state==P4_MASTER_OPERATIONAL?P4_MASTER_ALIVE_MASK:0));
 if(selected==BOOT_AUTO){CHECK(timer_running&&state.mode==P4_RUNNING&&init_calls==2&&!state.runtime_error.id);}
 else if(selected==BOOT_AUTO_STOP_START){CHECK(!timer_running&&state.mode==P4_IDLE&&!state.runtime_error.id);}
 else CHECK(!timer_running&&state.mode==P4_FAULT&&state.runtime_error.id);
 boot_autostart();CHECK(master_starts==1&&command_sends==1);
}

static void production_start_admission_case(void){
 /* Boot, explicit unowned and exact owned START all enter the real master
  * lifecycle directly, irrespective of optional diagnostic history. */
 for(unsigned passed=0;passed<2;passed++)for(unsigned kind=0;kind<3;kind++){
  reset();state.shadow_passed=passed!=0;state.shadow_cycles=13501;
  state.shadow_error=p4_message(passed?P4_MSG_NONE:P4_MSG_CONTROL_COUNTER_JUMP);
  controller_epoch=state.controller_epoch=state.control.epoch=7;
  if(kind==0){boot_autostart_pending=true;boot_autostart();}
  else if(kind==1)CHECK(p4_runtime_command(P4_START,&(PipNcDiagnostic){0}));
  else{strcpy(owner_token,"current-owner");owner_until=(uint64_t)mock_now+2000000;state.owner_active=true;
   CHECK(p4_runtime_owned_command(owner_token,7,P4_START,&(PipNcDiagnostic){0}));}
  CHECK(state.mode==P4_STARTING&&command_sends==1&&last_queued.command==P4_START);
  CHECK(lifecycle.owned==(kind==2)&&lifecycle.automatic_service==(kind==0));
  CHECK(!task_calls&&!shadow_prepares&&!shadow_begins&&!state.shadow_active&&!master_starts);
  CHECK(state.shadow_passed==(passed!=0)&&state.shadow_cycles==13501);
  CHECK(state.shadow_error.id==(passed?P4_MSG_NONE:P4_MSG_CONTROL_COUNTER_JUMP));
  CHECK(!state.control.reference_mask&&!state.control.enable_mask&&!state.control.output.aux_mask&&!request_calls);
  boot_autostart();CHECK(command_sends==1&&!task_calls);
 }
}
static void production_start_cancel_case(void){
 /* Native ownership, epoch, STOP and fresh lifecycle intent remain admission
  * facts even when no diagnostic qualification precedes commissioning. */
 for(unsigned why=0;why<8;why++){
  reset();state.shadow_passed=false;controller_epoch=state.controller_epoch=state.control.epoch=7;
  strcpy(owner_token,"current-owner");owner_until=(uint64_t)mock_now+2000000;state.owner_active=true;
  CHECK(p4_runtime_owned_command(owner_token,7,P4_START,&(PipNcDiagnostic){0}));LifecycleCommand old=last_queued;
  if(why==0)stop_between_boot_check_and_reservation();
  if(why==1)runtime_fault(p4_message(P4_MSG_RUNTIME_BUS_FAULT));
  if(why==2){portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);}
  if(why==3)strcpy(owner_token,"replacement-owner");
  if(why==4)mock_now=(int64_t)owner_until;
  if(why==5){CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));atomic_store(&stop_requested,0);state.mode=P4_IDLE;
   CHECK(p4_runtime_command(P4_BENCH,&(PipNcDiagnostic){0}));}
  if(why==6)CHECK(p4_runtime_command(P4_MASTER_STOP,&(PipNcDiagnostic){0}));
  if(why==7){configure_controller();CHECK(!state.shadow_passed);}
  portENTER_CRITICAL(&state_lock);CHECK(!lifecycle_current_locked(old));portEXIT_CRITICAL(&state_lock);
  CHECK(!master_starts&&!shadow_prepares&&!shadow_begins&&!task_calls&&!state.shadow_active);
 }
 reset();state.shadow_passed=false;boot_queue_fail=true;CHECK(!p4_runtime_command(P4_START,&(PipNcDiagnostic){0}));
 CHECK(command_sends==1&&!lifecycle.message.revision&&state.mode==P4_IDLE&&!master_starts&&!task_calls);
}
static void production_start_worker_case(int selected){
 boot_fixture();scene=selected;
 state.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true};
 if(!setjmp(worker_exit))realtime_worker((void*)5);
 CHECK(master_starts==1&&master_cycles==2048&&!master_stops&&timer_running&&master_opened&&worker_ready_signals==1);
 CHECK(!shadow_prepares&&!shadow_begins&&!dispose_calls&&!task_calls&&!state.shadow_passed&&!state.shadow_active);
 CHECK(!attach_calls&&!owner_token[0]&&!controller.enable_mask&&!controller.home.reference_mask);
 CHECK(request_calls==(selected==DIRECT_BOOT_DI2_LOW?1:0));
 CHECK(state.core_events[0].pending&&state.core_events[0].requires_ack); /* Internal service runs under CORESTOP. */
 if(selected==DIRECT_BOOT_DI2_LOW){
  P4RuntimeSnapshot view;p4_runtime_snapshot(&view);CHECK(view.core_state==P4_CORE_STOP&&view.core_status_bits==(P4_CORE_STATUS_BOOT|P4_CORE_STATUS_DI2));
  CHECK(view.core_events[3].kind==P4_CORE_EVENT_DI2&&!view.core_events[3].requires_ack&&!view.core_events[3].recovering);
  CHECK(permission_off==1&&!drive_reset_calls&&state.master.digital_inputs==1);
 }
}

static void async_case(void){
    reset();state.mode=P4_BENCHMARK;state.benchmark_active=true;benchmark_task(NULL);
    CHECK(!state.benchmark_active&&state.benchmark_available&&state.mode==P4_IDLE);
    CHECK(!state.plan_benchmark_available&&state.plan_benchmark.error.id&&!benchmark_file_reads&&!plan_calls);
    reset();state.mode=P4_SHADOW;state.shadow_active=true;shadow_revision=1;
    lifecycle=(LifecycleAdmission){.message={.command=P4_RUN_SHADOW,.revision=1},.epoch=controller_epoch,.previous=P4_IDLE};
    shadow_prepare_task((void*)(uintptr_t)1);
    CHECK(dispose_calls==1&&!state.shadow_active&&state.mode==P4_IDLE&&task_calls==0);
    state.mode=P4_SHADOW;state.shadow_active=true;shadow_revision=2;(void)shadow_cleanup(2);CHECK(!state.shadow_active&&state.mode==P4_IDLE&&dispose_calls==2);
}
static void plan_benchmark_case(void){
    for(unsigned test=0;test<5;test++){
        reset();state.mode=P4_BENCHMARK;state.benchmark_active=true;benchmark_keep_mode=true;
        state.program_id=99;program.id=99;state.control.reference_mask=3;controller.home.reference_mask=3;
        machine.run_current_ma=4200;controller_config.counts_per_mm[0]=1280;
        P4Control before=controller;P4Program previous=program;uint64_t epoch=controller_epoch;
        benchmark_missing=test==1;benchmark_invalid=test==2;benchmark_stop_read=test==3;
        if(test==4)state.master.state=P4_MASTER_OPERATIONAL;
        benchmark_task(NULL);
        CHECK(state.benchmark_available&&state.benchmark.passed==1&&state.benchmark.checks==321&&!state.benchmark_active);
        CHECK(!memcmp(&before,&controller,sizeof(before))&&!memcmp(&previous,&program,sizeof(previous))&&state.control.reference_mask==3&&state.program_id==99&&controller_epoch==epoch);
        CHECK(!master_starts&&!request_calls&&!shadow_begins);
        if(test==0||test==2){
            CHECK(benchmark_file_reads==1&&plan_calls==1&&state.plan_benchmark_available&&state.plan_benchmark.ready==(test==0));
            CHECK(state.plan_benchmark.timing.total_us==250&&state.plan_benchmark.timing.clock_valid&&state.mode==P4_IDLE);
            if(test==2)CHECK(state.plan_benchmark.error.id==PIPNC_DIAG_SETTINGS_CALIBRATION);
        }else{
            CHECK(!state.plan_benchmark_available&&!plan_calls&&state.plan_benchmark.error.id);
            CHECK(benchmark_file_reads==(test==4?0U:1U));
            if(test==1)CHECK(state.plan_benchmark.error.id==PIPNC_DIAG_FILES_GCODE_MISSING);
            if(test==3)CHECK(state.mode==P4_STOPPING&&atomic_load(&stop_requested));
        }
    }
}
static void ordering_case(void){
    for(unsigned reverse=0;reverse<2;reverse++){
        reset();controller.configured=true;state.mode=P4_RUNNING;controller_epoch=7;preparation_generation=program_generation=1;state.program_id=program.id=77;
        strcpy(owner_token,"synthetic-owner");owner_until=2000000;static ProgramEventsState e;controller.events=&e;event_ack_pending=request_pending=true;
        event_ack_request=(P4ControlRequest){.mode=P4_CONTROL_EVENT_ACK,.sequence=reverse?12:11,.id=77,.epoch=7};
        pending_request=(P4ControlRequest){.mode=P4_CONTROL_PROGRAM,.sequence=reverse?11:12,.pause=true,.id=77,.epoch=7};program.handed_off=true;
        owner_commands();CHECK(request_calls==2&&received_sequence[0]==11&&received_sequence[1]==12);
        CHECK(received_pause[reverse?0:1]);CHECK(!request_pending&&!event_ack_pending);owner_commands();CHECK(request_calls==2);
    }
}
static void terminal_case(void){
    reset();static ProgramEventsState events;static struct P4Stream path;memset(&events,0,sizeof(events));memset(&path,0,sizeof(path));
    controller.events=&events;controller.stream=&path;events.finished=true;program.handed_off=true;controller.deadline_us=1234567;
    controller.mode=P4_CONTROL_PROGRAM;controller.finished=false;controller.stream_state.finished=false;terminal_program();CHECK(!request_calls&&!detach_calls&&program.handed_off);
    controller.mode=P4_CONTROL_HOLD;controller.finished=true;terminal_program();CHECK(!request_calls&&!detach_calls&&program.handed_off);
    controller.stream_state.finished=true;controller.stream_state.override_revision=2;controller.stream_state.override_applied_revision=1;
    terminal_program();CHECK(request_calls==1&&detach_calls==1&&!program.handed_off&&have_request&&!state.program_ready);
    CHECK(active_request.mode==P4_CONTROL_HOLD&&active_request.id==0&&active_request.deadline_us==1234567);
}
static void prepare_basis(void){
 state.control.configured=true;state.control.epoch=controller_epoch;state.control.sample_us=(uint64_t)mock_now;
 state.control.limits_revision=state.stored_limits_revision=1;
 state.master=(P4MasterSnapshot){.state=P4_MASTER_OPERATIONAL,.opened=true,.mapped=true,.link_up=true,.inputs_valid=true,.di_valid=true,.digital_inputs=3,.actuators_off=true,.outputs={P4_MASTER_ALIVE_MASK},
 .sample_time_us=(uint64_t)mock_now,.last_wkc=P4_MASTER_EXPECTED_WKC,.aggregate_al_state=8,.discovered_slaves=P4_MASTER_SLAVES};
}
static void terminal_facts_case(void){
    reset();static ProgramEventsState events;memset(&events,0,sizeof(events));events.finished=true;
    controller.epoch=controller_epoch=7;controller.events=&events;controller.mode=P4_CONTROL_HOLD;controller.finished=true;controller.home.reference_mask=7;controller.enable_mask=7;
    controller.raw_count[0]=128000;controller.raw_count[1]=0;controller.raw_count[2]=-50;for(unsigned a=0;a<3;a++)controller.output.control[a]=5;
    program.handed_off=true;controller.deadline_us=1234567;
    native_snapshot=(P4ControlSnapshot){.program_id=77,.program_finished=true,.program_source_line=88,.program_source_index=9,.program_piece_index=12,.program_boundary=10,.event_index=3,.program_elapsed_seconds=4.25,.program_total_seconds=4.3,.program_progress_mm=42.,.program_piece_progress_mm=.75};
    terminal_program();CHECK(terminal_result_valid&&terminal_result.program_id==77&&!program.handed_off);
    /* Completion facts survive detach; every live position/output/ref field
     * continues to come from the current native snapshot, never that result. */
    controller.raw_count[0]=128001;controller.raw_count[2]=-51;publish_control();
    CHECK(state.control.program_id==77&&state.control.program_finished&&state.control.program_phase==P4_PHASE_COMPLETE);
    CHECK(state.control.program_source_line==88&&state.control.program_source_index==9&&state.control.program_piece_index==12&&state.control.program_boundary==10&&state.control.event_index==3);
    CHECK(state.control.program_elapsed_seconds==4.25&&state.control.program_total_seconds==4.3&&state.control.program_progress_mm==42.&&state.control.program_piece_progress_mm==.75);
    CHECK(state.control.position_count[0]==128001&&state.control.position_count[1]==0&&state.control.position_count[2]==-51&&state.control.reference_mask==7&&state.control.output.control[2]==5);
    controller.fault=true;publish_control();CHECK(!state.control.program_id&&!state.control.program_finished&&state.control.fault);
    controller.fault=false;controller.epoch=8;publish_control();CHECK(!state.control.program_id);
    controller.epoch=7;native_snapshot.program_id=99;native_snapshot.program_active=true;publish_control();CHECK(state.control.program_id==99&&state.control.program_active&&!state.control.program_finished);
    runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));CHECK(!terminal_result_valid&&!state.control.reference_mask);
    reset();state.shadow_passed=false;strcpy(owner_token,"synthetic-owner");owner_until=2000000;controller_epoch=7;state.mode=P4_RUNNING;prepare_basis();state.control.reference_mask=7;terminal_result_valid=true;
    CHECK(p4_runtime_prepare_program(owner_token,"G1 X1","offline.nc",100.,&(PipNcDiagnostic){0}));CHECK(!terminal_result_valid&&created_argument&&state.program_preparing);
    program_prepare_task(created_argument);free(program_document);program_document=NULL;
}
static void compile_case(void){
    for(unsigned mode=0;mode<4;mode++){
        reset();state.mode=P4_RUNNING;state.program_preparing=true;state.program_id=10;program.id=10;controller_epoch=7;preparation_generation=program_preparation_generation=9;
        ProgramPreparation *input=calloc(1,sizeof(*input));CHECK(input);input->source=strdup("G1 X1");input->tools=&mock_json;input->id=11;input->generation=9;input->snapshot.epoch=7;
        prepare_cancels=mode==1;prepare_epoch_changes=mode==2;lock_cancels_prepare=mode==3;
        program_prepare_task(input);CHECK(!state.program_preparing);
        CHECK(state.program_id==(mode?10:11)&&program.id==(mode?10:11));CHECK(state.program_ready==!mode);
        free(program_document);program_document=NULL;
    }
}
static void claim_fixture(void){
    reset();state.mode=P4_RUNNING;controller.configured=true;controller_epoch=controller.epoch=7;
    program_generation=preparation_generation=1;state.program_id=program.id=77;
    strcpy(owner_token,"synthetic-owner");owner_until=2000000;
    static ProgramEventsState events;memset(&events,0,sizeof(events));program.events=&events;
    pending_request=(P4ControlRequest){.mode=P4_CONTROL_PROGRAM,.epoch=7,.id=77,.sequence=11};request_pending=true;
}
static void expired_vector_pop_case(void){
    reset();
    command_id=17;request_sequence=8;have_request=request_pending=true;
    touch_input_limited=true;touch_input_until_us=(uint64_t)mock_now;
    active_request=pending_request=(P4ControlRequest){.mode=P4_CONTROL_JOG,.axis=-1,.epoch=7,.id=17,.sequence=8,
        .jog_touch=true,.jog_velocity_mm_s={4.,-5.,0.},.deadline_us=(uint64_t)mock_now+220000};
    P4ControlRequest result;
    CHECK(take_request(&result)&&!request_pending&&!touch_input_limited);
    CHECK(result.mode==P4_CONTROL_JOG&&result.jog_touch&&result.id==18&&result.sequence==9);
    CHECK(!manual_request_driving(&result)&&!manual_request_driving(&active_request));

    active_request=pending_request=result;
    active_request.jog_velocity_mm_s[0]=4.;active_request.jog_velocity_mm_s[2]=-2.;
    pending_request=active_request;request_pending=true;
    touch_jog_until_us[0]=(uint64_t)mock_now;
    touch_jog_until_us[2]=(uint64_t)mock_now+30000;
    CHECK(take_request(&result)&&!request_pending&&result.id==19&&result.sequence==10);
    CHECK(!result.jog_velocity_mm_s[0]&&result.jog_velocity_mm_s[2]==-2.&&touch_jog_until_us[2]==(uint64_t)mock_now+30000);
}
static void program_claim_case(void){
    PipNcDiagnostic error={0};P4ControlRequest r;
    for(unsigned invalidation=0;invalidation<4;invalidation++){
        claim_fixture();CHECK(take_request(&r)&&program_claim.active&&!request_pending&&program_claim_current());
        CHECK(!p4_runtime_prepare_program(owner_token,"G1 X1","must-not-replace",100.,&error)&&!task_calls);
        portENTER_CRITICAL(&state_lock);
        if(invalidation==0)request_stop_locked();
        if(invalidation==1)new_controller_epoch_locked();
        if(invalidation==2)strcpy(owner_token,"replacement-owner");
        if(invalidation==3)owner_until=(uint64_t)mock_now;
        portEXIT_CRITICAL(&state_lock);
        CHECK(program_claim_current()==(invalidation>=2));CHECK(program_claim.active&&!attach_calls&&!request_calls);
        program_claim_finish(invalidation<2);CHECK(!program_claim.active&&!program.handed_off&&!controller.events&&abort_calls==(int)(invalidation<2));
    }
    claim_fixture();preparation_generation++;CHECK(!take_request(&r)&&!program_claim.active&&!request_pending&&!attach_calls&&!request_calls);
    claim_fixture();stop_during_program_attach=true;owner_commands();
    CHECK(attach_calls==1&&!request_calls&&!program_claim.active&&!program.handed_off&&!controller.events&&atomic_load(&stop_requested));
    claim_fixture();stop_during_program_request=true;owner_commands();
    CHECK(attach_calls==1&&request_calls==1&&!program_claim.active&&!program.handed_off&&!controller.events&&atomic_load(&stop_requested));
    claim_fixture();p4_runtime_release(owner_token);owner_commands();CHECK(attach_calls==1&&request_calls==1&&!program_claim.active&&program.handed_off&&controller.events);
}
static unsigned producer_scenario;
static void program_actor_hook(void){
    program_actor_delays++;CHECK(program_producer_active&&state.program_producer_active&&program.stream==&fake_stream&&!program.document&&program_document);
    if(producer_scenario==0){
        if(program_actor_delays==1){program.handed_off=true;state.program_ready=false;}
        if(program_actor_delays==2)CHECK(fake_stream.done&&program_producer_active); /* EOF prepared is not execution completion. */
        if(program_actor_delays==3){program.handed_off=false;program.ready=false;delay_hook=NULL;}
    }else if(producer_scenario==1){
        program.handed_off=true;CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));delay_hook=NULL;
    }else if(producer_scenario==5){
        const uint64_t id=state.program_id,epoch=controller_epoch;
        p4_runtime_cancel_program_preparation("foreign",epoch,id);
        p4_runtime_cancel_program_preparation(owner_token,epoch+1,id);
        p4_runtime_cancel_program_preparation(owner_token,epoch,id+1);
        CHECK(state.program_ready&&!fake_stream.cancelled);
        p4_runtime_cancel_program_preparation(owner_token,epoch,id);
        CHECK(!state.program_ready&&fake_stream.cancelled&&p4_runtime_owned(owner_token)&&!atomic_load(&stop_requested));
        delay_hook=NULL;
    }else{
        portENTER_CRITICAL(&state_lock);program_invalidate_locked();strcpy(owner_token,"new-owner");portEXIT_CRITICAL(&state_lock);delay_hook=NULL;
    }
}
static void program_producer_case(void){
    for(unsigned scenario=0;scenario<6;scenario++){
        reset();state.mode=P4_RUNNING;controller_epoch=7;prepare_basis();strcpy(owner_token,"synthetic-owner");owner_until=2000000;
        prepare_with_stream=true;producer_scenario=scenario;producer_failure=scenario==3;producer_stop_race=scenario==4;
        if(scenario<3||scenario==5)delay_hook=program_actor_hook;
        CHECK(p4_runtime_prepare_program(owner_token,"G1 X1","stream",100.,&(PipNcDiagnostic){0}));
        CHECK(created_argument&&created_function==program_prepare_task);
        created_function(created_argument);
        CHECK(!program_producer_active&&!state.program_producer_active&&fake_stream.cancelled&&fake_stream.done&&producer_calls>=(scenario==4?1U:2U)&&!state.program_preparing&&!program.document);
        if(scenario==0)CHECK(program_actor_delays==3&&!program.handed_off);
        if(scenario==1){
            CHECK(program.handed_off&&!controller.events&&atomic_load(&stop_requested));
            CHECK(!p4_runtime_prepare_program("new-owner","G1 X1","invalid",100.,&(PipNcDiagnostic){0}));
            runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));CHECK(!program.handed_off);
        }
        if(scenario==2)CHECK(!strcmp(owner_token,"new-owner")&&!state.program_ready);
        if(scenario==3)CHECK(!state.program_ready&&state.program_message.id==P4_MSG_STREAM_PREPARE&&state.program_message.child_id==P4_MSG_CONTROL_SOFT_LIMIT&&state.program_message.fields==(P4_MSG_PARAM_AXIS|P4_MSG_PARAM_SEQUENCE)&&state.program_message.axis==2&&state.program_message.sequence==7948&&!state.program_error.id&&!request_calls&&!attach_calls);
        if(scenario==4)CHECK(atomic_load(&stop_requested)&&!state.program_error.id&&!state.program_ready);
        free(program_document);program_document=NULL;
    }
}
static void override_mailbox_case(void){
    for(unsigned changed=0;changed<7;changed++){
        claim_fixture();prepare_basis();request_pending=false;program.handed_off=true;
        state.control.program_id=77;state.control.program_active=true;state.control.can_override=true;state.control.reference_mask=7;
        state.program_error=pipnc_diagnostic(PIPNC_DIAG_UNKNOWN);state.program_override_error=pipnc_diagnostic(PIPNC_DIAG_UNKNOWN);
        PipNcDiagnostic error={0};CHECK(!p4_runtime_override("wrong-owner",7,77,50.,&error)&&!override_calls);
        CHECK(!p4_runtime_override(owner_token,8,77,50.,&error)&&!p4_runtime_override(owner_token,7,78,50.,&error));
        CHECK(!p4_runtime_override(owner_token,7,77,0.,&error)&&!p4_runtime_override(owner_token,7,77,NAN,&error));
        CHECK(p4_runtime_override(owner_token,7,77,50.,&error)&&override_begin_pending&&!state.program_override_error.id);
        CHECK(p4_runtime_override(owner_token,7,77,75.,&error)&&override_begin_pending&&!override_calls);
        P4RuntimeSnapshot accepted;p4_runtime_snapshot(&accepted);
        CHECK(accepted.control.override_revision==2&&accepted.control.override_requested_percent==75.&&accepted.control.override_applied_revision==0);
        if(changed==1){portENTER_CRITICAL(&state_lock);request_stop_locked();portEXIT_CRITICAL(&state_lock);}
        if(changed==2){portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);}
        if(changed==3)owner_until=(uint64_t)mock_now;
        if(changed==4)strcpy(owner_token,"replacement-owner");
        if(changed==5)override_accept=false; /* M0/pose changes after the UI snapshot. */
        if(changed==6)state.core_events[0]=(P4CoreEvent){.kind=P4_CORE_EVENT_DI1,.pending=true};
        override_commands();
        CHECK(!override_begin_pending&&override_calls==((changed==0||changed==5)?1U:0U));
        CHECK(state.program_error.id==PIPNC_DIAG_UNKNOWN&&!request_calls&&!abort_calls);
        if(changed==0){
            CHECK(controller.stream_state.override_revision==2&&controller.stream_state.override_requested_percent==75.&&state.control.reference_mask==7);
            CHECK(p4_runtime_override(owner_token,7,77,60.,&error)&&override_revision==3&&state.control.override_revision==0);
            override_commands();CHECK(override_calls==2&&controller.stream_state.override_revision==3&&controller.stream_state.override_requested_percent==60.);
        }
        if(changed>=3)CHECK(!controller.stream_state.override_revision&&state.program_override_message.id==P4_MSG_RUNTIME_OVERRIDE_STALE&&state.control.reference_mask==7);
    }
}
static void context_preparation_case(void){
    for(unsigned failure=0;failure<5;failure++){
        reset();strcpy(owner_token,"synthetic-owner");owner_until=2000000;controller_epoch=7;state.mode=P4_RUNNING;prepare_basis();
        cJSON context={.valueint=42};PipNcDiagnostic error={0};
        context_oom=failure==1;task_create_fail=failure==2;
        if(failure==3)owner_until=(uint64_t)mock_now;
        bool accepted=p4_runtime_prepare_program_context(owner_token,"G1 X1","context.nc",100.,&context,&error);
        CHECK(accepted==(failure==0||failure==4));
        if(accepted){
            CHECK(context_live==1&&created_argument&&state.program_preparing);
            ProgramPreparation *input=created_argument;CHECK(input->compile_context!=&context&&input->compile_context->valueint==42);
            context.valueint=99;
            if(failure==4){PipNcDiagnostic stopped={0};CHECK(p4_runtime_command(P4_STOP,&stopped));}
            program_prepare_task(created_argument);CHECK(prepared_context_value==42&&!context_live&&!state.program_preparing);
            CHECK(state.program_ready==(failure==0));free(program_document);program_document=NULL;
        }else CHECK(!context_live&&!state.program_preparing);
    }
    reset();strcpy(owner_token,"synthetic-owner");owner_until=2000000;controller_epoch=7;state.mode=P4_RUNNING;prepare_basis();
    PipNcDiagnostic error={0};cJSON invalid={0};
    CHECK(!p4_runtime_prepare_program_context(owner_token,"G1 X1","invalid",100.,&invalid,&error)&&!context_copies);
    CHECK(p4_runtime_prepare_program(owner_token,"G1 X1","legacy-null",100.,&error));
    CHECK(((ProgramPreparation*)created_argument)->compile_context==NULL&&!context_copies);
    program_prepare_task(created_argument);CHECK(!prepared_context_value&&!context_live);free(program_document);program_document=NULL;
}
static void files_case(void){
    reset();PipNcDiagnostic error={0};for(unsigned mode=0;mode<5;mode++){
        state.mode=P4_IDLE;state.program_preparing=mode==0;state.shadow_active=mode==1;state.benchmark_active=mode==2;program.handed_off=mode==3;state.program_ready=mode==4;
        CHECK(!p4_runtime_files_begin(true,&error));CHECK(state.mode==P4_IDLE);
    }
    state.program_preparing=state.shadow_active=state.benchmark_active=program.handed_off=state.program_ready=false;
    CHECK(p4_runtime_files_begin(true,&error)&&state.mode==P4_IDLE&&state.files_saving);p4_runtime_files_end(true);CHECK(state.mode==P4_IDLE);
    state.mode=P4_RUNNING;CHECK(p4_runtime_files_begin(false,&error)&&state.mode==P4_RUNNING);p4_runtime_files_end(false);CHECK(state.mode==P4_RUNNING);
}
static void workspace_case(void){
    reset();controller.epoch=workspace_epoch=7;workspace_limits.revision=3;workspace_pending=true;state.workspace_pending=true;state.mode=P4_CONFIGURING;
    CHECK(apply_workspace(true)&&limit_calls==1&&controller.limits_revision==3&&!state.workspace_pending&&state.mode==P4_RUNNING);
    controller_config.min_count[0]=111;workspace_config.min_count[0]=999;
    P4ControlConfig before=controller_config;
    workspace_pending=true;controller.fault=true;state.mode=P4_CONFIGURING;CHECK(!apply_workspace(true)&&state.workspace_pending&&state.workspace_message.id==P4_MSG_RUNTIME_WORKSPACE_APPLY_CANCELLED&&!state.workspace_error.id);
    CHECK(!workspace_pending&&limit_calls==2&&controller.epoch==7&&workspace_epoch==7&&state.mode==P4_CONFIGURING);
    CHECK(!memcmp(&before,&controller_config,sizeof(before))&&controller.limits_revision==3);
    workspace_pending=true;state.mode=P4_CONFIGURING;CHECK(apply_workspace(false)&&state.workspace_pending&&state.mode==P4_IDLE);
}
static void workspace_no_pending_case(void){
    for(unsigned running=0;running<2;running++){
        reset();controller_epoch=controller.epoch=7;workspace_epoch=99;
        controller_config.min_count[0]=111;workspace_config.min_count[0]=999;
        controller.limits_revision=3;workspace_limits.revision=20;
        controller.fault=true;controller.enable_mask=controller.home.reference_mask=7;
        state.mode=P4_CONFIGURING;state.workspace_pending=true;state.workspace_error=pipnc_diagnostic(PIPNC_DIAG_UNKNOWN);
        P4ControlConfig before=controller_config;
        CHECK(!workspace_pending&&apply_workspace(running!=0));
        CHECK(!workspace_pending&&!limit_calls&&controller_epoch==7&&controller.epoch==7&&workspace_epoch==99);
        CHECK(!memcmp(&before,&controller_config,sizeof(before))&&controller.limits_revision==3);
        CHECK(controller.enable_mask==7&&controller.home.reference_mask==7&&controller.fault);
        CHECK(state.mode==P4_CONFIGURING&&state.workspace_pending&&state.workspace_error.id==PIPNC_DIAG_UNKNOWN);
    }
}

static void persistence_fixture(bool live){
    reset();PipNcDiagnostic error={0};CHECK(p4_test_machine_fixture(&machine,public_machine_fixture_path,(char[160]){0},160));
    CHECK(p4_machine_settings_serialize(&machine,public_machine_ini,sizeof(public_machine_ini),&error));
    CHECK(machine.motion_config_valid);disk_machine=machine;state.shadow_passed=true;
    state.mode=live?P4_RUNNING:P4_IDLE;state.control.sample_us=(uint64_t)mock_now;
    if(live){
        strcpy(owner_token,"synthetic-persistence-owner");owner_until=(uint64_t)mock_now+2000000;controller.epoch=controller_epoch=7;
        controller.configured=true;controller.mode=P4_CONTROL_HOLD;controller.enable_mask=controller.home.reference_mask=7;
        state.control=(P4ControlSnapshot){.epoch=7,.sample_us=(uint64_t)mock_now,.mode=P4_CONTROL_HOLD,.reference_mask=7,.enable_mask=7,.limits_revision=1};
        for(unsigned a=0;a<3;a++){state.control.output.control[a]=5;controller.output.control[a]=5;}
        state.control.configured=state.control.finished=true;
        state.master.state=P4_MASTER_OPERATIONAL;state.master.opened=state.master.mapped=state.master.inputs_valid=true;
        state.master.last_wkc=P4_MASTER_EXPECTED_WKC;state.master.aggregate_al_state=8;state.master.sample_time_us=(uint64_t)mock_now;
        state.master.outputs[0]=P4_MASTER_ALIVE_MASK;state.master.all_outputs_zero=state.master.actuators_off=false;
        for(unsigned a=0;a<3;a++)state.master.outputs[1+8*a+4]=5;
    }
}
static void nc_fixture(bool live,bool hold){
 persistence_fixture(live);bus_service.armed=true;controller_epoch=controller.epoch=state.controller_epoch=state.control.epoch=7;
 strcpy(owner_token,"synthetic-persistence-owner");owner_until=(uint64_t)mock_now+2000000;state.owner_active=true;
 state.control_configured=true;state.stored_limits_revision=1;state.control.finished=controller.finished=true;controller.configured=true;controller.sample_us=(uint64_t)mock_now;
 state.master.state=live?P4_MASTER_OPERATIONAL:P4_MASTER_STOPPED;state.master.opened=live;state.master.all_outputs_zero=!live&&!hold;state.master.actuators_off=!hold;state.master.outputs[0]=live?P4_MASTER_ALIVE_MASK:0;
 state.control.mode=controller.mode=hold?P4_CONTROL_HOLD:P4_CONTROL_STOP;
 state.control.reference_mask=controller.home.reference_mask=hold?7:0;state.control.enable_mask=controller.enable_mask=hold?7:0;
 for(unsigned a=0;a<3;a++){state.control.output.control[a]=controller.output.control[a]=hold?5:0;state.master.outputs[1+8*a+4]=hold?5:0;controller.raw_count[a]=12800+a;controller.origin_count[a]=100+a;}
 storage_save_success=true;
}
static void nc_save_case(void){
 for(unsigned mode=0;mode<3;mode++){
  nc_fixture(mode!=0,mode==2);P4MachineSettings expected=machine,next=machine;PipNcDiagnostic error={0};next.axis[0].max_speed=90.;
  const uint64_t epoch=controller_epoch;int64_t raw=controller.raw_count[0],origin=controller.origin_count[0];
  CHECK(p4_runtime_save_nc_config_checked(owner_token,epoch,&expected,&next,&error));
  CHECK(storage_machine_saves==1&&state.mode==P4_CONFIGURING&&nc_configuration.pending&&state.workspace_pending&&state.shadow_passed&&state.control_configured);
  CHECK(!nc_applies&&!caps_applies&&!master_starts&&!master_stops&&!master_configures&&!task_calls&&!command_sends);
  CHECK(apply_nc_configuration(mode!=0));CHECK(!nc_configuration.pending&&nc_applies==1&&caps_applies==1);
  CHECK(state.mode==(mode?P4_RUNNING:P4_IDLE)&&state.control_configured&&state.workspace_pending&&state.stored_limits_revision==2&&controller.limits_revision==0);
  CHECK(controller_epoch==epoch&&controller.epoch==epoch&&controller.raw_count[0]==raw&&controller.origin_count[0]==origin);
  CHECK(controller.home.reference_mask==(mode==2?7U:0U)&&controller.enable_mask==(mode==2?7U:0U)&&!strcmp(owner_token,"synthetic-persistence-owner"));
  CHECK(!master_starts&&!master_stops&&!master_configures&&!init_calls&&!task_calls&&!command_sends);
 }
 nc_fixture(true,true);P4MachineSettings expected=machine,next=machine;PipNcDiagnostic error={0};next.axis[0].mm_per_rev=20.;
 CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error)&&nc_configuration.pending&&!state.control_configured);
 CHECK(state.control.epoch==7&&state.controller_epoch==7);int64_t raw=controller.raw_count[0];
 CHECK(apply_nc_configuration(true));CHECK(controller_epoch==8&&controller.epoch==8&&!controller.home.reference_mask&&!controller.enable_mask&&!owner_token[0]);
 CHECK(controller.raw_count[0]==raw&&state.shadow_passed&&state.mode==P4_RUNNING&&!master_starts&&!master_stops&&!master_configures&&!task_calls&&!command_sends);
 nc_fixture(true,false);expected=machine;CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&expected,&error));
 CHECK(!storage_saves&&!nc_configuration.pending&&!nc_applies&&state.mode==P4_RUNNING);
 /* A stopped master's previous PHY failure remains diagnostic history. A
  * software-only NC update must neither erase it nor recommission the bus. */
 nc_fixture(false,false);state.master.fault=P4_MASTER_FAULT_LINK;expected=machine;next=machine;next.axis[0].max_speed=90.;
 CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error)&&apply_nc_configuration(false));
 CHECK(state.master.fault==P4_MASTER_FAULT_LINK&&state.master.state==P4_MASTER_STOPPED&&!state.master.opened&&state.mode==P4_IDLE);
 CHECK(nc_applies==1&&caps_applies==1&&!master_starts&&!master_stops&&!master_configures&&!task_calls&&!command_sends);
}
static void nc_stop_during_storage(void){CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));atomic_store(&stop_requested,false);}
static void nc_owner_during_storage(void){strcpy(owner_token,"replacement-owner");}
static void nc_epoch_during_storage(void){portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);}
static void nc_fault_during_storage(void){runtime_fault(p4_message(P4_MSG_RUNTIME_NC_CONFIGURATION_REJECTED));}
static void nc_renew_during_storage(void){
 CHECK(active_request.mode==P4_CONTROL_HOLD&&!active_request.id&&active_request.axis==-1&&active_request.sequence>11);
 CHECK(p4_runtime_control(owner_token,client_sequence+1,NULL,true,false,&(PipNcDiagnostic){0}));
 CHECK(request_pending&&pending_request.mode==P4_CONTROL_HOLD&&!pending_request.id);
 owner_commands();CHECK(!request_pending&&request_calls==1&&received_sequence[0]>11);
}
static void nc_sample_stale_during_storage(void){state.control.sample_us=(uint64_t)mock_now-10001;}
static void nc_stop_then_new_intent_during_storage(void){
 char token[33]={0};PipNcDiagnostic error={0};CHECK(state.nc_config_saving);
 CHECK(p4_runtime_command(P4_STOP,&error));runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));
 atomic_store(&stop_requested,false);state.mode=P4_IDLE; /* Completed STOP, before the old SD callback returns. */
 CHECK(!p4_runtime_acquire_checked("new-owner",controller_epoch,token,&error)&&!token[0]&&!owner_token[0]);
 const P4Command commands_after_stop[]={P4_START,P4_RUN_SHADOW,P4_RECOVER,P4_BENCH};
 for(unsigned a=0;a<4;a++)CHECK(!p4_runtime_command(commands_after_stop[a],&error));
 CHECK(!p4_runtime_begin_update(true)&&!atomic_load(&stop_requested)&&!master_starts&&!task_calls&&!command_sends);
}
static void nc_pending_stop_during_storage(void);
static void nc_save_race_case(void){
 for(unsigned why=0;why<4;why++){
  nc_fixture(true,true);P4MachineSettings expected=machine,next=machine;next.axis[0].max_speed=90.;PipNcDiagnostic error={0};
  void(*hooks[])(void)={nc_stop_during_storage,nc_owner_during_storage,nc_epoch_during_storage,nc_fault_during_storage};nc_storage_hook=hooks[why];
  P4StorageCommit commit;CHECK(p4_runtime_save_nc_config_checked_result("synthetic-persistence-owner",7,&expected,&next,&commit,&error)&&commit.committed);
  CHECK(storage_machine_saves==1&&machine.axis[0].max_speed==90.&&state.workspace_pending);
  if(why==1){CHECK(state.control_configured&&nc_configuration.pending&&!nc_configuration.detached);continue;}
  CHECK(!state.control_configured);CHECK(why==3?(!nc_configuration.pending&&reconfigure_pending):(nc_configuration.pending&&nc_configuration.detached&&!reconfigure_pending));
  CHECK(!error.id&&(why==3?state.workspace_message.id==P4_MSG_RUNTIME_NC_APPLY_CANCELLED:!state.workspace_message.id)&&!nc_applies&&!caps_applies&&!master_starts&&!master_stops&&!master_configures&&!command_sends&&!task_calls);
 }
 nc_fixture(true,true);P4MachineSettings expected=machine,next=machine;next.axis[0].max_speed=90.;PipNcDiagnostic error={0};storage_save_success=false;
 CHECK(!p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error)&&state.machine_config_valid&&state.shadow_passed&&!atomic_load(&stop_requested)&&state.mode==P4_RUNNING);
 CHECK(!nc_configuration.pending&&!nc_applies&&!caps_applies&&machine.axis[0].max_speed==expected.axis[0].max_speed);
 for(unsigned failure=0;failure<3;failure++){
  nc_fixture(true,true);expected=machine;next=machine;next.axis[0].max_speed=90.;CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error));
  if(failure==0)nc_apply_ok=false;if(failure==1)caps_apply_ok=false;if(failure==2)nc_apply_hook=nc_pending_stop_during_storage;
  if(failure==2){CHECK(apply_nc_configuration(true)&&atomic_load(&stop_requested)==STOP_NC&&!reconfigure_pending);CHECK(runtime_nc_stopped()&&!controller.enable_mask&&!controller.home.reference_mask);}
  else CHECK(!apply_nc_configuration(true)&&!state.control_configured&&reconfigure_pending&&state.workspace_pending&&!controller.enable_mask&&!controller.home.reference_mask);
  CHECK(!master_starts&&!master_stops&&!master_configures&&!task_calls&&!command_sends);
 }
 /* Real broker heartbeats after terminal ABS/HOME/VEL0 renew the confirmed
  * HOLD, not the retired goal. An already queued same-goal heartbeat is safe. */
 for(unsigned kind=0;kind<3;kind++){
  nc_fixture(true,true);expected=machine;next=machine;next.axis[0].max_speed=90.;
  state.control.command_id=42;have_request=true;
  request_sequence=11;
  active_request=(P4ControlRequest){.epoch=7,.id=42,.sequence=10,.mode=kind==0?P4_CONTROL_ABSOLUTE:kind==1?P4_CONTROL_HOME:P4_CONTROL_VELOCITY,.axis=kind==1?-1:0,.target_count=12800,.speed_mm_s=10.,.acceleration=20.,.deceleration=20.};
  pending_request=active_request;pending_request.sequence=11;request_pending=true;nc_storage_hook=nc_renew_during_storage;
  CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error)&&apply_nc_configuration(true));
  CHECK(state.mode==P4_RUNNING&&controller.home.reference_mask==7&&!atomic_load(&stop_requested)&&!master_starts&&!master_stops);
 }
 nc_fixture(true,true);expected=machine;next=machine;next.axis[0].max_speed=90.;nc_storage_hook=nc_sample_stale_during_storage;
 CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error)&&atomic_load(&stop_requested));
 CHECK(nc_configuration.pending&&nc_configuration.detached&&!reconfigure_pending&&!state.control_configured&&!state.workspace_message.id);
 nc_fixture(true,true);expected=machine;next=machine;next.axis[0].max_speed=90.;nc_storage_hook=nc_stop_then_new_intent_during_storage;
 CHECK(p4_runtime_save_nc_config_checked("synthetic-persistence-owner",7,&expected,&next,&error));
 CHECK(!state.nc_config_saving&&!owner_token[0]&&nc_configuration.pending&&nc_configuration.detached&&!reconfigure_pending&&!state.control_configured);
 CHECK(master_stops==1&&!master_starts&&!task_calls&&!command_sends&&!state.workspace_message.id);
 CHECK(!p4_runtime_acquire_checked("after-write-before-apply",controller_epoch,(char[33]){0},&error)&&!owner_token[0]);
 const P4Command pending_commands[]={P4_START,P4_RUN_SHADOW,P4_RECOVER,P4_BENCH};
 for(unsigned a=0;a<4;a++)CHECK(!p4_runtime_command(pending_commands[a],&error));
 CHECK(!master_starts&&!task_calls&&!command_sends&&!atomic_load(&stop_requested));
}
static void nc_save_guard_case(void){
 for(unsigned bad=0;bad<14;bad++){
  nc_fixture(true,true);P4MachineSettings expected=machine,next=machine;next.axis[0].max_speed=90.;PipNcDiagnostic error={0};
  if(bad==0)owner_until=(uint64_t)mock_now;if(bad==1)controller_epoch=8;if(bad==2)state.master.fault=P4_MASTER_FAULT_WKC;
  if(bad==3)state.control.output.aux_mask=1;if(bad==4)state.control.output.velocity[0]=1;if(bad==5)state.control.planned_velocity[0]=1.;
  if(bad==6)state.program_ready=true;if(bad==7){request_pending=true;pending_request.mode=P4_CONTROL_VELOCITY;}
  if(bad==8)state.control.sample_us=(uint64_t)mock_now-10001;if(bad==9)expected.axis[1].max_speed=80.;
  if(bad==10)next.run_current_ma=4000;if(bad==11)next.workspace.z_guard=!next.workspace.z_guard;
  if(bad>=12){have_request=request_pending=true;state.control.command_id=42;
   active_request=(P4ControlRequest){.epoch=7,.id=42,.mode=P4_CONTROL_ABSOLUTE,.axis=0,.target_count=12800};pending_request=active_request;
   if(bad==12)pending_request.id=43;else pending_request.target_count++;
  }
  CHECK(!p4_runtime_save_nc_config_checked("synthetic-persistence-owner",7,&expected,&next,&error));
  CHECK(!storage_saves&&!nc_applies&&!caps_applies&&!master_starts&&!master_stops&&!master_configures&&!nc_configuration.pending);
 }
}
static void nc_release_during_storage(void){p4_runtime_release("synthetic-persistence-owner");}
static void nc_pending_stop_during_storage(void){CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));}
static void nc_finish_detached_off(void){
 CHECK(atomic_exchange(&stop_requested,0)==STOP_NC);CHECK(runtime_nc_stopped());
 master_opened=true;p4_master_cycle();publish_master();publish_control();
 CHECK(state.master.outputs[0]==P4_MASTER_ALIVE_MASK&&!state.control.enable_mask&&!state.control.reference_mask);
 CHECK(apply_nc_configuration(true)&&!nc_configuration.pending&&!reconfigure_pending&&state.mode==P4_RUNNING);
 CHECK(!controller.enable_mask&&!controller.home.reference_mask&&!owner_token[0]&&!master_stops&&!master_starts);
}
static void nc_detached_case(void){
 for(unsigned geometry=0;geometry<2;geometry++)for(unsigned stop=0;stop<2;stop++){
  nc_fixture(true,true);P4MachineSettings expected=machine,next=machine;PipNcDiagnostic error={0};
  if(geometry)next.axis[0].mm_per_rev=20.;else next.axis[0].max_speed=90.;
  nc_storage_hook=stop?nc_pending_stop_during_storage:nc_release_during_storage;P4StorageCommit commit;
  CHECK(p4_runtime_save_nc_config_checked_result(owner_token,7,&expected,&next,&commit,&error)&&commit.committed&&!error.id);
  if(!stop){
   CHECK(nc_configuration.pending&&!nc_configuration.detached&&!atomic_load(&stop_requested));
   CHECK(apply_nc_configuration(true)&&nc_applies==1&&caps_applies==1&&!master_stops);
   CHECK(controller_epoch==(geometry?8U:7U)&&controller.home.reference_mask==(geometry?0U:7U));
   continue;
  }
  CHECK(nc_configuration.pending&&nc_configuration.detached&&!nc_configuration.preserve_reference&&atomic_load(&stop_requested)==STOP_NC);
  CHECK(!nc_applies&&!caps_applies&&state.master.state==P4_MASTER_OPERATIONAL&&state.master.outputs[0]==1&&!master_stops);
  CHECK(apply_nc_configuration(true)&&nc_configuration.pending&&!nc_applies); /* OFF is not confirmed yet. */
  nc_finish_detached_off();CHECK(controller_epoch==8&&controller.epoch==8&&nc_applies==1&&caps_applies==1&&state.shadow_passed);
  CHECK(machine.axis[0].max_speed==(geometry?expected.axis[0].max_speed:90.)&&machine.axis[0].mm_per_rev==(geometry?20.:expected.axis[0].mm_per_rev));
  publish_control();char token[33];CHECK(p4_runtime_acquire_checked("new",8,token,&error));
  P4MachineSettings same=machine;CHECK(p4_runtime_save_nc_config_checked_result(token,8,&same,&same,&commit,&error)&&!commit.committed&&!nc_configuration.pending);
 }
 /* The accepted same-frame save remains valid after the browser leaves. */
 nc_fixture(true,true);P4MachineSettings expected=machine,next=machine;next.axis[0].max_speed=90.;PipNcDiagnostic error={0};
 CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error)&&nc_configuration.pending);
 p4_runtime_release(owner_token);CHECK(apply_nc_configuration(true)&&!nc_configuration.pending&&!atomic_load(&stop_requested));
 CHECK(nc_applies==1&&caps_applies==1&&controller.home.reference_mask==7);
 /* Explicitly closing the bus can leave an old HOLD process input. Do
  * not lie about its freshness or weaken actual_off; use the existing closed
  * initializer, with no START/SDO/output restoration. */
 nc_fixture(true,true);expected=machine;next=machine;next.axis[0].max_speed=90.;
 CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error));
 CHECK(p4_runtime_command(P4_MASTER_STOP,&error));atomic_store(&stop_requested,0);
 runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));state.mode=P4_IDLE;
 nc_configuration.detached=true;nc_configuration.preserve_reference=false;
 CHECK(apply_nc_configuration(false)&&!nc_configuration.pending&&reconfigure_pending&&!nc_applies&&!caps_applies);
 reconfigure_controller_pending();CHECK(!reconfigure_pending&&state.mode==P4_IDLE&&!state.shadow_passed&&!controller.enable_mask&&!controller.home.reference_mask);
 CHECK(master_stops==1&&!master_starts&&master_configures==1&&!bus_service.armed);
 /* An old certificate cannot overwrite a later stored revision. */
 nc_fixture(true,true);expected=machine;next=machine;next.axis[0].max_speed=90.;
 CHECK(p4_runtime_save_nc_config_checked(owner_token,7,&expected,&next,&error));state.stored_limits_revision++;
 P4Control before=controller;CHECK(apply_nc_configuration(true)&&!nc_configuration.pending&&!nc_applies&&!caps_applies&&!memcmp(&before,&controller,sizeof(before))&&!master_stops);
}
static P4MachineSettings workspace_candidate(void){
    P4MachineSettings out=machine;out.position[0].present=true;out.position[0].present_keys=7;
    const double point[3]={20.,30.,40.};for(unsigned a=0;a<3;a++){out.position[0].requested_mm[a]=point[a];out.workspace.selected[a]=1;}
    out.workspace.present=true;out.workspace.present_keys=(UINT32_C(1)<<11)-1;
    PipNcDiagnostic error={0};CHECK(p4_machine_settings_rederive(&out,&error));return out;
}
static void failed_save_case(void){
    persistence_fixture(false);P4MachineSettings before=machine;PipNcDiagnostic error={0};
    CHECK(!p4_runtime_save_machine(public_machine_ini,strlen(public_machine_ini),&error));
    CHECK(storage_saves==1&&!files_depth&&!lock_depth&&error.id==PIPNC_DIAG_STORAGE_WRITE_READBACK);
    CHECK(error.resource==PIPNC_RESOURCE_MACHINE&&error.payload==PIPNC_PAYLOAD_IO&&error.stage==PIPNC_STAGE_WRITE&&error.data.io.result==-1&&error.data.io.error==EIO&&error.data.io.position==16&&error.data.io.got==16&&error.data.io.want==32);
    CHECK(state.mode==P4_IDLE&&state.machine_config_valid&&state.shadow_passed&&!state.machine_error.id);
    CHECK(!memcmp(&machine,&before,sizeof(machine))&&!reconfigure_pending&&!atomic_load(&stop_requested));
    CHECK(!command_sends&&!master_starts&&!init_calls);
}
static void recovery_persistence_case(bool success){
    for(unsigned restore=0;restore<2;restore++){
        persistence_fixture(false);P4MachineSettings before=machine;PipNcDiagnostic error={0};
        disk_machine.run_current_ma=4000;CHECK(p4_machine_settings_rederive(&disk_machine,&error));
        storage_recover_success=success;CHECK(p4_runtime_recover_machine(restore!=0,&error)==success);
        CHECK(storage_recovers==1&&!files_depth&&!lock_depth&&last_restore==(restore!=0));
        CHECK(state.shadow_passed==!success&&!command_sends&&!master_starts&&!init_calls&&!controller.enable_mask);
        for(unsigned a=0;a<3;a++)CHECK(!controller.output.control[a]&&!controller.output.velocity[a]);
        if(success){
            CHECK(state.machine_config_valid&&state.mode==P4_CONFIGURING&&reconfigure_pending&&!state.machine_error.id);
            CHECK(machine.run_current_ma==4000&&!atomic_load(&stop_requested));
        }else{
            CHECK(state.machine_config_valid&&state.mode==P4_IDLE&&!reconfigure_pending&&!state.machine_error.id);
            CHECK(!memcmp(&machine,&before,sizeof(machine))&&!atomic_load(&stop_requested));
        }
        if(success)CHECK(!p4_runtime_command(P4_START,&error)&&!command_sends);CHECK(!master_starts);
    }
}
static void failed_workspace_case(void){
    persistence_fixture(true);P4MachineSettings before=machine,next=workspace_candidate();PipNcDiagnostic error={0};
    const P4ControlSnapshot control=state.control;const uint64_t revision=state.stored_limits_revision;
    P4StorageCommit commit;CHECK(!p4_runtime_save_workspace_checked_result(owner_token,&next,&before,&commit,&error));
    CHECK(storage_saves==1&&storage_pos_saves==1&&!storage_machine_saves&&!files_depth&&!lock_depth&&!commit.committed);
    CHECK(state.machine_config_valid&&state.shadow_passed&&state.mode==P4_RUNNING&&!atomic_load(&stop_requested));
    CHECK(!memcmp(&machine,&before,sizeof(machine))&&!workspace_pending&&!state.workspace_pending&&!reconfigure_pending);
    CHECK(!memcmp(&control,&state.control,sizeof(control))&&state.stored_limits_revision==revision);
    CHECK(!master_starts&&!master_stops&&!command_sends&&!init_calls&&!state.files_saving);
}
static void saved_workspace_case(void){
 for(unsigned passed=0;passed<2;passed++){
    persistence_fixture(true);state.shadow_passed=passed!=0;P4MachineSettings next=workspace_candidate();PipNcDiagnostic error={0};storage_save_success=true;
    CHECK(p4_runtime_save_workspace(owner_token,&next,&error));
    CHECK(storage_saves==1&&!files_depth&&!lock_depth&&state.mode==P4_CONFIGURING&&workspace_pending&&state.workspace_pending);
    CHECK(storage_pos_saves==1&&!storage_machine_saves);
    CHECK(state.machine_config_valid&&state.shadow_passed==(passed!=0)&&!atomic_load(&stop_requested)&&state.stored_limits_revision==2);
    CHECK(controller.enable_mask==7&&controller.home.reference_mask==7&&!command_sends&&!master_starts&&!request_calls);
    CHECK(machine.workspace.offset_count[0]==20*1280&&machine.workspace.offset_count[1]==30*1280&&machine.workspace.offset_count[2]==40*1280);
    CHECK(apply_workspace(true)&&state.mode==P4_RUNNING&&!state.workspace_pending&&controller.limits_revision==2);
    CHECK(controller.enable_mask==7&&controller.home.reference_mask==7&&!atomic_load(&stop_requested));
    for(unsigned a=0;a<3;a++)CHECK(controller.output.control[a]==5&&!controller.output.velocity[a]);
    CHECK(!task_calls&&!shadow_prepares&&!shadow_begins);
 }
}
static void workspace_cas_case(void){
    persistence_fixture(true);P4MachineSettings observed=machine,candidate=workspace_candidate();PipNcDiagnostic error={0};
    /* Another accepted POS update changes current state before this command's
     * atomic admission. The stale copy may not erase that intervening edit. */
    machine.position[1].present=true;machine.position[1].present_keys=7;
    for(unsigned a=0;a<3;a++)machine.position[1].requested_mm[a]=50.;
    CHECK(p4_machine_settings_rederive(&machine,&error));
    CHECK(!p4_runtime_save_workspace_checked(owner_token,&candidate,&observed,&error));
    CHECK(storage_saves==0&&state.mode==P4_RUNNING&&!workspace_pending);
    CHECK(machine.position[1].present&&machine.position[1].count[0]==50*1280);
    observed=machine;candidate=workspace_candidate();storage_save_success=true;
    CHECK(p4_runtime_save_workspace_checked(owner_token,&candidate,&observed,&error));
    CHECK(storage_saves==1&&workspace_pending&&state.mode==P4_CONFIGURING);
    CHECK(storage_pos_saves==1&&!storage_machine_saves);
}
static void persistence_admission_case(void){
    persistence_fixture(true);PipNcDiagnostic error={0};
    CHECK(!p4_runtime_save_machine(public_machine_ini,strlen(public_machine_ini),&error));
    CHECK(!p4_runtime_recover_machine(true,&error)&&!storage_saves&&!storage_recovers);
    CHECK(state.machine_config_valid&&state.shadow_passed&&!atomic_load(&stop_requested)&&state.mode==P4_RUNNING);
    for(unsigned kind=0;kind<6;kind++){
        persistence_fixture(true);P4MachineSettings next=workspace_candidate();const char *token=owner_token;
        if(kind==0)token="wrong-owner";
        if(kind==1)owner_until=0;
        if(kind==2)state.control.sample_us=(uint64_t)mock_now-10001;
        if(kind==3)state.control.reference_mask=3;
        if(kind==4)state.control.output.aux_mask=1;
        if(kind==5)state.program_ready=true;
        CHECK(!p4_runtime_save_workspace(token,&next,&error)&&!storage_saves&&!storage_recovers);
        CHECK(state.machine_config_valid&&state.shadow_passed&&!atomic_load(&stop_requested)&&state.mode==P4_RUNNING&&!workspace_pending);
    }
}

static void stale_shadow_start_case(void){
    reset();scene=STALE_SHADOW_START;state.mode=P4_STOPPING;state.shadow_active=true;shadow_revision=1;atomic_store(&stop_requested,true);
    /* CPU0 finished preparation and checked its state before STOP, but publishes
     * the old queue entry only AFTER CPU1 completed STOP and reset the queue. */
    if(!setjmp(worker_exit))realtime_worker(NULL);
    CHECK(master_stops==1&&permission_off==1&&!master_starts&&!shadow_begins&&!timer_running);
    CHECK(shadow_aborts==1&&shadow_abort_reason.id&&shadow_abort_reason.id==P4_MSG_RUNTIME_OPERATOR_STOP);
    CHECK(!task_calls&&shadow_detached_revision==1&&state.shadow_active&&!state.shadow_passed);
    CHECK(shadow_cleanup(1));
    CHECK(dispose_calls==1&&!state.shadow_active&&state.mode==P4_IDLE&&!controller.enable_mask&&!controller.home.reference_mask);
}
static void valid_shadow_start_case(void){
    reset();scene=VALID_SHADOW_START;state.mode=P4_SHADOW;state.shadow_active=true;
    if(!setjmp(worker_exit))realtime_worker(NULL);
    CHECK(master_starts==1&&shadow_begins==1&&master_stops==1&&permission_off==1&&!timer_running);
    CHECK(!shadow_aborts&&state.shadow_passed&&state.shadow_active&&!task_calls&&shadow_detached_revision==1);
    CHECK(shadow.status.control[0]==1&&shadow.status.velocity[0]==100&&!controller.enable_mask&&!controller.home.reference_mask);
    CHECK(shadow_cleanup(shadow_revision));CHECK(!state.shadow_active&&state.mode==P4_IDLE);
}
static void lifecycle_worker_race_case(int selected){
    reset();scene=selected;
    if(!setjmp(worker_exit))realtime_worker(NULL);
    CHECK(!state.runtime_error.id&&!controller.enable_mask&&!controller.home.reference_mask);
    if(selected==LATE_START_NEW)CHECK(master_starts==1&&init_calls==2&&state.mode==P4_RUNNING&&timer_running);
    if(selected==EXPIRED_START||selected==OLD_EPOCH_START||selected==OLD_OWNER_START)CHECK(!master_starts&&init_calls==1&&state.mode==P4_IDLE&&!timer_running&&!abort_calls);
    if(selected==EXPIRE_DURING_START)CHECK(master_starts==1&&init_calls==1&&state.mode==P4_IDLE&&!timer_running&&master_stops==1);
    if(selected==STOP_DURING_START)CHECK(master_starts==1&&init_calls==1&&state.mode==P4_IDLE&&!timer_running&&master_stops==2&&!atomic_load(&stop_requested));
    if(selected==STALE_SHADOW_NEW){
        CHECK(master_starts==1&&shadow_begins==1&&!shadow_aborts&&state.shadow_passed&&state.shadow_active);
        CHECK(!task_calls&&shadow_detached_revision==2);
        CHECK(shadow_cleanup(2));CHECK(!state.shadow_active&&state.mode==P4_IDLE&&dispose_calls==1);
    }
}
static unsigned actor_scenario,shadow_actor_delays;
static void shadow_actor_hook(void){
    shadow_actor_delays++;CHECK(shadow_producer_active&&state.shadow_active);
    if(actor_scenario==2){
        CHECK(shadow_worker_revision==1&&shadow.status.active);
        if(shadow_actor_delays==1){CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));CHECK(!shadow_detached_revision);return;}
        CHECK(shadow_actor_delays==2&&fake_stream.done&&!dispose_calls);p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));shadow_retire(1);
        runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));state.mode=P4_IDLE;atomic_store(&stop_requested,false);delay_hook=NULL;
    }else{
        delay_hook=NULL;
        CHECK(!shadow_worker_revision);CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));
        state.mode=P4_IDLE;atomic_store(&stop_requested,false); /* STOP finished before late queue consumption. */
    }
}
static void shadow_revision_case(void){
    reset();state.mode=P4_SHADOW;state.shadow_active=true;shadow_revision=2;shadow_preparing=true;shadow.status.cycles=42;
    lifecycle=(LifecycleAdmission){.message={.command=P4_RUN_SHADOW,.revision=2},.epoch=controller_epoch,.previous=P4_IDLE};
    shadow_prepare_task((void*)(uintptr_t)1);CHECK(!shadow_cleanup(1));
    CHECK(!dispose_calls&&!shadow_prepares&&!shadow_aborts&&!command_sends&&shadow.status.cycles==42);
    CHECK(state.mode==P4_SHADOW&&state.shadow_active&&shadow_revision==2&&shadow_preparing&&lifecycle.message.revision==2);
    reset();state.mode=P4_SHADOW;state.shadow_active=true;shadow_revision=1;stop_during_shadow_dispose=true;
    CHECK(shadow_cleanup(1));
    CHECK(dispose_calls==1&&!state.shadow_active&&!shadow_revision&&state.mode==P4_IDLE&&!shadow_aborts);
    for(unsigned race=0;race<4;race++){
        reset();state.control_configured=true;PipNcDiagnostic error={0};
        CHECK(p4_runtime_command(P4_RUN_SHADOW,&error)&&created_function==shadow_prepare_task&&(uintptr_t)created_argument==1);
        prepare_shadow_success=true;shadow_publication_race=race;actor_scenario=race;shadow_actor_delays=0;producer_failure=race==3;
        if(race==0||race==2)delay_hook=shadow_actor_hook;
        created_function(created_argument);
        CHECK(shadow_prepares==1&&command_sends==1&&!shadow_preparing&&last_queued.revision==1);
        CHECK(!state.shadow_active&&!shadow_producer_active&&!shadow_revision&&dispose_calls==1&&state.mode==P4_IDLE);
        CHECK(task_calls==1); /* The original CPU0 actor, no CPU1 cleanup allocation. */
        CHECK(fake_stream.cancelled&&fake_stream.done&&producer_calls>=(race==1?1U:2U));
        if(race==2)CHECK(shadow_actor_delays>=2);
        if(race==3)CHECK(state.shadow_error.id==P4_MSG_RUNTIME_SHADOW_PLANNING);
        CHECK(p4_runtime_command(P4_START,&error)&&state.mode==P4_STARTING);
        CHECK(!shadow_cleanup(1)&&dispose_calls==1&&state.mode==P4_STARTING);
    }
}

static void worker_case(int selected){
    reset();scene=selected;bus_service.armed=false;
    if(selected==RECOVER_RESTART)bus_service.armed=false;
    if(selected==OWNER_EXPIRY){strcpy(owner_token,"owner");owner_until=1;}
    if(selected==SHADOW_BUDGET||selected==SHADOW_FAIL_BUDGET||selected==SHADOW_BEGIN_FAIL){state.mode=P4_SHADOW;state.shadow_active=true;}
    if(!setjmp(worker_exit))realtime_worker(NULL);
    if(selected==START_FAIL)CHECK(master_stops==1&&permission_off==1&&abort_calls==1&&state.mode==P4_FAULT&&!timer_running&&state.runtime_error.id==P4_MSG_MASTER_COMMISSION_LINK&&!state.master.fault_reason.id);
    if(selected==MISSED_TICK)CHECK(master_stops==1&&permission_off==1&&state.mode==P4_FAULT&&!timer_running&&state.runtime_error.id==P4_MSG_RUNTIME_TIMER_MISSED);
    if(selected==OWNER_EXPIRY)CHECK(master_stops==0&&!permission_off&&state.mode==P4_RUNNING&&timer_running&&!owner_token[0]&&have_request&&!request_pending&&!event_ack_pending);
    if(selected==PUBLICATION_COST)CHECK(master_stops==1&&permission_off==1&&state.mode==P4_FAULT&&!timer_running);
}
static void fault_persistence_case(void){
    reset();runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));CHECK(!state.runtime_error.id&&state.mode==P4_IDLE&&!controller.fault);
    P4Message original={.id=P4_MSG_MASTER_COE_READBACK,.child_id=P4_MSG_MASTER_WKC,
        .fields=P4_MSG_PARAM_AXIS|P4_MSG_PARAM_SLAVE|P4_MSG_PARAM_INDEX|P4_MSG_PARAM_SUBINDEX|P4_MSG_PARAM_SEQUENCE|P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED,
        .axis=2,.slave=6,.index=0x8010,.subindex=3,.sequence=UINT64_MAX,.actual=-1,.expected=12};
    runtime_fault(original);CHECK(state.mode==P4_FAULT&&!memcmp(&state.runtime_error,&original,sizeof(original)));
    runtime_fault(p4_message(P4_MSG_RUNTIME_CONTROLLER_FAULT));runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));
    CHECK(state.mode==P4_FAULT&&!memcmp(&state.runtime_error,&original,sizeof(original)));
    state.mode=P4_IDLE;runtime_stopped(p4_message(P4_MSG_RUNTIME_RECOVER));CHECK(!memcmp(&state.runtime_error,&original,sizeof(original)));
    runtime_fault(p4_message(P4_MSG_RUNTIME_MASTER_OUTPUT_STAGE));CHECK(state.runtime_error.id==P4_MSG_RUNTIME_MASTER_OUTPUT_STAGE);
    state.mode=P4_RUNNING;runtime_fault(p4_message(P4_MSG_NONE));CHECK(state.runtime_error.id==P4_MSG_RUNTIME_FAULT);
    state.mode=P4_RUNNING;runtime_fault(original);P4RuntimeSnapshot copy;p4_runtime_snapshot(&copy);
    CHECK(!memcmp(&copy.runtime_error,&original,sizeof(original)));
}
static void diagnostic_case(int selected){
    worker_case(selected);P4CycleTiming timing=state.timing;
    P4ControlOverrun overrun=state.control_overrun;
    CHECK((overrun.at_us!=0)==(selected==CONTROL_BUDGET));
    if(selected==TIMING_SUCCESS){
        CHECK(timer_running&&state.mode==P4_RUNNING&&!state.runtime_error.id&&!controller.fault);
        CHECK(timing.bus_last_us==200&&timing.control_last_us==300&&timing.publication_last_us==40&&timing.total_last_us==540);
    }else{
        CHECK(state.mode==P4_FAULT&&!timer_running&&state.runtime_error.id);
        if(selected==CONTROL_FAIL)CHECK(state.runtime_error.id==P4_MSG_CONTROL_FOLLOWING_ERROR&&timing.bus_last_us==200&&timing.control_last_us==300&&timing.total_last_us==500&&!timing.publication_last_us);
        if(selected==CONTROL_BUDGET){
            CHECK(state.runtime_error.id==P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS&&!controller.fault);
            CHECK(timing.control_last_us==808&&timing.total_last_us==1008&&!timing.publication_last_us);
            CHECK(overrun.elapsed_us==1001&&overrun.bus_us==200&&overrun.prefix_us==40&&overrun.control_step_us==741&&overrun.postbus_other_us==20);
            CHECK(overrun.control_mode==P4_CONTROL_PROGRAM&&overrun.program_id==42&&overrun.program_source_line==17&&overrun.program_source_index==14);
            CHECK(overrun.program_curve_kind==3);
            CHECK(!controller.stream&&!controller.events&&controller.mode==P4_CONTROL_STOP);
            CHECK(master_stops==1&&permission_off==1&&!timer_running);
        }
        if(selected==CONTROL_FAIL_BUDGET)CHECK(state.runtime_error.id==P4_MSG_CONTROL_FOLLOWING_ERROR&&timing.total_last_us==1001);
        if(selected==SHADOW_FAIL_BUDGET)CHECK(state.runtime_error.id==P4_MSG_CONTROL_COUNTER_JUMP&&timing.total_last_us==1018);
        if(selected==PUBLICATION_COST)CHECK(state.runtime_error.id==P4_MSG_RUNTIME_PUBLICATION_EXCEEDED_1MS&&!controller.fault&&timing.bus_last_us==200&&timing.control_last_us==300&&timing.publication_last_us==1001&&timing.total_last_us==1501);
        if(selected==TIMING_LOCK_COST)CHECK(state.runtime_error.id==P4_MSG_RUNTIME_PUBLICATION_EXCEEDED_1MS&&!controller.fault&&timing.bus_last_us==200&&timing.control_last_us==300&&!timing.publication_last_us&&timing.total_last_us==1001&&!lock_exit_countdown);
        if(selected==BUS_FAIL)CHECK(state.runtime_error.id==P4_MSG_MASTER_WKC&&timing.bus_last_us==200&&!timing.control_last_us&&!timing.publication_last_us&&timing.total_last_us==200);
        if(selected==REINIT_FAIL)CHECK(state.runtime_error.id==P4_MSG_RUNTIME_CONTROLLER_RESTART);
        if(selected==SHADOW_BEGIN_FAIL)CHECK(state.runtime_error.id==P4_MSG_RUNTIME_SHADOW_START);
        if(selected==SHADOW_BUDGET){
            CHECK(state.runtime_error.id==P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS&&!controller.fault&&!state.shadow_passed&&state.shadow_cycles==1&&state.shadow_max_us==1018);
            CHECK(timing.bus_last_us==200&&timing.control_last_us==818&&!timing.publication_last_us&&timing.total_last_us==1018);
            for(unsigned a=0;a<4;a++)CHECK(state.shadow_phase_last_us[a]==a+10&&state.shadow_phase_max_us[a]==a+20);
            CHECK(!task_calls&&shadow_detached_revision==shadow_revision);CHECK(shadow_cleanup(shadow_revision));
            CHECK(state.mode==P4_FAULT&&!state.shadow_active&&state.runtime_error.id==P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS);
        }
    }
    runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));CHECK(!memcmp(&timing,&state.timing,sizeof(timing)));
    CHECK(state.control_overrun.at_us==overrun.at_us&&state.control_overrun.program_source_line==overrun.program_source_line);
    if(selected!=TIMING_SUCCESS)CHECK(state.runtime_error.id);
}
static void timing_history_case(void){
    reset();mock_now=1010000;runtime_timing_record(1000000,200,300,40);
    CHECK(state.timing.total_last_us==10000&&state.timing.total_max_us==10000);
    mock_now=1011000;runtime_timing_record(1010000,20,30,4);
    CHECK(state.timing.bus_last_us==20&&state.timing.bus_max_us==200&&state.timing.control_last_us==30&&state.timing.control_max_us==300);
    CHECK(state.timing.publication_last_us==4&&state.timing.publication_max_us==40&&state.timing.total_last_us==1000&&state.timing.total_max_us==10000);
    runtime_timing_fault_total(UINT64_MAX);CHECK(state.timing.total_last_us==UINT32_MAX&&state.timing.total_max_us==UINT32_MAX);
    runtime_timing_record(mock_now,UINT64_MAX,UINT64_MAX,UINT64_MAX);
    CHECK(state.timing.bus_last_us==UINT32_MAX&&state.timing.control_last_us==UINT32_MAX&&state.timing.publication_last_us==UINT32_MAX);
    CHECK(state.timing.total_last_us==0&&state.timing.total_max_us==UINT32_MAX);
}

static void di_policy_case(void){
 nc_fixture(true,false);prepare_basis();P4MasterSnapshot m=state.master;PipNcDiagnostic error={0};
 m.digital_inputs=0;observe_external_inputs(&m,true);
 CHECK(state.core_events[2].pending&&state.core_events[3].pending&&!state.core_events[2].requires_ack&&!state.core_events[3].requires_ack);
 CHECK(core_event_bit(state.core_events[2].kind)==16&&core_event_bit(state.core_events[3].kind)==32&&atomic_load(&stop_requested)==STOP_NC);
 CHECK(!p4_runtime_ack_event(owner_token,7,state.core_events[2].id,&error));
 uint64_t id=state.core_events[2].id;m.digital_inputs=3;m.di_valid=false;observe_external_inputs(&m,true);CHECK(state.core_events[2].pending&&state.core_events[2].id==id);
 m.di_valid=true;observe_external_inputs(&m,true);CHECK(!state.core_events[2].pending&&!state.core_events[3].pending&&!di_service.reset_pending);
 CHECK(!master_starts&&!master_stops&&!drive_reset_calls);
 nc_fixture(true,false);prepare_basis();m=state.master;m.digital_inputs=0;m.drives[0].error=true;observe_external_inputs(&m,true);
 CHECK(state.drive_recovery_required&&!di_service.unexpected_drive_error&&di_service.power_episode);
 atomic_store(&stop_requested,0);state.mode=P4_RUNNING;m.digital_inputs=3;observe_external_inputs(&m,true);
 CHECK(!state.core_events[2].pending&&!state.core_events[3].pending&&di_service.reset_pending&&!di_service.reset_attempted);
 state.master=m;state.control.reference_mask=state.control.enable_mask=0;request_pending=have_request=false;
 request_external_recovery();CHECK(command_sends==1&&last_queued.command==P4_RECOVER&&di_service.reset_attempted&&!di_service.reset_pending);
 request_external_recovery();CHECK(command_sends==1&&!drive_reset_calls);
 nc_fixture(true,false);prepare_basis();m=state.master;m.drives[0].error=true;observe_external_inputs(&m,true);CHECK(di_service.unexpected_drive_error&&state.drive_recovery_required);
 m.digital_inputs=0;observe_external_inputs(&m,true);m.digital_inputs=3;observe_external_inputs(&m,true);request_external_recovery();
 CHECK(!di_service.reset_pending&&!command_sends&&!drive_reset_calls);
 nc_fixture(true,false);prepare_basis();m=state.master;m.digital_inputs=0;observe_external_inputs(&m,false);CHECK(!atomic_load(&stop_requested)&&state.core_events[2].pending);
}
static void alive_contract_case(void){
 P4MasterSnapshot m={0};P4ControlInput input;
 for(unsigned aux=0;aux<4;aux++){m.outputs[0]=(uint8_t)(P4_MASTER_ALIVE_MASK|(aux<<P4_MASTER_AUX_SHIFT));controller_input(&m,&input);CHECK(input.actual_aux_mask==aux);}
 nc_fixture(true,true);state.master.outputs[0]=P4_MASTER_ALIVE_MASK;CHECK(nc_config_quiet_locked(owner_token,7,(uint64_t)mock_now,false));
 state.master.outputs[0]|=8U;CHECK(!nc_config_quiet_locked(owner_token,7,(uint64_t)mock_now,false));
 CHECK(!master_starts&&!master_stops&&!drive_reset_calls);
}
static void op_drive_recovery_case(int selected){
 reset();scene=selected;if(!setjmp(worker_exit))realtime_worker(NULL);
 CHECK(master_starts==1&&drive_reset_calls==1&&!owner_token[0]&&!controller.enable_mask&&!controller.home.reference_mask);
 if(selected==OP_DRIVE_CANCEL)CHECK(!timer_running&&master_stops>=1);else CHECK(timer_running&&!master_stops);
}
static void service_worker_case(int selected){
 reset();bus_service.armed=false;scene=selected;if(!setjmp(worker_exit))realtime_worker(NULL);
 CHECK(master_starts==(selected==BUS_RECONNECT?2U:1U)&&!attach_calls&&!task_calls);
 if(selected==MASTER_SERVICE_STOP||selected==FULL_DURING_NC)CHECK(!timer_running&&master_stops==1&&!owner_token[0]&&!controller.enable_mask);
 else if(selected==NC_SERVICE_RELEASE||selected==NC_SERVICE_IDLE_HOLD)CHECK(timer_running&&master_opened&&controller.enable_mask==7&&controller.home.reference_mask==7&&!owner_token[0]);
 else if(selected==NC_SERVICE_STOP)CHECK(timer_running&&master_opened&&!controller.enable_mask&&!controller.home.reference_mask&&p4_runtime_owned("current-service-owner"));
 else CHECK(timer_running&&master_opened&&!controller.enable_mask&&!controller.home.reference_mask&&!owner_token[0]);
 if(selected!=BUS_RECONNECT)CHECK(!bus_service.episode&&!state.core_events[1].pending);
}
static void stop_scope_case(void){
 nc_fixture(true,true);PipNcDiagnostic error={0};
 CHECK(p4_runtime_command(P4_MASTER_STOP,&error)&&!bus_service.armed);
 CHECK(p4_runtime_command(P4_STOP,&error)&&atomic_load(&stop_requested)==STOP_MASTER);
 unsigned captured=atomic_exchange(&stop_requested,0);CHECK(captured==STOP_MASTER);
 CHECK(p4_runtime_command(P4_STOP,&error)&&atomic_load(&stop_requested)==STOP_NC&&!bus_service.armed);
 CHECK(!p4_runtime_owned_command("stale",7,P4_START,&error)&&!command_sends);
}
static void idle_stop_case(void){
 PipNcDiagnostic error={0};
 for(unsigned condition=0;condition<7;condition++){
  nc_fixture(true,true);prepare_basis();
  controller.deadline_us=(uint64_t)mock_now+P4_CONTROL_LEASE_US;
  controller.request.aux_mask=state.control.output.aux_mask=3;
  hold_stage_valid=condition!=6;
  if(condition==1)state.control.mode=P4_CONTROL_VELOCITY;
  if(condition==2)state.control.program_active=state.control.program_paused=true;
  if(condition==3)state.master.sample_time_us=(uint64_t)mock_now-10001;
  if(condition==4)request_pending=true;
  if(condition==5)state.master.digital_inputs=1;
  CHECK(p4_runtime_command(P4_STOP,&error)&&state.mode==P4_STOPPING&&!owner_token[0]);
  CHECK(atomic_exchange(&stop_requested,0)==((condition==0||condition==6)?STOP_IDLE_HOLD:STOP_NC));
  if(condition==0){
   CHECK(runtime_idle_stopped()&&controller.mode==P4_CONTROL_HOLD&&controller.home.reference_mask==7);
   CHECK(!controller.request.aux_mask&&controller.enable_mask==7&&!permission_off&&request_calls==1);
  }else{
   if(condition==6)CHECK(!runtime_idle_stopped());
   CHECK(runtime_nc_stopped()&&!controller.home.reference_mask&&!controller.enable_mask&&permission_off==1);
  }
 }
 nc_fixture(true,true);prepare_basis();CHECK(p4_runtime_command(P4_STOP,&error));
 CHECK(atomic_load(&stop_requested)==STOP_IDLE_HOLD);
 CHECK(p4_runtime_command(P4_MASTER_STOP,&error)&&atomic_load(&stop_requested)==(STOP_IDLE_HOLD|STOP_MASTER));
}
static P4MasterSnapshot failed_bus(P4MasterFault fault,P4Message reason){
 P4MasterSnapshot m={.state=P4_MASTER_FAULT,.fault=fault,.opened=true,.mapped=true,.discovered_slaves=P4_MASTER_SLAVES};
 m.fault_reason=reason;return m;
}
static void master_stop_at_retry_admission(void){CHECK(p4_runtime_command(P4_MASTER_STOP,&(PipNcDiagnostic){0}));}
static void service_restart_case(void){
 boot_fixture();state.shadow_passed=false;PipNcDiagnostic error={0};CHECK(p4_runtime_command(P4_STOP,&error));atomic_store(&stop_requested,0);state.mode=P4_IDLE;
 boot_health_complete(true);bus_retry();CHECK(!task_calls&&!command_sends);
 mock_now=(int64_t)bus_service.retry_due_us;bus_retry();CHECK(!task_calls&&command_sends==1&&last_queued.command==P4_START&&state.mode==P4_STARTING&&!state.core_events[1].pending);
 reset();bus_service.armed=true;state.mode=P4_IDLE;bus_service.retry_due_us=(uint64_t)mock_now;unlock_hook=master_stop_at_retry_admission;bus_retry();
 CHECK(!command_sends&&!task_calls&&!bus_service.armed&&atomic_load(&stop_requested)==STOP_MASTER);
}
static void bus_recovery_case(void){
 nc_fixture(true,true);P4MasterSnapshot loss=failed_bus(P4_MASTER_FAULT_WKC,p4_message(P4_MSG_MASTER_WKC));PipNcDiagnostic error={0};
 loss.fault_reason.fields=P4_MSG_PARAM_SLAVE|P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED;loss.fault_reason.slave=6;loss.fault_reason.actual=-1;loss.fault_reason.expected=12;
 const P4Message original=loss.fault_reason;
 CHECK(raise_bus_interruption(&loss)&&!owner_token[0]&&!controller.enable_mask&&!controller.home.reference_mask);
 CHECK(!memcmp(&state.core_events[1].cause,&original,sizeof(original))&&!memcmp(&state.runtime_error,&original,sizeof(original)));
 CHECK(state.core_events[1].id==2&&state.core_events[1].pending&&state.core_events[1].requires_ack&&state.core_events[1].recovering);
 CHECK(bus_service.armed&&bus_service.episode&&state.core_events[1].cause.id==P4_MSG_MASTER_WKC);
 loss=failed_bus(P4_MASTER_FAULT_LINK,p4_message(P4_MSG_MASTER_LINK_DOWN));CHECK(raise_bus_interruption(&loss));
 CHECK(state.core_events[1].id==2&&!memcmp(&state.core_events[1].cause,&original,sizeof(original))&&!memcmp(&state.runtime_error,&original,sizeof(original)));
 atomic_store(&stop_requested,0);bus_retry();CHECK(!command_sends&&!task_calls);
 mock_now=(int64_t)bus_service.retry_due_us-1;bus_retry();CHECK(!command_sends);
 mock_now++;bus_retry();CHECK(command_sends==1&&last_queued.command==P4_START&&state.mode==P4_STARTING);
 CHECK(!controller.home.reference_mask&&!controller.enable_mask&&!owner_token[0]);
 CHECK(p4_runtime_command(P4_MASTER_STOP,&error)&&!bus_service.armed);
 atomic_store(&stop_requested,0);state.mode=P4_IDLE;mock_now+=(int64_t)2000000;bus_retry();CHECK(command_sends==1);
 CHECK(p4_runtime_command(P4_START,&error)&&bus_service.armed&&command_sends==2);
 for(unsigned f=1;f<=P4_MASTER_FAULT_COUNTER;f++){
  reset();P4MasterSnapshot candidate=failed_bus((P4MasterFault)f,p4_message(P4_MSG_MASTER_WKC));
  const bool retry=f==P4_MASTER_FAULT_LINK||f==P4_MASTER_FAULT_WKC||f==P4_MASTER_FAULT_SEND||f==P4_MASTER_FAULT_STATE;
  CHECK(bus_fault_retryable(&candidate)==retry);
  if(!retry){CHECK(!raise_bus_interruption(&candidate));runtime_fault(p4_message(P4_MSG_RUNTIME_CONTROLLER_FAULT));CHECK(!bus_service.armed&&!state.core_events[1].pending);}
 }
 reset();loss=failed_bus(P4_MASTER_FAULT_TOPOLOGY,p4_message(P4_MSG_MASTER_TOPOLOGY_COUNT));loss.discovered_slaves=0;CHECK(bus_fault_retryable(&loss));
}
static void core_policy_case(void){
 nc_fixture(true,false);state.shadow_passed=false;prepare_basis();state.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true};
 P4RuntimeSnapshot view;p4_runtime_snapshot(&view);CHECK(view.core_status_bits==P4_CORE_STATUS_BOOT&&view.core_ack_required_bits==P4_CORE_STATUS_BOOT);
 bool blocked=(P4_CORE_MOTION_INHIBIT_MASK&P4_CORE_STATUS_BOOT)!=0;CHECK(view.core_state==(blocked?P4_CORE_STOP:P4_CORE_RUN));
 P4ControlRequest request={.epoch=7,.mode=P4_CONTROL_HOME,.axis=-1};PipNcDiagnostic error={0};
 CHECK(p4_runtime_control(owner_token,1,&request,false,false,&error)==!blocked);
 CHECK(state.core_events[0].pending&&state.core_events[0].requires_ack&&!master_starts&&!master_stops);
}


static void maintenance_cleanup_claim_case(void){
 nc_fixture(true,false);prepare_basis();P4MasterSnapshot loss=failed_bus(P4_MASTER_FAULT_LINK,p4_message(P4_MSG_MASTER_LINK_LOST));char token[33];PipNcDiagnostic error={0};P4RuntimeSnapshot view;
 CHECK(raise_bus_interruption(&loss));atomic_store(&stop_requested,0);state.mode=P4_IDLE;
 mock_now=(int64_t)bus_service.retry_due_us;bus_retry();CHECK(lifecycle.automatic_service&&state.mode==P4_STARTING);
 CHECK(raise_bus_interruption(&loss)&&atomic_load(&stop_requested)==(STOP_MASTER|STOP_SERVICE_CLEANUP)&&bus_service.automatic_cleanup);
 p4_runtime_snapshot(&view);CHECK(view.maintenance_available&&!view.owner_active&&view.core_state==P4_CORE_STOP);
 const uint64_t generation=preparation_generation;
 CHECK(p4_runtime_acquire_checked("during-internal-cleanup",controller_epoch,token,&error)&&state.maintenance_owner);
 CHECK(preparation_generation==generation&&atomic_load(&stop_requested)==(STOP_MASTER|STOP_SERVICE_CLEANUP));
 /* CPU1's already-required cleanup does not withdraw a new maintenance claim. */
 CHECK(atomic_exchange(&stop_requested,0)==(STOP_MASTER|STOP_SERVICE_CLEANUP));runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));state.mode=P4_IDLE;
 p4_runtime_snapshot(&view);CHECK(view.owner_active&&view.maintenance_owner&&!strcmp(owner_token,token));
 p4_runtime_stop(token,controller_epoch);
 CHECK(!bus_service.automatic_cleanup&&atomic_load(&stop_requested)==STOP_MASTER&&p4_runtime_owned(token));
 CHECK(!request_calls&&!controller.enable_mask&&!controller.home.reference_mask);
 CHECK(p4_runtime_command(P4_STOP,&error)&&!bus_service.automatic_cleanup&&!owner_token[0]);
 p4_runtime_snapshot(&view);CHECK(!view.maintenance_available);
 CHECK(!p4_runtime_acquire_checked("cannot-ignore-explicit-stop",controller_epoch,(char[33]){0},&error));
 CHECK(!request_calls&&!attach_calls&&!controller.enable_mask&&!controller.home.reference_mask);
}

static void maintenance_retry_case(void){
 nc_fixture(true,false);prepare_basis();char token[33];PipNcDiagnostic error={0};P4RuntimeSnapshot view;
 P4MasterSnapshot loss=failed_bus(P4_MASTER_FAULT_LINK,p4_message(P4_MSG_MASTER_LINK_LOST));
 CHECK(raise_bus_interruption(&loss)&&!owner_token[0]);uint64_t episode=state.core_events[1].id;
 atomic_store(&stop_requested,0);state.mode=P4_IDLE;
 CHECK(p4_runtime_acquire_checked("retry-maintenance",7,token,&error)&&state.maintenance_owner);
 uint64_t epoch=controller_epoch;
 for(unsigned attempt=0;attempt<4;attempt++){
  mock_now=(int64_t)bus_service.retry_due_us;
  CHECK(p4_runtime_control(token,client_sequence+1,NULL,true,false,&error)&&!have_request&&!request_pending);
  const unsigned prior=command_sends;bus_retry();CHECK(command_sends==prior+1&&lifecycle.automatic_service&&!lifecycle.owned);
  CHECK(state.mode==P4_STARTING&&!strcmp(owner_token,token));
  loss=failed_bus(P4_MASTER_FAULT_LINK,p4_message(P4_MSG_MASTER_LINK_DOWN));CHECK(raise_bus_interruption(&loss));
  CHECK(!strcmp(owner_token,token)&&state.maintenance_owner&&controller_epoch==epoch&&state.core_events[1].id==episode);
  CHECK(state.core_events[1].cause.id==P4_MSG_MASTER_LINK_LOST&&!controller.enable_mask&&!controller.home.reference_mask&&!request_calls&&!attach_calls);
  p4_runtime_snapshot(&view);CHECK(view.owner_active&&view.maintenance_owner&&view.core_state==P4_CORE_STOP);
  atomic_store(&stop_requested,0);state.mode=P4_IDLE;
 }
 /* Maintenance cannot turn a manual or newly moving owner into an automatic
  * service dependency or silently transfer its active work. */
 state.maintenance_owner=false;const unsigned prior=command_sends;mock_now=(int64_t)bus_service.retry_due_us;bus_retry();CHECK(command_sends==prior);
 state.maintenance_owner=true;have_request=true;bus_retry();CHECK(command_sends==prior);
 have_request=false;p4_runtime_release(token);CHECK(!owner_token[0]&&!state.maintenance_owner&&!atomic_load(&stop_requested));
}

/* Model CPU1 publishing both samples while the UI waits on state_lock. */
static void publish_core_during_lock_wait(void){
 mock_now+=100;
 state.master.sample_time_us=state.control.sample_us=(uint64_t)mock_now;
}
static void core_events_case(void){
 nc_fixture(true,false);state.shadow_passed=false;prepare_basis();PipNcDiagnostic error={0};P4RuntimeSnapshot view;
 state.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true};
 state.core_events[1]=(P4CoreEvent){.id=2,.kind=P4_CORE_EVENT_BUS,.pending=true,.requires_ack=true};
 lock_enter_hook=publish_core_during_lock_wait;
 p4_runtime_snapshot(&view);CHECK(view.core_state==P4_CORE_STOP&&view.core_status_bits==3&&view.core_ack_required_bits==3);
 CHECK(!p4_runtime_ack_event("old-owner",7,1,&error)&&!p4_runtime_ack_event(owner_token,6,1,&error));
 CHECK(!p4_runtime_ack_event(owner_token,7,99,&error)&&state.core_events[0].pending);
 state.core_events[0].requires_ack=false;CHECK(!p4_runtime_ack_event(owner_token,7,1,&error));state.core_events[0].requires_ack=true;
 state.core_events[1].recovering=true;CHECK(!p4_runtime_ack_event(owner_token,7,2,&error));state.core_events[1].recovering=false;
 state.master.sample_time_us=(uint64_t)mock_now-10001;CHECK(!p4_runtime_ack_event(owner_token,7,1,&error));prepare_basis();
 state.control.configured=false;CHECK(!p4_runtime_ack_event(owner_token,7,1,&error));prepare_basis();
 lock_enter_hook=publish_core_during_lock_wait;
 CHECK(p4_runtime_ack_event(owner_token,7,1,&error));p4_runtime_snapshot(&view);CHECK(view.core_state==P4_CORE_STOP&&view.core_status_bits==2&&view.core_ack_required_bits==2);
 CHECK(p4_runtime_ack_event(owner_token,7,2,&error));p4_runtime_snapshot(&view);CHECK(view.core_state==P4_CORE_RUN&&!view.core_status_bits&&!view.core_ack_required_bits);
 CHECK(view.owner_active&&view.controller_epoch==7);
 CHECK(!p4_runtime_ack_event(owner_token,7,2,&error)&&!master_starts&&!master_stops&&!request_calls);
 P4MasterSnapshot loss=failed_bus(P4_MASTER_FAULT_LINK,p4_message(P4_MSG_MASTER_LINK_LOST));bus_service.next_event_id=3;CHECK(raise_bus_interruption(&loss));
 CHECK(state.core_events[1].id==3&&!p4_runtime_ack_event(owner_token,7,2,&error)&&state.core_events[1].pending);
 /* New movement/preparation cannot bypass a central blocking status. No
  * controller, storage or request queue side effect is authorized here. */
 nc_fixture(true,false);prepare_basis();state.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true};
 P4ControlRequest home={.epoch=7,.mode=P4_CONTROL_HOME,.axis=-1};
 CHECK(!p4_runtime_control(owner_token,1,&home,false,false,&error)&&!have_request&&!request_pending);
 CHECK(!p4_runtime_prepare_program(owner_token,"G1 X1","blocked",100.,&error)&&!task_calls);
 CHECK(!master_starts&&!master_stops&&!controller.enable_mask&&!controller.home.reference_mask);
}


static unsigned configuring_checks,configuring_after_pending;
static void update_during_reconfiguration(void){
    CHECK(state.mode==P4_CONFIGURING);configuring_checks++;
    CHECK(!p4_runtime_begin_update(true)&&state.mode==P4_CONFIGURING);
    CHECK(!p4_runtime_command(P4_START,&(PipNcDiagnostic){0})&&!command_sends&&!task_calls);
    if(reconfigure_pending)unlock_hook=update_during_reconfiguration;
    else configuring_after_pending++;
}
static void stop_during_reconfiguration(void){CHECK(state.mode==P4_CONFIGURING);CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));}
static void fault_during_reconfiguration(void){CHECK(state.mode==P4_CONFIGURING);runtime_fault(p4_message(P4_MSG_RUNTIME_CONTROLLER_FAULT));}
static void files_live_case(void){
 for(unsigned held=0;held<2;held++){
  nc_fixture(true,held!=0);state.wifi_connected=false;
  state.core_events[0]=(P4CoreEvent){.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true};
  P4MasterSnapshot physical=state.master;P4ControlSnapshot control=state.control;char token[33];PipNcDiagnostic error={0};strcpy(token,owner_token);
  const uint64_t epoch=controller_epoch,revision=state.stored_limits_revision;
  CHECK(p4_runtime_files_begin_checked(token,epoch,true,&error)&&state.files_saving&&state.mode==P4_RUNNING);
  CHECK(!memcmp(&physical,&state.master,sizeof(physical))&&!memcmp(&control,&state.control,sizeof(control)));
  CHECK(!p4_runtime_begin_update(true)&&!p4_runtime_command(P4_START,&error));
  CHECK(!p4_runtime_acquire_checked("new",epoch,(char[33]){0},&error));
  P4ControlRequest move={.epoch=epoch,.mode=P4_CONTROL_HOME,.axis=-1};
  CHECK(!p4_runtime_control(token,client_sequence+1,&move,false,false,&error));
  CHECK(!p4_runtime_prepare_program(token,"G1 X1 F60","busy",100,&error)&&!task_calls);
  CHECK(p4_runtime_control(token,client_sequence+1,NULL,true,false,&error));
  p4_master_cycle();CHECK(master_cycles==1&&state.master.state==P4_MASTER_OPERATIONAL&&state.master.outputs[0]==P4_MASTER_ALIVE_MASK);
  p4_runtime_files_end(true);CHECK(!state.files_saving&&state.mode==P4_RUNNING&&controller_epoch==epoch&&state.stored_limits_revision==revision);
  CHECK(!memcmp(&physical,&state.master,sizeof(physical))&&!master_stops&&!master_starts&&!attach_calls);
  p4_runtime_release(token);
  CHECK(!owner_token[0]&&p4_runtime_program_file_write_begin(epoch,&error)&&state.files_saving&&files_depth==1);
  CHECK(!p4_runtime_program_file_write_begin(epoch,&error)&&!p4_runtime_files_try_read(&error)&&state.files_saving&&files_depth==1);
  CHECK(!p4_runtime_acquire_checked("during-file-save",epoch,(char[33]){0},&error)&&!owner_token[0]);
  p4_runtime_files_end(true);
  CHECK(!state.files_saving&&!files_depth&&!owner_token[0]&&state.mode==P4_RUNNING&&controller_epoch==epoch);
  CHECK(!memcmp(&physical,&state.master,sizeof(physical))&&!memcmp(&control,&state.control,sizeof(control))&&!master_stops);
 }
 /* Inputs/PDO facts, not Core notices or WLAN, decide actual stationarity. */
 for(unsigned bad=0;bad<10;bad++){
  nc_fixture(true,true);PipNcDiagnostic error={0};
  switch(bad){case 0:state.master.outputs[0]|=2;break;case 1:state.master.outputs[0]|=8;break;
   case 2:state.master.outputs[7]=1;break;case 3:state.control.planned_velocity[0]=1;break;
   case 4:state.master.last_wkc--;break;case 5:state.master.sample_time_us=(uint64_t)mock_now-10001;break;
   case 6:state.program_ready=true;break;case 7:program.handed_off=true;break;
   case 8:request_pending=true;pending_request=(P4ControlRequest){.id=99,.mode=P4_CONTROL_HOME};break;
   case 9:state.control.output.aux_mask=1;break;}
  CHECK(!p4_runtime_files_begin_checked(owner_token,controller_epoch,true,&error)&&!state.files_saving&&!files_depth);
  CHECK(!p4_runtime_program_file_write_begin(controller_epoch,&error)&&!state.files_saving&&!files_depth);
  CHECK(!master_starts&&!master_stops&&!request_calls&&!task_calls);
 }
 nc_fixture(false,false);PipNcDiagnostic epoch_error={0};
 CHECK(!p4_runtime_program_file_write_begin(0,&epoch_error)&&epoch_error.id==PIPNC_DIAG_RUNTIME_21115&&!state.files_saving&&!files_depth);
 CHECK(!p4_runtime_program_file_write_begin(6,&epoch_error)&&epoch_error.id==PIPNC_DIAG_RUNTIME_21115&&!state.files_saving&&!files_depth);
 files_epoch_changes=true;
 CHECK(!p4_runtime_program_file_write_begin(7,&epoch_error)&&epoch_error.id==PIPNC_DIAG_RUNTIME_21114&&controller_epoch==8&&!state.files_saving&&!files_depth);
 files_epoch_changes=false;
 CHECK(p4_runtime_program_file_write_begin(8,&epoch_error));p4_runtime_files_end(true);
 nc_fixture(true,false);char token[33];PipNcDiagnostic error={0};strcpy(token,owner_token);
 CHECK(p4_runtime_files_begin_checked(token,7,true,&error));
 CHECK(p4_runtime_command(P4_STOP,&error)&&atomic_load(&stop_requested)==STOP_NC&&!owner_token[0]);
 CHECK(!p4_runtime_acquire_checked("during-save",7,(char[33]){0},&error));
 p4_runtime_files_end(true);CHECK(!state.files_saving&&state.mode==P4_STOPPING&&atomic_load(&stop_requested)==STOP_NC&&!master_stops);
}
static void update_reservation_case(void){
    nc_fixture(false,false);state.control_configured=false;reconfigure_pending=true;
    CHECK(!p4_runtime_begin_update(true)&&state.mode==P4_IDLE&&reconfigure_pending);
    configuring_checks=configuring_after_pending=0;unlock_hook=update_during_reconfiguration;
    const uint64_t epoch=controller_epoch;reconfigure_controller_pending();
    CHECK(configuring_checks>=2&&configuring_after_pending==1&&!unlock_hook);
    CHECK(state.mode==P4_IDLE&&!reconfigure_pending&&controller_epoch==epoch+1&&state.control_configured);
    CHECK(p4_runtime_begin_update(true)&&state.mode==P4_UPDATING);
    reconfigure_controller_pending();CHECK(state.mode==P4_UPDATING);
    CHECK(!p4_runtime_command(P4_START,&(PipNcDiagnostic){0})&&!task_calls&&!command_sends);p4_runtime_end_update();
    /* An existing OTA reservation is never replaced by a captured old flag. */
    nc_fixture(false,false);reconfigure_pending=true;state.mode=P4_UPDATING;reconfigure_controller_pending();
    CHECK(state.mode==P4_UPDATING&&reconfigure_pending&&!init_calls);
    /* STOP before admission prevents this pass. STOP during apply remains
     * pending, revokes ownership and prevents any follow-up START. */
    nc_fixture(false,false);reconfigure_pending=true;CHECK(p4_runtime_command(P4_STOP,&(PipNcDiagnostic){0}));
    state.mode=P4_IDLE;reconfigure_controller_pending();CHECK(reconfigure_pending&&!init_calls);
    nc_fixture(false,false);reconfigure_pending=true;unlock_hook=stop_during_reconfiguration;reconfigure_controller_pending();
    CHECK(state.mode==P4_IDLE&&!reconfigure_pending&&atomic_load(&stop_requested)&&!owner_token[0]);
    CHECK(!p4_runtime_command(P4_START,&(PipNcDiagnostic){0})&&!task_calls&&!command_sends&&!controller.enable_mask&&!controller.home.reference_mask);
    nc_fixture(false,false);reconfigure_pending=true;unlock_hook=fault_during_reconfiguration;reconfigure_controller_pending();
    CHECK(state.mode==P4_FAULT&&state.runtime_error.id==P4_MSG_RUNTIME_CONTROLLER_FAULT&&!p4_runtime_begin_update(false));
    CHECK(!task_calls&&!command_sends&&!master_starts&&!master_stops);
}
static void close_master_for_update(void){
    CHECK(state.mode==P4_UPDATING&&!owner_token[0]);
    CHECK(!p4_runtime_command(P4_START,&(PipNcDiagnostic){0}));
    CHECK(!p4_runtime_acquire_checked("other",controller_epoch,(char[33]){0},&(PipNcDiagnostic){0}));
    CHECK(atomic_exchange(&stop_requested,0)==STOP_MASTER);
    runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));
    delay_hook=NULL;
}
static void update_running_case(void){
    for(unsigned hold=0;hold<2;hold++){
        nc_fixture(true,hold!=0);master_opened=true;
        CHECK(!p4_runtime_begin_update(false)&&!atomic_load(&stop_requested)&&state.mode==P4_RUNNING);
        delay_hook=close_master_for_update;
        CHECK(p4_runtime_begin_update(true)&&state.mode==P4_UPDATING&&master_stops==1&&permission_off==1);
        CHECK(!state.master.opened&&!state.master.safeop_confirmed&&state.master.all_outputs_zero&&!state.control.enable_mask);
        CHECK(!p4_runtime_command(P4_START,&(PipNcDiagnostic){0})&&!p4_runtime_begin_update(true));
        p4_runtime_end_update();CHECK(state.mode==P4_IDLE&&bus_service.armed);
    }
    for(unsigned bad=0;bad<8;bad++){
        nc_fixture(true,true);
        switch(bad){
        case 0:state.control.planned_velocity[0]=1;break;
        case 1:state.control.mode=P4_CONTROL_HOME;break;
        case 2:state.master.outputs[0]|=2;break;
        case 3:state.master.sample_time_us=(uint64_t)mock_now-10001;break;
        case 4:state.control.program_attached=true;break;
        case 5:state.program_ready=true;break;
        case 6:request_pending=true;break;
        case 7:state.nc_config_saving=true;break;
        }
        CHECK(!p4_runtime_begin_update(true)&&state.mode==P4_RUNNING&&owner_token[0]);
        CHECK(!atomic_load(&stop_requested)&&!master_stops&&!permission_off);
    }
    nc_fixture(true,true);
    CHECK(!p4_runtime_begin_update(true)&&state.mode==P4_STOPPING&&atomic_load(&stop_requested)==STOP_MASTER);
    nc_fixture(false,false);state.mode=P4_FAULT;
    CHECK(p4_runtime_begin_update(true)&&state.mode==P4_UPDATING&&!master_stops);
    p4_runtime_end_update();CHECK(state.mode==P4_FAULT);
}
static void update_lease_case(void){
    nc_fixture(false,false);have_request=request_pending=event_ack_pending=false;
    char original[33];PipNcDiagnostic error={0};memcpy(original,owner_token,sizeof(original));
    CHECK(p4_runtime_files_begin(true,&error)&&state.mode==P4_IDLE&&state.files_saving);
    const uint64_t request_before=request_sequence,command_before=command_id;
    touch_input_until_us=12345;P4ControlRequest before=active_request;
    for(unsigned i=0;i<50;i++){
        mock_now+=50000;CHECK(p4_runtime_control(original,client_sequence+1,NULL,true,false,&error));
        P4RuntimeSnapshot view;p4_runtime_snapshot(&view);CHECK(view.owner_active&&state.mode==P4_IDLE&&state.files_saving);
    }
    CHECK(!have_request&&!request_pending&&!event_ack_pending&&request_sequence==request_before&&command_id==command_before);
    CHECK(touch_input_until_us==12345&&!memcmp(&before,&active_request,sizeof(before)));
    const uint64_t until=owner_until,seq=client_sequence;
    CHECK(!p4_runtime_control("stale-owner",seq+1,NULL,true,false,&error));
    CHECK(!p4_runtime_control(original,seq,NULL,true,false,&error)&&owner_until==until);
    P4ControlRequest move={.epoch=controller_epoch,.mode=P4_CONTROL_HOME,.axis=-1};
    CHECK(!p4_runtime_control(original,seq+1,&move,false,false,&error));
    CHECK(!p4_runtime_control(original,seq+1,&move,true,false,&error));
    have_request=true;CHECK(!p4_runtime_control(original,seq+1,NULL,true,false,&error));have_request=false;
    mock_now=(int64_t)until;CHECK(!p4_runtime_control(original,seq+1,NULL,true,false,&error)&&owner_until==until);
    CHECK(!request_calls&&!attach_calls&&!master_starts&&!master_stops&&!controller.enable_mask&&!controller.home.reference_mask);
    p4_runtime_files_end(true);CHECK(state.mode==P4_IDLE);
}

int main(int argc,char **argv){
    CHECK(argc==2);
    if(!strcmp(argv[1],"nc-detached"))nc_detached_case();
    else if(!strcmp(argv[1],"files-live"))files_live_case();
    else if(!strcmp(argv[1],"update-reservation"))update_reservation_case();
    else if(!strcmp(argv[1],"update-running"))update_running_case();
    else if(!strcmp(argv[1],"update-lease"))update_lease_case();
    else if(!strcmp(argv[1],"cleanup-maintenance"))maintenance_cleanup_claim_case();
    else if(!strcmp(argv[1],"direct-start-maintenance"))production_start_worker_case(DIRECT_BOOT_MAINT);
    else if(!strcmp(argv[1],"retry-maintenance"))maintenance_retry_case();
    else if(!strcmp(argv[1],"di-policy"))di_policy_case();
    else if(!strcmp(argv[1],"alive-contract"))alive_contract_case();
    else if(!strcmp(argv[1],"op-drive-recover"))op_drive_recovery_case(OP_DRIVE_RECOVER);
    else if(!strcmp(argv[1],"op-drive-timeout"))op_drive_recovery_case(OP_DRIVE_TIMEOUT);
    else if(!strcmp(argv[1],"op-drive-cancel"))op_drive_recovery_case(OP_DRIVE_CANCEL);
    else if(!strcmp(argv[1],"service-restart"))service_restart_case();
    else if(!strcmp(argv[1],"core-policy"))core_policy_case();
    else if(!strcmp(argv[1],"service-nc-stop"))service_worker_case(NC_SERVICE_STOP);
    else if(!strcmp(argv[1],"service-release"))service_worker_case(NC_SERVICE_RELEASE);
    else if(!strcmp(argv[1],"service-idle-hold"))service_worker_case(NC_SERVICE_IDLE_HOLD);
    else if(!strcmp(argv[1],"service-unconfigured"))service_worker_case(NC_SERVICE_OFFLINE_CONFIG);
    else if(!strcmp(argv[1],"service-master-stop"))service_worker_case(MASTER_SERVICE_STOP);
    else if(!strcmp(argv[1],"service-full-during-nc"))service_worker_case(FULL_DURING_NC);
    else if(!strcmp(argv[1],"service-reconnect"))service_worker_case(BUS_RECONNECT);
    else if(!strcmp(argv[1],"stop-scopes"))stop_scope_case();
    else if(!strcmp(argv[1],"idle-stop"))idle_stop_case();
    else if(!strcmp(argv[1],"bus-recovery"))bus_recovery_case();
    else if(!strcmp(argv[1],"core-events"))core_events_case();
    else if(!strcmp(argv[1],"nc-save"))nc_save_case();
    else if(!strcmp(argv[1],"nc-save-races"))nc_save_race_case();
    else if(!strcmp(argv[1],"nc-save-guards"))nc_save_guard_case();
    else if(!strcmp(argv[1],"direct-start-di2-low"))production_start_worker_case(DIRECT_BOOT_DI2_LOW);
    else if(!strcmp(argv[1],"direct-start-admission"))production_start_admission_case();
    else if(!strcmp(argv[1],"direct-start-cancel"))production_start_cancel_case();
    else if(!strcmp(argv[1],"direct-start-worker"))production_start_worker_case(DIRECT_BOOT_RUNNING);
    else if(!strcmp(argv[1],"boot-health"))boot_autostart_health_case();
    else if(!strcmp(argv[1],"boot-stop"))boot_autostart_stop_case();else if(!strcmp(argv[1],"boot-reject"))boot_autostart_rejection_case();else if(!strcmp(argv[1],"boot-manual-epoch"))boot_autostart_manual_epoch_case();
    else if(!strcmp(argv[1],"boot-worker"))boot_autostart_worker_case(BOOT_AUTO);else if(!strcmp(argv[1],"boot-start-failure"))boot_autostart_worker_case(BOOT_AUTO_FAIL);
    else if(!strcmp(argv[1],"boot-bus-failure"))boot_autostart_worker_case(BOOT_AUTO_BUS_FAIL);else if(!strcmp(argv[1],"boot-start-stop"))boot_autostart_worker_case(BOOT_AUTO_STOP_START);
    else if(!strcmp(argv[1],"boot"))boot_case();else if(!strcmp(argv[1],"async"))async_case();else if(!strcmp(argv[1],"plan-benchmark"))plan_benchmark_case();else if(!strcmp(argv[1],"ordering"))ordering_case();
    else if(!strcmp(argv[1],"expired-vector-pop"))expired_vector_pop_case();
    else if(!strcmp(argv[1],"terminal"))terminal_case();else if(!strcmp(argv[1],"terminal-facts"))terminal_facts_case();else if(!strcmp(argv[1],"compile"))compile_case();else if(!strcmp(argv[1],"program-claim"))program_claim_case();else if(!strcmp(argv[1],"program-producer"))program_producer_case();else if(!strcmp(argv[1],"override-mailbox"))override_mailbox_case();else if(!strcmp(argv[1],"files"))files_case();
    else if(!strcmp(argv[1],"workspace"))workspace_case();else if(!strcmp(argv[1],"workspace-no-pending"))workspace_no_pending_case();else if(!strcmp(argv[1],"restart"))worker_case(RESTART);else if(!strcmp(argv[1],"recover"))worker_case(RECOVER_RESTART);
    else if(!strcmp(argv[1],"start-fail"))worker_case(START_FAIL);else if(!strcmp(argv[1],"missed-tick"))worker_case(MISSED_TICK);
    else if(!strcmp(argv[1],"owner-expiry"))worker_case(OWNER_EXPIRY);else if(!strcmp(argv[1],"publication-cost"))diagnostic_case(PUBLICATION_COST);
    else if(!strcmp(argv[1],"timing-success"))diagnostic_case(TIMING_SUCCESS);else if(!strcmp(argv[1],"timing-lock-cost"))diagnostic_case(TIMING_LOCK_COST);
    else if(!strcmp(argv[1],"control-fail"))diagnostic_case(CONTROL_FAIL);else if(!strcmp(argv[1],"control-budget"))diagnostic_case(CONTROL_BUDGET);
    else if(!strcmp(argv[1],"control-fail-budget"))diagnostic_case(CONTROL_FAIL_BUDGET);else if(!strcmp(argv[1],"shadow-fail-budget"))diagnostic_case(SHADOW_FAIL_BUDGET);
    else if(!strcmp(argv[1],"shadow-budget"))diagnostic_case(SHADOW_BUDGET);else if(!strcmp(argv[1],"bus-fail"))diagnostic_case(BUS_FAIL);
    else if(!strcmp(argv[1],"reinit-fail"))diagnostic_case(REINIT_FAIL);else if(!strcmp(argv[1],"shadow-begin-fail"))diagnostic_case(SHADOW_BEGIN_FAIL);
    else if(!strcmp(argv[1],"fault-persistence"))fault_persistence_case();else if(!strcmp(argv[1],"timing-history"))timing_history_case();
    else if(!strcmp(argv[1],"valid-shadow-start"))valid_shadow_start_case();
    else if(!strcmp(argv[1],"late-start-new"))lifecycle_worker_race_case(LATE_START_NEW);
    else if(!strcmp(argv[1],"expired-start"))lifecycle_worker_race_case(EXPIRED_START);
    else if(!strcmp(argv[1],"old-epoch-start"))lifecycle_worker_race_case(OLD_EPOCH_START);
    else if(!strcmp(argv[1],"old-owner-start"))lifecycle_worker_race_case(OLD_OWNER_START);
    else if(!strcmp(argv[1],"expire-during-start"))lifecycle_worker_race_case(EXPIRE_DURING_START);
    else if(!strcmp(argv[1],"stop-during-start"))lifecycle_worker_race_case(STOP_DURING_START);
    else if(!strcmp(argv[1],"stale-shadow-new"))lifecycle_worker_race_case(STALE_SHADOW_NEW);
    else if(!strcmp(argv[1],"shadow-revision"))shadow_revision_case();
    else if(!strcmp(argv[1],"stale-shadow-start"))stale_shadow_start_case();
    else if(!strcmp(argv[1],"save-fail"))failed_save_case();else if(!strcmp(argv[1],"recovery-fail"))recovery_persistence_case(false);
    else if(!strcmp(argv[1],"recovery-persist"))recovery_persistence_case(true);else if(!strcmp(argv[1],"workspace-fail"))failed_workspace_case();
    else if(!strcmp(argv[1],"compiler-context"))context_preparation_case();else if(!strcmp(argv[1],"workspace-cas"))workspace_cas_case();else if(!strcmp(argv[1],"workspace-save"))saved_workspace_case();else if(!strcmp(argv[1],"persistence-admission"))persistence_admission_case();
    else if(!strcmp(argv[1],"initial-limits"))worker_case(INITIAL_LIMITS);else CHECK(false);
    CHECK(!lock_depth&&!files_depth);printf("Actual runtime lifecycle %s: %u checks passed\n",argv[1],checks);return 0;
}
'''


class RuntimeLifecycle(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="pipnc-p4-lifecycle-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.directory = Path(cls.temporary.name)
        # The minimal JSON ABI is a test dependency boundary, not a parser.
        (cls.directory / "cJSON.h").write_text(
            "#pragma once\ntypedef struct cJSON {int valueint;} cJSON;\n"
            "cJSON *cJSON_GetObjectItemCaseSensitive(const cJSON*,const char*);\n"
            "int cJSON_IsNumber(const cJSON*);int cJSON_IsObject(const cJSON*);void cJSON_Delete(cJSON*);\n"
            "cJSON *cJSON_Duplicate(const cJSON*,int);\n"
            "char *cJSON_PrintUnformatted(const cJSON*);\n"
        )
        source = MAIN.read_text()
        # Ignore forward declarations when locating definitions. The retained
        # definitions themselves are copied without substitutions.
        source = re.sub(r"(?m)^static void shadow_prepare_task\(void \*arg\);\n", "", source)
        begin = source.index("typedef struct {\n    char *source;cJSON *compile_context;")
        end = source.index("} ProgramPreparation;", begin) + len("} ProgramPreparation;")
        preparation_type = source[begin:end]
        names = (
            "manual_velocity_request", "manual_request_driving", "jog_in_progress_locked", "jog_request_allowed_locked",
            "token_matches", "program_invalidate_locked", "clear_touch_input_locked", "brake_manual_locked", "expire_manual_locked", "detach_owner_locked", "runtime_fault_with_overrun", "runtime_fault", "capture_control_overrun", "runtime_timing_value", "runtime_timing_record", "runtime_timing_fault_total", "operator_stop_can_hold_locked", "request_stop_with_maintenance_locked", "request_stop_locked", "new_controller_epoch_locked", "lifecycle_current_locked", "op_recovery_quiet_locked", "lifecycle_withdraw_locked", "lifecycle_command", "p4_runtime_stop", "p4_runtime_command", "p4_runtime_owned_command", "boot_autostart", "boot_health_complete", "runtime_acquire", "p4_runtime_acquire_checked", "p4_runtime_release", "p4_runtime_begin_update", "p4_runtime_end_update",
            "master_drive_error", "core_bus_healthy_locked", "core_event_bit", "core_status_bits_locked", "automatic_service_pending_locked", "service_owner_allowed_locked", "maintenance_available_locked", "p4_runtime_snapshot", "p4_runtime_ack_event", "p4_runtime_owned", "runtime_control_input", "p4_runtime_control", "nc_request_quiet_locked", "nc_config_quiet_locked", "p4_runtime_save_nc_config_checked_result", "p4_runtime_save_nc_config_checked", "p4_runtime_save_machine_result", "p4_runtime_save_machine", "p4_runtime_recover_machine", "p4_runtime_save_workspace_checked_result", "p4_runtime_save_workspace_checked", "p4_runtime_save_workspace",
            "files_quiet_locked", "files_begin", "p4_runtime_files_begin", "p4_runtime_files_try_read", "p4_runtime_files_begin_checked", "p4_runtime_program_file_write_begin", "p4_runtime_files_end", "p4_runtime_cancel_program_preparation", "program_produce", "program_prepare_task", "p4_runtime_prepare_program_snapshot", "program_override_current_locked", "p4_runtime_override",
            "benchmark_plan", "benchmark_task", "publish_control", "publish_master", "configure_controller", "reconfigure_controller_pending",
            "shadow_cleanup", "shadow_retire", "shadow_prepare_task", "program_claim_current_locked", "take_request", "program_claim_current", "program_claim_finish", "controller_input",
            "program_binding", "override_commands", "owner_commands", "terminal_program", "nc_detached_off_locked", "apply_nc_configuration", "apply_workspace", "runtime_stopped", "bus_fault_retryable", "raise_bus_interruption", "bus_retry", "runtime_nc_stopped", "runtime_idle_stopped", "renew_core_deadline", "observe_external_inputs", "request_external_recovery",
            "realtime_worker",
        )
        bodies = "\n\n".join(sorted((function(source, name) for name in names), key=source.index))
        broker = MAIN.with_name("p4_file_service.c").read_text()
        bodies += "\n" + function(broker, "p4_runtime_prepare_program_context") + "\n" + function(broker, "p4_runtime_prepare_program")
        # alarm_callback has SDK attributes in its signature; retain the whole
        # body and signature verbatim and merely provide those SDK macros.
        callback = source[source.index("static bool IRAM_ATTR alarm_callback"):source.index("static void benchmark_plan")]
        harness = cls.directory / "actual_lifecycle.c"
        import json
        fixture = ('#include ' + json.dumps(str(ROOT / "tests/esp32-p4/fixture_machine.h"), ensure_ascii=False) + '\n'
                   + 'static const char public_machine_fixture_path[]=' + json.dumps(str(ROOT / "src/firmware/Machine.example.ini"), ensure_ascii=False) + ';\n'
                   + 'static char public_machine_ini[P4_SETTINGS_MAX_BYTES+1];\n')
        harness.write_text(PRELUDE.replace("/* lifecycle types */", lifecycle_types(source)) + "\n" + fixture + "\n" + preparation_type + "\n" + callback + "\n" + bodies + "\n" + CASES)
        cls.binary = cls.directory / "lifecycle"
        command = shlex.split(os.environ.get("CC", "cc")) + ["-std=c11", "-O1" if SANITIZE else "-O2", "-g", "-Wall", "-Wextra", "-Werror"]
        if SANITIZE:
            command += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        command += ["-I", str(cls.directory), "-I", str(ROOT / "src/firmware/main"), str(harness), str(ROOT / "src/firmware/main/p4_settings.c"), "-lm", "-o", str(cls.binary)]
        result = subprocess.run(command, cwd=cls.directory, text=True, capture_output=True, timeout=60)
        if result.returncode:
            raise AssertionError("Actual lifecycle C harness failed to compile:\n" + result.stdout + result.stderr)
        cls.policy_binary = cls.directory / "lifecycle-no-boot-inhibit"
        policy_command = command[:-1] + [str(cls.policy_binary), "-DP4_CORE_MOTION_INHIBIT_MASK=14"]
        result = subprocess.run(policy_command, cwd=cls.directory, text=True, capture_output=True, timeout=60)
        if result.returncode:
            raise AssertionError("Actual configurable Core policy harness failed:\n" + result.stdout + result.stderr)


    def run_case(self, case):
        result = subprocess.run([str(self.binary), case], cwd=self.directory, text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("checks passed", result.stdout)

    def test_boot_health_waits_only_for_real_worker_and_accepts_ota_before_start_without_station(self):
        source = MAIN.read_text()
        health = function(source, "health_task")
        self.assertNotIn("vTaskDelay", health)
        self.assertIn("xSemaphoreTake(realtime_initialized,pdMS_TO_TICKS(2000))==pdTRUE", health)
        self.assertLess(health.index("xSemaphoreTake(realtime_initialized"), health.index("esp_ota_get_state_partition"))
        self.assertIn("bool healthy=worker_ready && realtime_task && ethernet_ready", health)
        self.assertLess(health.index("esp_ota_mark_app_valid_cancel_rollback"), health.index("boot_health_complete(healthy)"))
        self.assertNotIn("state.master", health)
        self.assertNotIn("p4_master_", health)
        worker = function(source, "realtime_worker")
        self.assertLess(worker.index("gptimer_enable(timer)"), worker.index("xSemaphoreGive((SemaphoreHandle_t)arg)"))
        self.assertEqual(worker.count("boot_autostart();"), 1)
        self.assertIn("if(!running)boot_autostart();", worker)

    def test_actual_claim_is_available_during_internal_cleanup_but_never_explicit_stop(self): self.run_case("cleanup-maintenance")
    def test_maintenance_owner_survives_repeated_auto_failure_but_not_explicit_stop(self): self.run_case("retry-maintenance")
    def test_direct_automatic_start_allows_maintenance_claim_and_revokes_it_on_success(self): self.run_case("direct-start-maintenance")

    def test_external_di_status_and_one_reset_authorization_preserve_prior_faults(self): self.run_case("di-policy")
    def test_alive_physical_bit_is_not_logical_aux_and_reserved_bits_reject(self): self.run_case("alive-contract")
    def test_op_drive_recovery_keeps_mapping_and_drops_owner_ref_enable(self): self.run_case("op-drive-recover")
    def test_op_drive_timeout_keeps_communication_but_core_stopped(self): self.run_case("op-drive-timeout")
    def test_master_stop_during_op_drive_recovery_wins(self): self.run_case("op-drive-cancel")

    def test_nc_stop_cancels_current_boot_attempt_but_only_master_stop_disarms_service(self): self.run_case("service-restart")

    def test_excluding_boot_from_policy_keeps_detection_but_not_motion_inhibit(self):
        result = subprocess.run([str(self.policy_binary), "core-policy"], cwd=self.directory, text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.run_case("core-policy")

    def test_owner_nc_stop_keeps_healthy_op_monitoring_and_session(self): self.run_case("service-nc-stop")
    def test_disconnected_owner_keeps_hold_and_bus_beyond_the_browser_deadline(self): self.run_case("service-release")
    def test_nc_stop_does_not_close_op_for_unconfigured_presentation(self): self.run_case("service-unconfigured")
    def test_explicit_master_stop_closes_service(self): self.run_case("service-master-stop")
    def test_operator_idle_stop_waiting_for_the_alarm_keeps_the_current_pdo(self): self.run_case("service-idle-hold")
    def test_operator_stop_retains_only_confirmed_idle_hold(self): self.run_case("idle-stop")
    def test_full_stop_arriving_during_nc_stop_wins(self): self.run_case("service-full-during-nc")
    def test_actual_worker_recovers_bus_without_owner_ref_or_output_restore(self): self.run_case("service-reconnect")
    def test_stop_scopes_never_downgrade_full_stop(self): self.run_case("stop-scopes")
    def test_bus_recovery_backoff_whitelist_immutable_episode_and_manual_disable(self): self.run_case("bus-recovery")
    def test_core_event_exact_ack_health_policy_and_native_start_guards(self): self.run_case("core-events")
    def test_nc_soft_save_applies_without_bus_restart_and_geometry_drops_only_reference(self): self.run_case("nc-save")
    def test_nc_sd_and_cpu1_apply_races_preserve_stop_owner_epoch_and_failure_priority(self): self.run_case("nc-save-races")
    def test_nc_soft_save_rejects_nonquiet_stale_or_non_nc_changes_without_storage(self): self.run_case("nc-save-guards")

    def test_start_uses_only_real_commissioning_regardless_of_shadow_diagnostic(self): self.run_case("direct-start-admission")
    def test_first_real_di2_low_latches_inhibit_without_dropping_alive_or_recommissioning(self): self.run_case("direct-start-di2-low")
    def test_direct_start_preserves_stop_fault_epoch_owner_lease_config_and_new_intent_guards(self): self.run_case("direct-start-cancel")
    def test_actual_cpu1_boot_keeps_alive_continuous_without_synthetic_preparation(self): self.run_case("direct-start-worker")

    def test_boot_autostart_requires_completed_health_and_never_claims_or_enables(self): self.run_case("boot-health")
    def test_boot_stop_before_after_health_and_delayed_publication_cannot_restart(self): self.run_case("boot-stop")
    def test_boot_admission_and_queue_failure_are_once_only(self): self.run_case("boot-reject")
    def test_manual_lifecycle_and_reconfigured_epoch_cancel_boot_intent(self): self.run_case("boot-manual-epoch")
    def test_cpu1_boot_path_starts_only_one_zero_output_bus(self): self.run_case("boot-worker")
    def test_first_boot_commissioning_error_does_not_retry(self): self.run_case("boot-start-failure")
    def test_first_boot_bus_fault_does_not_retry(self): self.run_case("boot-bus-failure")
    def test_stop_during_actual_boot_start_wins(self): self.run_case("boot-start-stop")
    def test_compiler_context_is_owned_and_freed_on_every_runtime_path(self): self.run_case("compiler-context")
    def test_stale_workspace_edit_cannot_erase_a_newer_saved_slot(self): self.run_case("workspace-cas")
    def test_stop_cannot_bypass_bootcheck_or_ota_guard(self): self.run_case("boot")
    def test_cpu0_task_lifetime_survives_stop_until_cleanup(self): self.run_case("async")
    def test_cpu0_fixed_sd_plan_benchmark_is_private_stopped_and_independent(self): self.run_case("plan-benchmark")
    def test_ack_and_later_pause_both_execute_in_sequence(self): self.run_case("ordering")
    def test_terminal_detach_waits_for_geometry_and_actual_hold(self): self.run_case("terminal")
    def test_terminal_facts_survive_detach_without_replaying_live_fields(self): self.run_case("terminal-facts")
    def test_stopped_or_reconfigured_compile_cannot_publish_ready(self): self.run_case("compile")
    def test_popped_program_claim_survives_stop_owner_epoch_and_attach_races(self): self.run_case("program-claim")
    def test_expired_touch_vector_is_zeroed_atomically_at_mailbox_pop(self): self.run_case("expired-vector-pop")
    def test_cpu0_producer_is_pinned_through_execution_cancel_and_fault(self): self.run_case("program-producer")
    def test_override_mailbox_binding_and_command_error_never_abort_or_resume_job(self): self.run_case("override-mailbox")
    def test_file_mutation_excludes_prepared_or_active_cpu0_jobs(self): self.run_case("files")
    def test_saved_workspace_waits_for_cpu1_revision_ack(self): self.run_case("workspace")
    def test_no_pending_workspace_never_applies_configuration_or_changes_epoch(self): self.run_case("workspace-no-pending")
    def test_current_shadow_start_keeps_all_physical_staging_disabled(self): self.run_case("valid-shadow-start")
    def test_worker_rejects_old_start_before_accepting_new_attempt(self): self.run_case("late-start-new")
    def test_worker_rechecks_owned_start_lease_at_consumption(self): self.run_case("expired-start")
    def test_worker_rejects_start_published_for_previous_epoch(self): self.run_case("old-epoch-start")
    def test_worker_rejects_start_published_by_previous_owner(self): self.run_case("old-owner-start")
    def test_worker_rechecks_owned_start_lease_after_commissioning(self): self.run_case("expire-during-start")
    def test_stop_during_commissioning_cannot_start_timer_or_new_epoch(self): self.run_case("stop-during-start")
    def test_old_shadow_message_cannot_abort_new_attempt(self): self.run_case("stale-shadow-new")
    def test_shadow_preparation_publication_and_cleanup_are_revision_scoped(self): self.run_case("shadow-revision")
    def test_completed_stop_rejects_late_queued_shadow_start(self): self.run_case("stale-shadow-start")
    def test_failed_machine_save_preserves_validated_ram_and_shadow(self): self.run_case("save-fail")
    def test_failed_recovery_keeps_validated_configuration(self): self.run_case("recovery-fail")
    def test_successful_explicit_recovery_only_queues_reconfiguration(self): self.run_case("recovery-persist")
    def test_live_workspace_storage_failure_preserves_op_reference_and_revision(self): self.run_case("workspace-fail")
    def test_successful_workspace_save_waits_for_revision_without_new_enable(self): self.run_case("workspace-save")
    def test_rejected_persistence_admission_never_reaches_storage(self): self.run_case("persistence-admission")
    def test_normal_start_reinitializes_old_sample_and_epoch(self): self.run_case("restart")
    def test_explicit_recovery_reinitializes_old_sample_and_epoch(self): self.run_case("recover")
    def test_commission_failure_stops_master_and_revokes_permission(self): self.run_case("start-fail")
    def test_missing_timer_tick_stops_and_clears_runtime(self): self.run_case("missed-tick")
    def test_owner_lease_expiry_brakes_jog_without_disabling_drives(self): self.run_case("owner-expiry")
    def test_publication_time_counts_toward_one_ms_budget(self): self.run_case("publication-cost")
    def test_committed_nc_uses_confirmed_off_after_stop_and_preserves_hold_on_disconnect(self): self.run_case("nc-detached")
    def test_file_mutation_keeps_op_alive_and_requires_actual_quiet_pdos(self): self.run_case("files-live")
    def test_reconfigure_reservation_cannot_overwrite_ota_and_stop_or_fault_wins(self): self.run_case("update-reservation")
    def test_ota_accepts_only_quiet_masters_and_waits_for_the_cpu1_stop(self): self.run_case("update-running")
    def test_long_file_transaction_renews_only_its_current_idle_owner(self): self.run_case("update-lease")
    def test_fault_reason_survives_cleanup_and_normal_stop_is_not_a_fault(self): self.run_case("fault-persistence")
    def test_healthy_cycle_has_separate_bus_control_and_publication_times(self): self.run_case("timing-success")
    def test_timing_publication_lock_cost_counts_toward_one_ms_guard(self): self.run_case("timing-lock-cost")
    def test_native_controller_fault_reason_survives_stop_cleanup(self): self.run_case("control-fail")
    def test_control_deadline_failure_is_visible_without_native_fault(self): self.run_case("control-budget")
    def test_first_native_control_fault_is_retained_with_concurrent_overrun(self): self.run_case("control-fail-budget")
    def test_first_native_shadow_fault_is_retained_with_concurrent_overrun(self): self.run_case("shadow-fail-budget")
    def test_shadow_home_and_command_admission_time_survive_failed_cleanup(self): self.run_case("shadow-budget")
    def test_bus_fault_retains_actual_master_cause(self): self.run_case("bus-fail")
    def test_controller_reinitialization_failure_has_runtime_cause(self): self.run_case("reinit-fail")
    def test_shadow_admission_failure_has_runtime_cause(self): self.run_case("shadow-begin-fail")
    def test_timing_history_and_saturated_long_fault_samples_are_retained(self): self.run_case("timing-history")
    def test_first_fresh_cycle_confirms_initial_limits_revision(self): self.run_case("initial-limits")


class PreparationCooperation(unittest.TestCase):
    """Actual CPU0 hook with a deterministic clock/scheduler, no SDK/tasks."""

    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="pipnc-p4-cooperate-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.directory = Path(cls.temporary.name)
        source = MAIN.read_text()
        source = re.sub(r"(?m)^static void preparation_yield\(void\);\n", "", source)
        kind = re.search(r"typedef struct \{uint32_t calls;int64_t last_yield_us;bool initialized;\} PreparationCooperation;", source)
        if not kind:
            raise AssertionError("Missing production cooperation POD")
        bodies = "\n".join(function(source, name) for name in ("preparation_cooperate", "preparation_yield", "json_cooperate"))
        harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
static unsigned checks,reads,delays,core,priority=1;
static bool isr;static int64_t now=10000,delay_us=1000;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"cooperate line%d: %s\n",__LINE__,#x);return 1;}}while(0)
static unsigned xPortGetCoreID(void){return core;}
static bool xPortInIsrContext(void){return isr;}
static unsigned uxTaskPriorityGet(void *task){assert(!task);return priority;}
static int64_t esp_timer_get_time(void){reads++;return now;}
static void vTaskDelay(unsigned ticks){assert(ticks==1&&core==0&&!isr&&priority<4);delays++;now+=delay_us;}
'''
        cases = r'''
static void calls(PreparationCooperation *w,unsigned n){while(n--)preparation_cooperate(w);}
int main(void){
 PreparationCooperation w={0};
 for(unsigned forbidden=0;forbidden<3;forbidden++){
  core=forbidden==0;isr=forbidden==1;priority=forbidden==2?4:1;
  calls(&w,1000);preparation_yield();json_cooperate();CHECK(!reads&&!delays&&!w.calls&&!w.initialized);
 }
 core=0;isr=false;priority=1;
 calls(&w,63);CHECK(!reads&&!delays);calls(&w,1);CHECK(reads==1&&!delays&&w.initialized&&w.last_yield_us==10000);
 now=10999;calls(&w,64);CHECK(reads==2&&!delays);
 now=11000;delay_us=20000;calls(&w,64);CHECK(delays==1&&reads==4&&w.last_yield_us==31000&&now==31000);
 calls(&w,64);CHECK(delays==1&&reads==5); /* Scheduler wait is not charged as CPU0 work. */
 now+=999;calls(&w,64);CHECK(delays==1);now++;calls(&w,64);CHECK(delays==2&&w.last_yield_us==now);
 unsigned saved=delays;now=w.last_yield_us-50;calls(&w,64);CHECK(delays==saved&&w.last_yield_us==now&&w.initialized);
 now=-1;calls(&w,64);CHECK(delays==saved&&!w.initialized);now=0;calls(&w,64);CHECK(w.initialized&&w.last_yield_us==0&&delays==saved);
 w.calls=UINT32_MAX-31U;w.initialized=true;w.last_yield_us=0;now=1000;delay_us=1000;
 reads=delays=0;calls(&w,31);CHECK(w.calls==UINT32_MAX&&!reads&&!delays);calls(&w,1);CHECK(!w.calls&&reads==2&&delays==1&&w.last_yield_us==2000);
 /* A million cheap compiler/JSON cooperation points do not mandate 15625
  * sleeps. Only elapsed work earns a scheduler handoff. */
 w=(PreparationCooperation){0};reads=delays=0;now=5000;calls(&w,1000000);CHECK(reads==15625&&!delays);
 now+=1000;calls(&w,64);CHECK(delays==1&&w.last_yield_us==now);
 /* The real TLS wrapper and JSON wrapper share one per-task budget. */
 reads=delays=0;now=100000;
 for(unsigned i=0;i<63;i++)preparation_yield();CHECK(!reads);json_cooperate();CHECK(reads==1&&!delays);
 now+=1000;for(unsigned i=0;i<64;i++)json_cooperate();CHECK(delays==1&&reads==3);
 priority=4;unsigned old_reads=reads;for(unsigned i=0;i<128;i++)json_cooperate();CHECK(reads==old_reads&&delays==1);
 printf("Actual CPU0 cooperation: %u checks passed\n",checks);return 0;
}
'''
        unit = cls.directory / "cooperate.c"
        unit.write_text(harness + kind[0] + "\n" + bodies + "\n" + cases)
        cls.binary = cls.directory / "cooperate"
        command = shlex.split(os.environ.get("CC", "cc")) + ["-std=c11", "-O1" if SANITIZE else "-O2", "-g", "-Wall", "-Wextra", "-Werror"]
        if SANITIZE:
            command += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        result = subprocess.run(command + [str(unit), "-o", str(cls.binary)], text=True, capture_output=True, timeout=30)
        if result.returncode:
            raise AssertionError(result.stdout + result.stderr)

    def test_actual_hook_time_budget_scope_monotonicity_and_counter_wrap(self):
        result = subprocess.run([str(self.binary)], text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("checks passed", result.stdout)


if __name__ == "__main__":
    if "--sanitize" in sys.argv:
        sys.argv.remove("--sanitize")
        SANITIZE = True
    unittest.main()
