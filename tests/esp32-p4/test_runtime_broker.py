"""Offline regression of the actual production C broker, with no SDK/device.

Function bodies are extracted VERBATIM from p4_main.c at test time, and the
real p4_runtime.h supplies all state/request types. Only locks, clock, random,
queue and task creation are mocked. No duplicate broker implementation exists.

python3 tests/esp32-p4/test_runtime_broker.py -v
python3 tests/esp32-p4/test_runtime_broker.py --sanitize -v
P4_BROKER_SANITIZE=1 python3 -m unittest discover -s tests/esp32-p4 \
    -p test_runtime_broker.py -v
"""
from pathlib import Path
import os
import re
import shlex
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
MAIN = ROOT / "src/firmware/main/p4_main.c"
SANITIZE = os.environ.get("P4_BROKER_SANITIZE") == "1"


def function(source, name):
    """Find one function definition; braces in C strings/comments are ignored."""
    signature = re.compile(r"(?m)^(?:static\s+)?(?:bool|void|unsigned)\s+" + re.escape(name) + r"\s*\(")
    matches = list(signature.finditer(source))
    if len(matches) != 1:
        raise ValueError(f"Expected exactly one definition of {name}")
    start = matches[0].start()
    opening = source.find("{", matches[0].end())
    if opening < 0 or ";" in source[matches[0].end():opening]:
        raise ValueError(f"Missing function body: {name}")
    depth, state, index = 0, "code", opening
    while index < len(source):
        char = source[index]
        after = source[index + 1:index + 2]
        if state == "code":
            if char == "/" and after == "/":
                state, index = "line", index + 1
            elif char == "/" and after == "*":
                state, index = "comment", index + 1
            elif char in "\"'":
                state = char
            elif char == "{":
                depth += 1
            elif char == "}":
                depth -= 1
                if depth == 0:
                    return source[start:index + 1]
        elif state == "line":
            if char == "\n":
                state = "code"
        elif state == "comment":
            if char == "*" and after == "/":
                state, index = "code", index + 1
        elif char == "\\":
            index += 1
        elif char == state:
            state = "code"
        index += 1
    raise ValueError(f"Unbalanced function body: {name}")


def lifecycle_types(source):
    start = source.index("typedef struct {P4Command command;")
    end = source.index("static LifecycleAdmission lifecycle;", start)
    return source[start:end]


PRELUDE = r'''
#include "p4_runtime.h"
#include <assert.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* lifecycle types */
static unsigned checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);abort();}}while(0)
static int lock_depth,state_lock;
#define portENTER_CRITICAL(p) do{(void)(p);CHECK(lock_depth==0);lock_depth++;}while(0)
#define portEXIT_CRITICAL(p) do{(void)(p);CHECK(lock_depth==1);lock_depth--;}while(0)
#define pdTRUE 1
#define pdPASS 1
static P4RuntimeSnapshot state;
static LifecycleAdmission lifecycle;
static BusService bus_service;
static uint32_t lifecycle_highwater,shadow_revision,shadow_worker_revision,shadow_detached_revision;
static bool shadow_preparing;
static char owner_token[33],override_owner[33];
static uint64_t owner_until,client_sequence,request_sequence,command_id,controller_epoch;
static uint64_t preparation_generation,program_generation;
static uint64_t override_epoch,override_id,override_generation,override_revision;
static double override_percent;
static P4Stream *published_stream;
static bool override_begin_pending,program_producer_active,boot_autostart_pending,reconfigure_pending;
static ProgramClaim program_claim;
static struct {bool handed_off;} program;
static P4ControlRequest active_request,pending_request,event_ack_request;
static bool have_request,request_pending,event_ack_pending;
static bool touch_input_limited;static uint64_t touch_input_until_us,touch_jog_until_us[3];
static atomic_uint stop_requested;
static atomic_uint alarm_max_lateness;
static uint32_t p4_raw_drops(void){return 0;}
static int64_t mock_now;
static uint32_t entropy_seed=1;
static unsigned queued,tasks;
static LifecycleCommand last_queued;static void *task_argument;
static void (*queue_hook)(void);static bool queue_fail,create_fail;
static int command_queue;
static void *commands=&command_queue;
static int64_t esp_timer_get_time(void){return mock_now;}
void p4_stream_cancel(P4Stream *stream){CHECK(stream&&lock_depth==1);}
static void esp_fill_random(void *out,size_t size){
    unsigned char *bytes=out;for(size_t i=0;i<size;i++){entropy_seed=entropy_seed*1664525U+1013904223U;bytes[i]=(unsigned char)(entropy_seed>>24);}
}
static void shadow_prepare_task(void *arg){(void)arg;}
static int xTaskCreatePinnedToCore(void(*fn)(void*),const char *name,unsigned stack,void *arg,unsigned priority,void *handle,int core){
    (void)name;(void)handle;CHECK(fn==shadow_prepare_task&&stack>=4096&&priority>0&&core==0);task_argument=arg;tasks++;return create_fail?0:pdPASS;
}
static int xQueueSend(void *queue,const void *item,unsigned wait){CHECK(queue==commands&&item&&wait==0);last_queued=*(const LifecycleCommand*)item;queued++;if(queue_hook)queue_hook();return queue_fail?0:pdTRUE;}
static P4MachineSettings machine;
'''


CASES = r'''
static char token[33];PipNcDiagnostic error={0};
static void reset(void){
    /* Every broker case exercises the production path with no synthetic pass. */
    state=(P4RuntimeSnapshot){.mode=P4_RUNNING,.boot_verified=true,.ethernet_ready=true,.machine_config_valid=true,.control_configured=true,.shadow_passed=false,.program_id=77};
    state.stored_limits_revision=1;state.master=(P4MasterSnapshot){.state=P4_MASTER_OPERATIONAL,.opened=true,.mapped=true,.inputs_valid=true,.di_valid=true,.digital_inputs=3,.link_up=true,.last_wkc=P4_MASTER_EXPECTED_WKC,.aggregate_al_state=8,.sample_time_us=1000000};
    state.control.configured=true;state.control.epoch=7;state.control.sample_us=1000000;state.control.limits_revision=1;owner_token[0]=token[0]=error.id=0;
    owner_until=client_sequence=request_sequence=0;command_id=20;controller_epoch=7;
    have_request=request_pending=event_ack_pending=false;clear_touch_input_locked();atomic_store(&stop_requested,false);
    bus_service=(BusService){.armed=true,.revision=1,.next_event_id=2};
    preparation_generation=0;published_stream=NULL;override_begin_pending=program_producer_active=reconfigure_pending=false;
    active_request=(P4ControlRequest){0};pending_request=(P4ControlRequest){0};event_ack_request=(P4ControlRequest){0};
    mock_now=1000000;queued=tasks=0;CHECK(lock_depth==0);
    memset(&lifecycle,0,sizeof(lifecycle));lifecycle_highwater=shadow_revision=shadow_worker_revision=0;shadow_preparing=false;
    last_queued=(LifecycleCommand){0};task_argument=NULL;queue_hook=NULL;queue_fail=create_fail=false;
}
static void acquire(void){CHECK(p4_runtime_acquire("synthetic-owner",token,&error));CHECK(strlen(token)==32&&token_matches(token));}
static P4ControlRequest choice(int mode){return (P4ControlRequest){.epoch=7,.mode=mode,.axis=(mode==P4_CONTROL_VELOCITY||mode==P4_CONTROL_ABSOLUTE)?1:-1,
    .id=0,.target_count=128001,.velocity_mm_s=5.,.speed_mm_s=5.,.acceleration=20.,.deceleration=10.,.aux_mask=0};}
static bool send(P4ControlRequest *request){state.control.sample_us=(uint64_t)mock_now;return p4_runtime_control(token,client_sequence+1,request,false,false,&error);}
static bool renew(void){return p4_runtime_control(token,client_sequence+1,NULL,true,false,&error);}
static bool same_request(const P4ControlRequest *a,const P4ControlRequest *b){
    return a->epoch==b->epoch&&a->sequence==b->sequence&&a->id==b->id&&a->deadline_us==b->deadline_us&&a->mode==b->mode&&a->axis==b->axis&&
        a->target_count==b->target_count&&a->velocity_mm_s==b->velocity_mm_s&&a->speed_mm_s==b->speed_mm_s&&
        a->acceleration==b->acceleration&&a->deceleration==b->deceleration&&a->aux_mask==b->aux_mask&&a->pause==b->pause&&
        a->event_index==b->event_index&&a->event_nonce==b->event_nonce;
}
static void owner_case(void){
    reset();CHECK(!token_matches(NULL)&&!token_matches(""));acquire();CHECK(state.owner_active&&!strcmp(state.owner_name,"synthetic-owner"));
    char other[33],before[33];memcpy(before,token,sizeof(before));
    CHECK(!p4_runtime_acquire("second",other,&error));CHECK(token_matches(before));
    mock_now=(int64_t)owner_until+1;CHECK(p4_runtime_acquire("second",other,&error));CHECK(!token_matches(before)&&token_matches(other));
    CHECK(client_sequence==0&&!have_request&&!request_pending);
    reset();state.boot_verified=false;CHECK(!p4_runtime_acquire("unready",token,&error));
}
static void acquire_epoch_case(void){
    reset();state.mode=P4_IDLE;state.controller_epoch=controller_epoch;
    CHECK(!p4_runtime_acquire_checked("old-ui",controller_epoch-1,token,&error));CHECK(error.id==PIPNC_DIAG_RUNTIME_21134);
    CHECK(!p4_runtime_acquire_checked("missing-epoch",0,token,&error));CHECK(error.id==PIPNC_DIAG_RUNTIME_21133);
    CHECK(!owner_token[0]&&!token[0]&&!state.owner_active&&!atomic_load(&stop_requested)&&!queued&&!tasks);
    CHECK(p4_runtime_acquire_checked("current-ui",controller_epoch,token,&error));
    char before[33];memcpy(before,owner_token,33);uint64_t until=owner_until;
    mock_now=(int64_t)owner_until+1;state.control.enable_mask=7;
    CHECK(!p4_runtime_acquire_checked("stale-ui",controller_epoch-1,(char[33]){0},&error));
    CHECK(!memcmp(before,owner_token,33)&&owner_until==until&&!atomic_load(&stop_requested));
    P4RuntimeSnapshot copy;uint64_t expiry=owner_until;
    p4_runtime_snapshot(&copy);CHECK(!copy.owner_active&&state.owner_active&&owner_until==expiry&&!atomic_load(&stop_requested));
    mock_now=(int64_t)expiry-1;p4_runtime_snapshot(&copy);CHECK(copy.owner_active&&owner_until==expiry);
    const P4Mode blocked[]={P4_BOOTCHECK,P4_STARTING,P4_CONFIGURING,P4_UPDATING,P4_STOPPING,P4_SHADOW,P4_RECOVERING,P4_BENCHMARK};
    for(unsigned i=0;i<sizeof(blocked)/sizeof(*blocked);i++){
        reset();state.mode=blocked[i];CHECK(!p4_runtime_acquire_checked("busy",controller_epoch,token,&error));
        CHECK(!owner_token[0]&&!state.owner_active&&!atomic_load(&stop_requested));
    }
    for(unsigned i=0;i<2;i++){
        reset();state.mode=P4_IDLE;state.shadow_active=i==0;state.benchmark_active=i==1;
        CHECK(!p4_runtime_acquire_checked("retiring",controller_epoch,token,&error)&&!owner_token[0]);
    }
    reset();state.mode=P4_IDLE;state.nc_config_saving=true;
    CHECK(!p4_runtime_acquire_checked("after-stop-but-still-saving",controller_epoch,token,&error));
    CHECK(!owner_token[0]&&!token[0]&&!atomic_load(&stop_requested));
    state.nc_config_saving=false;reconfigure_pending=true;
    CHECK(!p4_runtime_acquire_checked("after-write-before-apply",controller_epoch,token,&error));
    CHECK(!owner_token[0]&&!token[0]&&!atomic_load(&stop_requested));
}

static void automatic_claim_fixture(bool automatic,bool owned){
 reset();state.mode=P4_STARTING;lifecycle_highwater=12;
 lifecycle=(LifecycleAdmission){.message={P4_START,12},.epoch=7,.owned=owned,.automatic_service=automatic};
}
static void maintenance_claim_case(void){
 automatic_claim_fixture(true,false);P4RuntimeSnapshot view;p4_runtime_snapshot(&view);CHECK(view.maintenance_available);
 uint64_t generation=preparation_generation;acquire();CHECK(state.maintenance_owner&&lifecycle.message.revision==12&&preparation_generation==generation);
 char original[33];memcpy(original,token,sizeof(original));
 /* The exact automatic START reservation remains valid across a maintenance
  * claim; this never authorizes an NC request during real commissioning. */
 mock_now+=100000;CHECK(renew()&&!request_pending&&!have_request);
 p4_runtime_snapshot(&view);CHECK(view.owner_active&&view.maintenance_owner&&!view.maintenance_available);
 P4ControlRequest move=choice(P4_CONTROL_HOME);CHECK(!send(&move)&&!request_pending);
 CHECK(lifecycle.automatic_service&&lifecycle.message.revision==12);
 mock_now=(int64_t)owner_until+1;
 CHECK(p4_runtime_acquire_checked("replacement-maintenance",7,token,&error)&&strcmp(token,original));
 p4_runtime_release(original);CHECK(!atomic_load(&stop_requested)&&lifecycle.message.revision==12);
 p4_runtime_release(token);CHECK(!atomic_load(&stop_requested)&&!owner_token[0]&&!state.maintenance_owner&&lifecycle.message.revision==12);
 for(unsigned kind=0;kind<2;kind++){
  automatic_claim_fixture(false,kind!=0);p4_runtime_snapshot(&view);CHECK(!view.maintenance_available);
  CHECK(!p4_runtime_acquire_checked("not-an-auto-service",7,token,&error)&&lifecycle.message.revision==12&&!owner_token[0]);
 }
 /* A standalone manual Shadow must not be mistaken for the productive service. */
 automatic_claim_fixture(false,false);state.mode=P4_SHADOW;state.shadow_active=true;lifecycle.message.command=P4_RUN_SHADOW;
 p4_runtime_snapshot(&view);CHECK(!view.maintenance_available&&!p4_runtime_acquire_checked("manual-shadow",7,token,&error));
 automatic_claim_fixture(true,false);CHECK(!p4_runtime_acquire_checked("stale",6,token,&error)&&!owner_token[0]&&lifecycle.message.revision==12);
 state.nc_config_saving=true;p4_runtime_snapshot(&view);CHECK(!view.maintenance_available&&!p4_runtime_acquire_checked("saving",7,token,&error));
 reset();acquire();state.maintenance_owner=true;move=choice(P4_CONTROL_HOME);CHECK(send(&move)&&!state.maintenance_owner);
}

static void owned_lifecycle_case(void){
    for(unsigned shadow=0;shadow<2;shadow++){
        reset();state.mode=P4_IDLE;acquire();P4Command cmd=shadow?P4_RUN_SHADOW:P4_START;
        CHECK(!p4_runtime_owned_command("old-owner",7,cmd,&error));
        CHECK(!p4_runtime_owned_command(token,6,cmd,&error)&&!queued&&!tasks&&state.mode==P4_IDLE);
        owner_until=(uint64_t)mock_now;CHECK(!p4_runtime_owned_command(token,7,cmd,&error));
        owner_until=(uint64_t)mock_now+2000000;
        CHECK(!p4_runtime_owned_command(token,7,P4_STOP,&error)&&!atomic_load(&stop_requested));
        CHECK(p4_runtime_owned_command(token,7,cmd,&error)&&lifecycle.message.revision==1&&lifecycle.owned&&lifecycle.epoch==7);
        CHECK(!strcmp(lifecycle.owner,token));
        CHECK(shadow?(tasks==1&&(uintptr_t)task_argument==1&&shadow_revision==1):(queued==1&&last_queued.revision==1));
        portENTER_CRITICAL(&state_lock);CHECK(lifecycle_current_locked(lifecycle.message));portEXIT_CRITICAL(&state_lock);
        mock_now=(int64_t)owner_until;portENTER_CRITICAL(&state_lock);CHECK(!lifecycle_current_locked(lifecycle.message));portEXIT_CRITICAL(&state_lock);
        CHECK(p4_runtime_command(P4_STOP,&error)&&!lifecycle.message.revision);
    }
    reset();state.mode=P4_IDLE;CHECK(p4_runtime_command(P4_START,&error)&&queued==1&&!lifecycle.owned);
    reset();state.mode=P4_IDLE;CHECK(p4_runtime_command(P4_RUN_SHADOW,&error)&&tasks==1&&!lifecycle.owned);
    reset();state.mode=P4_IDLE;acquire();lifecycle_highwater=UINT32_MAX;
    CHECK(!p4_runtime_owned_command(token,7,P4_START,&error)&&!queued&&state.mode==P4_IDLE);
}
static LifecycleCommand old_publication,new_publication;
static void replace_during_publication(void){
    queue_hook=NULL;old_publication=last_queued;
    CHECK(p4_runtime_command(P4_STOP,&error));
    /* The worker has completed STOP before the delayed publisher returns. */
    state.mode=P4_IDLE;atomic_store(&stop_requested,false);acquire();
    CHECK(p4_runtime_owned_command(token,7,P4_START,&error));new_publication=last_queued;
    queue_fail=true; /* old publisher failure must not roll back the new start */
}
static void lifecycle_publication_race_case(void){
    reset();state.mode=P4_IDLE;acquire();queue_hook=replace_during_publication;
    CHECK(!p4_runtime_owned_command(token,7,P4_START,&error));
    CHECK(old_publication.revision==1&&new_publication.revision==2&&state.mode==P4_STARTING&&state.owner_active);
    portENTER_CRITICAL(&state_lock);
    CHECK(!lifecycle_current_locked(old_publication)&&lifecycle_current_locked(new_publication));
    lifecycle_withdraw_locked(old_publication);CHECK(lifecycle_current_locked(new_publication));
    portEXIT_CRITICAL(&state_lock);
    CHECK(!atomic_load(&stop_requested));
}
static void expired_owner_case(void){
    for(unsigned kind=0;kind<3;kind++){
        reset();acquire();
        P4ControlRequest r=choice(kind==0?P4_CONTROL_VELOCITY:kind==1?P4_CONTROL_HOME:P4_CONTROL_AUX);
        if(kind==2)r.aux_mask=3;
        CHECK(send(&r));P4ControlRequest accepted=active_request;
        mock_now=(int64_t)owner_until;char next[33];
        if(kind==0){
            CHECK(!p4_runtime_acquire("new",next,&error)&&!owner_token[0]);
            CHECK(have_request&&request_pending&&active_request.id==accepted.id&&active_request.velocity_mm_s==0.);
            request_pending=false;state.control.mode=P4_CONTROL_HOLD;
        }
        CHECK(p4_runtime_acquire("new",next,&error)&&!atomic_load(&stop_requested)&&state.mode==P4_RUNNING);
        CHECK(!p4_runtime_owned(token));memcpy(token,next,33);CHECK(renew());
        if(kind!=0)CHECK(request_pending&&same_request(&accepted,&pending_request));
    }
}
static void id_case(void){
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_HOME);CHECK(send(&r));CHECK(pending_request.id==21&&command_id==21);
    r=choice(P4_CONTROL_HOLD);CHECK(send(&r));CHECK(pending_request.id==0&&command_id==21);
    r=choice(P4_CONTROL_AUX);CHECK(send(&r));CHECK(pending_request.id==0&&command_id==21);
    r=choice(P4_CONTROL_VELOCITY);CHECK(send(&r));CHECK(pending_request.id==22&&command_id==22);
    r=choice(P4_CONTROL_ABSOLUTE);CHECK(send(&r));CHECK(pending_request.id==23&&command_id==23);
    CHECK(pending_request.epoch==7&&pending_request.sequence==5);
}
static void jog_updates_case(void){
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_VELOCITY);CHECK(send(&r));
    r.id=active_request.id;r.velocity_mm_s=10.;CHECK(send(&r));CHECK(active_request.id==21&&command_id==21&&active_request.velocity_mm_s==10.);
    r.axis=2;CHECK(!send(&r));r.axis=1;r.acceleration=21.;CHECK(!send(&r));r.acceleration=20.;
    r.id=20;CHECK(!send(&r));r.id=21;CHECK(p4_runtime_control(token,client_sequence+1,NULL,false,true,&error));
    CHECK(!send(&r)&&active_request.velocity_mm_s==0.);
    r=choice(P4_CONTROL_ABSOLUTE);r.id=21;CHECK(!send(&r));
}
static void sequence_epoch_case(void){
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_ABSOLUTE);CHECK(send(&r));
    P4ControlRequest accepted=pending_request;uint64_t lease=owner_until,seq=client_sequence;
    CHECK(!p4_runtime_control(token,seq,&r,false,false,&error));CHECK(error.id==PIPNC_DIAG_RUNTIME_21132);CHECK(same_request(&accepted,&pending_request)&&owner_until==lease);
    CHECK(!p4_runtime_control(token,0,&r,false,false,&error));
    CHECK(!p4_runtime_control("different",seq+1,&r,false,false,&error));
    r.epoch=6;CHECK(!send(&r));r.epoch=8;CHECK(!send(&r));CHECK(same_request(&accepted,&pending_request));
    r.epoch=7;CHECK(p4_runtime_control(token,100,&r,false,false,&error));CHECK(client_sequence==100&&pending_request.sequence==accepted.sequence+1);
}
static void payload_deadline_case(void){
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_ABSOLUTE);r.aux_mask=2;CHECK(send(&r));
    P4ControlRequest saved=active_request;
    CHECK(saved.target_count==128001&&saved.id==21&&saved.deadline_us==(uint64_t)mock_now+240000&&saved.deadline_us-(uint64_t)mock_now<=P4_CONTROL_LEASE_US);
    mock_now+=50000;P4ControlRequest altered=r;altered.target_count=999;altered.speed_mm_s=90.;altered.aux_mask=3;
    CHECK(p4_runtime_control(token,client_sequence+1,&altered,true,false,&error));
    CHECK(active_request.target_count==saved.target_count&&active_request.speed_mm_s==saved.speed_mm_s&&active_request.id==saved.id&&active_request.aux_mask==2);
    CHECK(same_request(&active_request,&saved)&&same_request(&pending_request,&saved));
    saved=active_request;CHECK(!p4_runtime_control(token,client_sequence+1,NULL,false,true,&error));CHECK(same_request(&saved,&active_request));
}
static void release_stop_case(void){
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_VELOCITY);CHECK(send(&r));uint64_t id=active_request.id;
    mock_now+=50000;CHECK(renew());CHECK(active_request.velocity_mm_s==5.&&active_request.id==id);
    state.control.sample_us=(uint64_t)mock_now;
    CHECK(p4_runtime_control(token,client_sequence+1,NULL,false,true,&error));
    CHECK(active_request.velocity_mm_s==0.&&active_request.axis==1&&active_request.id==id&&active_request.acceleration==20.&&active_request.deceleration==10.);
    mock_now+=50000;CHECK(renew());CHECK(active_request.velocity_mm_s==0.&&pending_request.id==id);
    const uint64_t lease=owner_until;
    event_ack_pending=true;p4_runtime_stop(token,controller_epoch);CHECK(atomic_load(&stop_requested));
    CHECK(!have_request&&!request_pending&&!event_ack_pending&&p4_runtime_owned(token)&&owner_until==lease);
    CHECK(!send(&r)&&!request_pending);CHECK(!renew());CHECK(!request_pending);
    CHECK(p4_runtime_command(P4_STOP,&error)&&!owner_token[0]); /* STOP from another session remains available. */
    CHECK(queued==0); /* STOP has its separate immediate flag, not a full queue. */
}
static void program_ids_case(void){
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_PROGRAM);r.id=76;request_pending=false;
    CHECK(!send(&r)&&!request_pending&&!have_request);r.id=0;CHECK(!send(&r)&&!request_pending);
    r.id=77;CHECK(send(&r));CHECK(active_request.id==77&&pending_request.id==77&&command_id==20);
    request_pending=false;r.mode=P4_CONTROL_EVENT_ACK;r.event_index=3;r.event_nonce=123;r.id=76;
    CHECK(!send(&r)&&!request_pending&&!event_ack_pending);CHECK(active_request.mode==P4_CONTROL_PROGRAM&&active_request.id==77);
}
static void ack_channel_case(void){
    reset();acquire();P4ControlRequest run=choice(P4_CONTROL_PROGRAM);run.id=77;run.pause=true;CHECK(send(&run));request_pending=false;
    state.control.program_id=77;state.control.program_active=state.control.program_paused=true;
    state.control.event_index=4;state.control.event_nonce=1234567;state.control.enable_mask=state.control.reference_mask=7;
    P4ControlRequest ack=choice(P4_CONTROL_EVENT_ACK);ack.id=77;ack.event_index=4;ack.event_nonce=1234567;
    CHECK(send(&ack));CHECK(event_ack_pending&&event_ack_request.mode==P4_CONTROL_EVENT_ACK&&event_ack_request.id==77&&event_ack_request.event_index==4&&event_ack_request.event_nonce==1234567);
    P4ControlRequest exact_ack=event_ack_request;CHECK(active_request.mode==P4_CONTROL_PROGRAM&&active_request.id==77&&!active_request.pause);
    mock_now+=50000;CHECK(renew());CHECK(!request_pending&&pending_request.mode==P4_CONTROL_PROGRAM);
    CHECK(event_ack_pending&&same_request(&exact_ack,&event_ack_request));
    ack.id=76;CHECK(!send(&ack));CHECK(event_ack_pending&&same_request(&exact_ack,&event_ack_request));
    p4_runtime_release("wrong-owner");CHECK(!atomic_load(&stop_requested));p4_runtime_release(token);
    CHECK(!atomic_load(&stop_requested)&&event_ack_pending&&!request_pending&&have_request);
}
static void gates_case(void){
    const P4Mode lease_only[]={P4_IDLE,P4_FAULT,P4_STARTING,P4_SHADOW,P4_UPDATING};
    for(unsigned i=0;i<sizeof(lease_only)/sizeof(*lease_only);i++){
        reset();acquire();state.mode=lease_only[i];mock_now+=100000;
        const uint64_t before=owner_until;
        CHECK(renew()&&owner_until>before);
        CHECK(!have_request&&!request_pending&&!event_ack_pending&&request_sequence==0&&command_id==20);
        P4ControlRequest move=choice(P4_CONTROL_HOME);
        CHECK(!send(&move)&&!have_request&&!request_pending);
    }
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_HOME);CHECK(!state.shadow_passed&&send(&r)&&have_request&&request_pending);
    reset();acquire();r=choice(P4_CONTROL_HOME);state.control_configured=false;CHECK(!send(&r)&&!have_request);
    state.control_configured=true;state.program_preparing=true;CHECK(!send(&r)&&!have_request);
    state.program_preparing=false;CHECK(send(&r));state.program_preparing=true;CHECK(renew());
    state.program_preparing=false;state.mode=P4_CONFIGURING;CHECK(renew()); /* Existing owner lease may be renewed, never a new move. */
    CHECK(!send(&r));mock_now=(int64_t)owner_until;CHECK(!renew());
}
static void freshness_case(void){
    for(unsigned kind=0;kind<4;kind++){
        reset();acquire();P4ControlRequest r=choice(P4_CONTROL_HOME);
        if(kind==0)state.control.sample_us=0;
        if(kind==1)state.control.sample_us=(uint64_t)mock_now+1;
        if(kind==2)state.control.sample_us=(uint64_t)mock_now-10001;
        if(kind==3)state.control.limits_revision=0;
        CHECK(!p4_runtime_control(token,1,&r,false,false,&error));CHECK(!have_request&&!request_pending&&!event_ack_pending&&command_id==20);
    }
    reset();acquire();P4ControlRequest r=choice(P4_CONTROL_HOME);state.control.sample_us=(uint64_t)mock_now-10000;
    CHECK(p4_runtime_control(token,1,&r,false,false,&error));CHECK(pending_request.id==21);
}
static void touch_deadline_case(void){
    reset();acquire();CHECK(p4_runtime_owned(token)&&!p4_runtime_owned("other"));
    P4ControlRequest r=choice(P4_CONTROL_VELOCITY);uint64_t id=0,until=(uint64_t)mock_now+100000;
    CHECK(!p4_runtime_touch_control(token,1,&r,until+1,&id,&error)&&!have_request);
    CHECK(!p4_runtime_touch_control(token,1,&r,(uint64_t)mock_now,&id,&error)&&!have_request);
    CHECK(p4_runtime_touch_control(token,1,&r,until,&id,&error));
    CHECK(id==21&&touch_input_limited&&touch_input_until_us==until&&active_request.velocity_mm_s==5.);
    mock_now+=50000;CHECK(renew());CHECK(touch_input_until_us==until&&active_request.velocity_mm_s==5.);
    expire_manual_locked((uint64_t)mock_now);CHECK(active_request.velocity_mm_s==5.);
    /* The full raw input lifetime is available. CPU1 brakes at expiry. */
    mock_now+=49999;expire_manual_locked((uint64_t)mock_now);CHECK(active_request.velocity_mm_s==5.);
    mock_now++;uint64_t previous=request_sequence;expire_manual_locked((uint64_t)mock_now);
    CHECK(active_request.id==id&&active_request.velocity_mm_s==0.&&pending_request.velocity_mm_s==0.&&request_pending);
    CHECK(request_sequence==previous+1&&!touch_input_limited&&!touch_input_until_us);
    expire_manual_locked((uint64_t)mock_now);CHECK(request_sequence==previous+1);CHECK(renew()&&active_request.velocity_mm_s==0.);
    /* A fresh grant cannot re-arm an already released native ID. */
    r.id=id;state.control.sample_us=(uint64_t)mock_now;
    CHECK(!p4_runtime_touch_control(token,client_sequence+1,&r,(uint64_t)mock_now+100000,&id,&error));
    CHECK(active_request.velocity_mm_s==0.);
    p4_runtime_release(token);CHECK(!touch_input_limited&&have_request&&active_request.velocity_mm_s==0.&&!p4_runtime_owned(token));
    /* The runtime deadline applies even when the UI/CPU0 is entirely stalled. */
    reset();acquire();r=choice(P4_CONTROL_VELOCITY);until=(uint64_t)mock_now+100000;
    CHECK(p4_runtime_touch_control(token,1,&r,until,&id,&error));
    mock_now+=200000;expire_manual_locked((uint64_t)mock_now);CHECK(active_request.velocity_mm_s==0.&&active_request.id==id);
    CHECK(active_request.deadline_us==(uint64_t)mock_now+240000);
    reset();acquire();r=choice(P4_CONTROL_VELOCITY);until=(uint64_t)mock_now+20000;
    CHECK(p4_runtime_touch_control(token,1,&r,until,&id,&error)&&active_request.velocity_mm_s==5.);
    mock_now+=20000;expire_manual_locked((uint64_t)mock_now);CHECK(active_request.velocity_mm_s==0.);
}
static void handwheel_lease_case(void){
    reset();acquire();
    P4ControlRequest r=choice(P4_CONTROL_VELOCITY);
    r.wheel_action=P4_WHEEL_TRACK;r.wheel_grip=1;r.wheel_p=5.;r.wheel_displacement_mm=1.;r.velocity_mm_s=0.;
    uint64_t id=0,until=(uint64_t)mock_now+100000;
    CHECK(p4_runtime_touch_control(token,1,&r,until,&id,&error)&&p4_wheel_armed(&active_request));
    CHECK(id==21&&!touch_input_limited&&active_request.wheel_input_until_us==until);
    uint64_t update=active_request.wheel_update;
    mock_now+=120000;expire_manual_locked((uint64_t)mock_now);CHECK(active_request.wheel_action==P4_WHEEL_TRACK);
    CHECK(renew()&&active_request.wheel_update==update&&active_request.deadline_us==(uint64_t)mock_now+240000);
    mock_now+=210000;expire_manual_locked((uint64_t)mock_now);
    CHECK(active_request.wheel_action==P4_WHEEL_BRAKE&&active_request.id==id&&request_pending);
    r.id=id;state.control.sample_us=(uint64_t)mock_now;
    CHECK(!p4_runtime_touch_control(token,client_sequence+1,&r,(uint64_t)mock_now+100000,&id,&error));
    CHECK(active_request.wheel_action==P4_WHEEL_BRAKE);

    reset();acquire();
    r.id=0;
    CHECK(p4_runtime_touch_control(token,1,&r,(uint64_t)mock_now+100000,&id,&error));
    p4_runtime_release(token);
    CHECK(active_request.wheel_action==P4_WHEEL_BRAKE&&!p4_runtime_owned(token));
}
static void vector_hold(void){
    state.control.mode=P4_CONTROL_HOLD;state.control.reference_mask=state.control.enable_mask=7;
    for(unsigned a=0;a<3;a++){
        machine.axis[a].max_speed=10.;
        state.control.output.control[a]=state.master.outputs[1+8*a+4]=5;
    }
}
static void vector_jog_case(void){
    reset();acquire();vector_hold();
    P4ControlRequest r={.epoch=7,.mode=P4_CONTROL_JOG,.axis=-1,.jog_velocity_mm_s={4.,0.,0.}};
    uint64_t id;
    CHECK(p4_runtime_jog_control(token,1,&r,&id,&error)&&id==21&&request_pending);
    request_pending=false; /* CPU1 popped the vector, but HOLD is still the published snapshot. */
    P4ControlRequest move=choice(P4_CONTROL_ABSOLUTE);
    CHECK(jog_in_progress_locked()&&!operator_stop_can_hold_locked((uint64_t)mock_now)&&!send(&move));
    r.jog_velocity_mm_s[1]=-5.;
    CHECK(p4_runtime_jog_control(token,client_sequence+1,&r,&id,&error)&&id==22);
    CHECK(active_request.jog_velocity_mm_s[0]==4.&&active_request.jog_velocity_mm_s[1]==-5.);
    state.control.mode=P4_CONTROL_JOG;state.control.jog_mask=3;state.control.command_id=id;
    request_pending=false;
    r.jog_velocity_mm_s[0]=0.;
    CHECK(p4_runtime_jog_control(token,client_sequence+1,&r,&id,&error)&&id==23&&active_request.jog_velocity_mm_s[1]==-5.);
    r.jog_velocity_mm_s[0]=-4.;
    CHECK(!p4_runtime_jog_control(token,client_sequence+1,&r,&id,&error)); /* X still decelerates. */
    state.control.jog_mask=2;state.control.command_id=23;
    CHECK(p4_runtime_jog_control(token,client_sequence+1,&r,&id,&error)&&id==24);
    p4_runtime_release(token);
    CHECK(active_request.mode==P4_CONTROL_JOG&&active_request.id==25&&
          !manual_request_driving(&active_request)&&!p4_runtime_owned(token));

    reset();acquire();vector_hold();
    CHECK(p4_runtime_jog_control(token,1,&r,&id,&error));
    mock_now+=211000;CHECK(renew()); /* A late heartbeat cannot renew the drive vector. */
    CHECK(active_request.mode==P4_CONTROL_JOG&&active_request.id>id&&!manual_request_driving(&active_request));
    CHECK(renew()&&!manual_request_driving(&active_request));
}
static void vector_touch_case(void){
    reset();acquire();vector_hold();
    P4ControlRequest r={.epoch=7,.mode=P4_CONTROL_JOG,.axis=-1,.jog_touch=true,.jog_velocity_mm_s={4.,5.,0.}};
    uint64_t id;CHECK(!send(&r)); /* The short touch lease is mandatory. */
    r.jog_velocity_mm_s[2]=1.;
    CHECK(!p4_runtime_touch_control(token,client_sequence+1,&r,(uint64_t)mock_now+100000,&id,&error));
    r.jog_velocity_mm_s[2]=0.;
    const uint64_t deadline=(uint64_t)mock_now+100000;
    CHECK(p4_runtime_touch_control(token,client_sequence+1,&r,deadline,&id,&error)&&id==21);
    CHECK(touch_input_limited&&touch_input_until_us==deadline);
    state.control.mode=P4_CONTROL_JOG;state.control.jog_touch=true;state.control.jog_mask=3;state.control.command_id=id;
    r.jog_touch=false;CHECK(!send(&r)); /* A MAN press cannot replace the active XY grip. */
    mock_now+=50000;CHECK(renew()&&touch_input_until_us==deadline);
    mock_now+=50000;expire_manual_locked((uint64_t)mock_now);
    CHECK(active_request.jog_touch&&active_request.id>id&&!manual_request_driving(&active_request));
    CHECK(renew()&&!manual_request_driving(&active_request));

    reset();acquire();vector_hold();
    r.jog_touch=true;r.jog_velocity_mm_s[1]=0.;
    CHECK(p4_runtime_touch_control(token,1,&r,(uint64_t)mock_now+100000,&id,&error));
    state.control.mode=P4_CONTROL_JOG;state.control.jog_touch=true;state.control.jog_mask=1;state.control.command_id=id;
    state.control.jog_touch_hold_pending=2;state.master.outputs[1+8+4]=1;
    r.jog_velocity_mm_s[1]=5.;
    CHECK(p4_runtime_touch_control(token,2,&r,(uint64_t)mock_now+100000,&id,&error)&&id==22);
}
static void touch_pads_lease_case(void){
    reset();acquire();vector_hold();
    P4ControlRequest r={.epoch=7,.mode=P4_CONTROL_JOG,.axis=-1,.jog_touch=true,.jog_velocity_mm_s={4.,5.,-3.}};
    uint64_t id;
    uint64_t until[3]={(uint64_t)mock_now+20000,(uint64_t)mock_now+30000,(uint64_t)mock_now+50000};
    CHECK(p4_runtime_touch_jog_control(token,1,&r,until,&id,&error)&&id==21);
    CHECK(memcmp(until,touch_jog_until_us,sizeof(until))==0);
    state.control.mode=P4_CONTROL_JOG;state.control.jog_touch=true;state.control.jog_mask=7;state.control.command_id=id;
    mock_now+=20000;
    CHECK(renew()&&active_request.id>id&&active_request.jog_velocity_mm_s[0]==0.);
    CHECK(active_request.jog_velocity_mm_s[1]==5.&&active_request.jog_velocity_mm_s[2]==-3.);
    CHECK(!touch_jog_until_us[0]&&touch_jog_until_us[1]==until[1]&&touch_jog_until_us[2]==until[2]);
    /* A fresh Z sample can race the timeout of a cached sphere component. */
    until[2]=(uint64_t)mock_now+90000;
    state.master.sample_time_us=state.control.sample_us=(uint64_t)mock_now;
    CHECK(p4_runtime_touch_jog_control(token,client_sequence+1,&r,until,&id,&error));
    CHECK(!active_request.jog_velocity_mm_s[0]&&active_request.jog_velocity_mm_s[2]==-3.&&touch_jog_until_us[2]==until[2]);
    until[2]=(uint64_t)mock_now+100001;
    CHECK(!p4_runtime_touch_jog_control(token,client_sequence+1,&r,until,&id,&error)&&active_request.id==id);
    mock_now+=10000;expire_manual_locked((uint64_t)mock_now);
    CHECK(active_request.id>id&&!active_request.jog_velocity_mm_s[1]&&active_request.jog_velocity_mm_s[2]==-3.);
    p4_runtime_release(token);
    CHECK(!manual_request_driving(&active_request)&&!touch_jog_until_us[2]);
}
int main(int argc,char **argv){
    CHECK(argc==2);
    if(!strcmp(argv[1],"vector-jog"))vector_jog_case();
    else if(!strcmp(argv[1],"vector-touch"))vector_touch_case();
    else if(!strcmp(argv[1],"touch-pads-lease"))touch_pads_lease_case();
    else if(!strcmp(argv[1],"maintenance"))maintenance_claim_case();
    else if(!strcmp(argv[1],"owner"))owner_case();else if(!strcmp(argv[1],"acquire-epoch"))acquire_epoch_case();else if(!strcmp(argv[1],"expired-owner"))expired_owner_case();
    else if(!strcmp(argv[1],"ids"))id_case();else if(!strcmp(argv[1],"sequence-epoch"))sequence_epoch_case();
    else if(!strcmp(argv[1],"payload-deadline"))payload_deadline_case();else if(!strcmp(argv[1],"release-stop"))release_stop_case();
    else if(!strcmp(argv[1],"program-ids"))program_ids_case();else if(!strcmp(argv[1],"ack-channel"))ack_channel_case();
    else if(!strcmp(argv[1],"touch-deadline"))touch_deadline_case();else if(!strcmp(argv[1],"gates"))gates_case();else if(!strcmp(argv[1],"freshness"))freshness_case();else if(!strcmp(argv[1],"jog-updates"))jog_updates_case();
    else if(!strcmp(argv[1],"handwheel-lease"))handwheel_lease_case();
    else if(!strcmp(argv[1],"owned-lifecycle"))owned_lifecycle_case();else if(!strcmp(argv[1],"lifecycle-race"))lifecycle_publication_race_case();else CHECK(false);
    CHECK(lock_depth==0);printf("Actual runtime broker %s: %u checks passed\n",argv[1],checks);return 0;
}
'''


class RuntimeBroker(unittest.TestCase):
    def test_parallel_jog_vector(self): self.run_case("vector-jog")
    def test_touch_vector_keeps_the_raw_deadline(self): self.run_case("vector-touch")
    def test_touch_axes_expire_independently_across_heartbeat_and_new_samples(self): self.run_case("touch-pads-lease")

    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="pipnc-p4-broker-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.directory = Path(cls.temporary.name)
        source = MAIN.read_text()
        bodies = []
        for name in ("manual_velocity_request", "manual_request_driving", "jog_in_progress_locked", "jog_request_allowed_locked", "p4_runtime_jog_control", "program_invalidate_locked", "clear_touch_input_locked", "brake_manual_locked", "expire_manual_locked", "detach_owner_locked", "operator_stop_can_hold_locked", "request_stop_with_maintenance_locked", "lifecycle_current_locked", "op_recovery_quiet_locked", "lifecycle_withdraw_locked", "lifecycle_command", "p4_runtime_stop", "p4_runtime_command", "p4_runtime_owned_command", "token_matches", "p4_runtime_owned", "runtime_acquire", "p4_runtime_acquire", "p4_runtime_acquire_checked", "master_drive_error", "core_bus_healthy_locked", "core_event_bit", "core_status_bits_locked", "automatic_service_pending_locked", "service_owner_allowed_locked", "maintenance_available_locked", "p4_runtime_snapshot", "p4_runtime_ack_event", "p4_runtime_release", "runtime_control_input", "p4_runtime_control", "p4_runtime_touch_control", "p4_runtime_touch_jog_control"):
            body = function(source, name)
            # Source text is inserted unchanged, including its original signature.
            bodies.append(body)
        bodies.sort(key=source.index)  # Keep the production declaration order.
        harness = cls.directory / "actual_broker.c"
        harness.write_text(PRELUDE.replace("/* lifecycle types */", lifecycle_types(source)) + "\n" + "\n\n".join(bodies) + "\n" + CASES)
        cls.binary = cls.directory / "broker"
        command = shlex.split(os.environ.get("CC", "cc"))
        command += ["-std=c11", "-O1" if SANITIZE else "-O2", "-g", "-Wall", "-Wextra", "-Werror"]
        if SANITIZE:
            command += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        command += ["-I", str(ROOT / "src/firmware/main"), str(harness), "-lm", "-o", str(cls.binary)]
        result = subprocess.run(command, cwd=cls.directory, text=True, capture_output=True, timeout=60)
        if result.returncode:
            raise AssertionError("Actual broker C harness failed to compile:\n" + result.stdout + result.stderr)

    def run_case(self, case):
        result = subprocess.run([str(self.binary), case], cwd=self.directory, text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("checks passed", result.stdout)

    def test_maintenance_claim_does_not_cancel_automatic_service_or_admit_motion(self): self.run_case("maintenance")

    def test_touch_input_deadline_survives_heartbeat_and_cpu0_stall(self): self.run_case("touch-deadline")
    def test_handwheel_position_uses_contact_lease_even_at_zero_feedforward(self): self.run_case("handwheel-lease")
    def test_owner_identity(self): self.run_case("owner")
    def test_acquisition_binds_epoch_and_snapshot_does_not_renew_expired_owner(self): self.run_case("acquire-epoch")
    def test_lifecycle_start_atomically_binds_owner_lease_epoch_and_mode(self): self.run_case("owned-lifecycle")
    def test_stop_and_new_owner_invalidate_late_lifecycle_publication_and_rollback(self): self.run_case("lifecycle-race")
    def test_expired_owner_loses_admission_and_jog_brakes_before_transfer(self): self.run_case("expired-owner")
    def test_home_motion_and_special_ids(self): self.run_case("ids")
    def test_sequence_and_epoch_guards(self): self.run_case("sequence-epoch")
    def test_renew_preserves_goal_and_bounds_deadline(self): self.run_case("payload-deadline")
    def test_release_ramps_same_id_then_stop_clears(self): self.run_case("release-stop")
    def test_program_and_ack_cannot_rebind_old_id(self): self.run_case("program-ids")
    def test_heartbeat_cannot_overwrite_one_shot_ack(self): self.run_case("ack-channel")
    def test_configuration_and_readiness_gates(self): self.run_case("gates")
    def test_jog_speed_updates_keep_id_and_never_rearm_release(self): self.run_case("jog-updates")
    def test_fresh_process_sample_and_confirmed_limits(self): self.run_case("freshness")


class Extraction(unittest.TestCase):
    def test_c_lexical_braces_do_not_truncate_body(self):
        body = 'static bool demo(void){const char *s="}\\\"{";/* } */if(s){/* { */return true;} // }\nreturn false;}'
        self.assertEqual(function(body, "demo"), body)


if __name__ == "__main__":
    if "--sanitize" in sys.argv:
        sys.argv.remove("--sanitize")
        SANITIZE = True
    unittest.main()
