/* Independent P4 controller. CPU1 owns every bus/controller operation. */
#include "p4_runtime.h"
#include "p4_ethernet.h"
#include "p4_web.h"
#include "p4_wifi_retry.h"
#include "p4_file_service.h"
#include "p4_config.h"
#include "p4_program.h"
#include "p4_shadow.h"
#include "../../backend/programs.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <inttypes.h>
#include "driver/gptimer.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_hosted_event.h"
#include "esp_random.h"
#include "bootloader_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "mdns.h"
#if defined(CONFIG_ESP_WIFI_NVS_ENABLED) || defined(CONFIG_WIFI_RMT_NVS_ENABLED)
#error "Wi-Fi credential persistence must be disabled for INI-only configuration"
#endif
static const char *TAG="PipNC-P4";
_Static_assert(sizeof(P4PlanBenchmarkResult)<=512,"Planning benchmark snapshot must remain bounded POD");
static portMUX_TYPE state_lock=portMUX_INITIALIZER_UNLOCKED;
static P4RuntimeSnapshot state={.mode=P4_BOOTCHECK,.core_events={
    {.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true,.cause={.id=P4_MSG_CORE_BOOT}},
    {.kind=P4_CORE_EVENT_BUS},{.kind=P4_CORE_EVENT_DI1},{.kind=P4_CORE_EVENT_DI2}}};
static P4Mode update_origin;
typedef struct {P4Command command;uint32_t revision;} LifecycleCommand;
typedef struct {LifecycleCommand message;uint64_t epoch;char owner[33];bool owned,automatic_service;P4Mode previous;} LifecycleAdmission;
typedef struct {
    P4ControlConfig config;P4MasterMotionCaps caps;
    uint64_t epoch,generation,limits_revision;
    bool preserve_reference,pending,detached;
} NCConfiguration;
typedef struct {uint64_t generation,id,epoch;bool active;} ProgramClaim;
enum { STOP_NC=1U, STOP_CLOSE_BUS=2U, STOP_MASTER=STOP_NC|STOP_CLOSE_BUS, STOP_SERVICE_CLEANUP=4U, STOP_IDLE_HOLD=8U };
typedef struct {uint64_t revision,next_event_id,retry_due_us,cleanup_epoch;bool armed,episode,automatic_cleanup;} BusService;
typedef struct {bool have_sample,power_episode,unexpected_drive_error,reset_needed,reset_pending,reset_attempted;uint8_t last_mask;uint64_t reset_epoch;} DIService;
static LifecycleAdmission lifecycle;
static BusService bus_service={.revision=1,.next_event_id=2,.armed=true};
static DIService di_service;
static uint32_t lifecycle_highwater,shadow_revision,shadow_cleanup_revision,shadow_worker_revision,shadow_detached_revision;
static bool shadow_preparing,shadow_producer_active;
static StaticQueue_t command_queue_storage;
static uint8_t command_queue_bytes[sizeof(LifecycleCommand)];
static QueueHandle_t commands;
static TaskHandle_t realtime_task;
static atomic_uint alarm_max_lateness;
static P4Settings network;
static P4MachineSettings machine;
static P4Control controller;
static P4ControlConfig controller_config;
static NCConfiguration nc_configuration;
static P4Shadow shadow;
static P4Program program;
/* A popped request remains a CPU1 reader until its claim is released. Queue
 * flags alone cannot establish that a retired program has no readers. */
static ProgramClaim program_claim;
static uint64_t program_generation;
static uint64_t program_preparation_generation;
static bool program_producer_active;
static P4Stream *published_stream;
static P4ControlSnapshot terminal_result;
static bool terminal_result_valid;
static SemaphoreHandle_t program_lock;
static SemaphoreHandle_t files_lock;
static P4ControlConfig workspace_config;
static P4ControlLimits workspace_limits;
static bool workspace_pending;
static uint64_t workspace_epoch;
static char *program_document;
static char owner_token[33];
static uint64_t owner_until,client_sequence,request_sequence,command_id,controller_epoch;
static uint64_t preparation_generation;
static P4ControlRequest active_request,pending_request,event_ack_request;
static bool have_request,request_pending,event_ack_pending,reconfigure_pending;
static bool touch_input_limited;
static uint64_t touch_input_until_us;
static uint64_t touch_jog_until_us[3];
static bool override_begin_pending;
static uint64_t override_revision,override_epoch,override_id,override_generation;static double override_percent;
static char override_owner[sizeof(owner_token)];
static atomic_uint stop_requested;
static P4WifiRetry wifi_retry;
static TaskHandle_t wifi_retry_worker;
static SemaphoreHandle_t realtime_initialized;
/* One boot intent, never a reconnect/retry policy. Protected by state_lock. */
static bool boot_autostart_pending=true;
static void shadow_prepare_task(void *arg);
static void preparation_yield(void);

/* Latch the cause before STOP/master cleanup can replace its evidence. STOP
 * itself is not a fault. The first cause wins until a new non-FAULT attempt. */
static void runtime_fault_with_overrun(P4Message reason,const P4ControlOverrun *overrun) {
    if(!p4_message_present(reason))reason=p4_message(P4_MSG_RUNTIME_FAULT);
    portENTER_CRITICAL(&state_lock);
    if(state.mode!=P4_FAULT||!p4_message_present(state.runtime_error)){
        state.runtime_error=reason;
        if(overrun)state.control_overrun=*overrun;
    }
    state.mode=P4_FAULT;boot_autostart_pending=false;
    if(nc_configuration.pending){nc_configuration.pending=false;reconfigure_pending=true;state.control_configured=false;}
    bus_service.armed=false;bus_service.automatic_cleanup=false;if(bus_service.revision<UINT64_MAX)++bus_service.revision;
    portEXIT_CRITICAL(&state_lock);
}
static void runtime_fault(P4Message reason){runtime_fault_with_overrun(reason,NULL);}

static void capture_control_overrun(P4ControlOverrun *overrun,int64_t at,uint64_t elapsed,uint64_t bus,uint64_t prefix,uint64_t step){
    *overrun=(P4ControlOverrun){.at_us=(uint64_t)at,.elapsed_us=elapsed,.bus_us=bus,.prefix_us=prefix,
        .control_step_us=step,.postbus_other_us=elapsed-bus-prefix-step,.control_mode=controller.mode};
    if(controller.events){
        const ProgramEventsState *events=controller.events;
        overrun->program_id=events->id;
        if(events->event_started&&events->index<events->count){
            overrun->program_source_line=events->events[events->index].source_line;
            overrun->program_source_index=events->events[events->index].instruction_index;
        }else if(controller.stream){
            overrun->program_source_line=controller.stream_state.source_line;
            overrun->program_source_index=controller.stream_state.source_index;
            overrun->program_curve_kind=controller.stream_state.kind;
        }
    }
}
static void runtime_timing_value(uint32_t *last,uint32_t *maximum,uint64_t elapsed) {
    *last=elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
    if(*last>*maximum)*maximum=*last;
}
/* Phases are CPU1 elapsed wall time, not exclusive CPU utilization. Control
 * includes owner/override work before the bus plus native/shadow work after it.
 * An early fault records publication=0 before destructive cleanup. */
static void runtime_timing_record(int64_t begin,uint64_t bus,uint64_t control,uint64_t publication) {
    portENTER_CRITICAL(&state_lock);
    runtime_timing_value(&state.timing.bus_last_us,&state.timing.bus_max_us,bus);
    runtime_timing_value(&state.timing.control_last_us,&state.timing.control_max_us,control);
    runtime_timing_value(&state.timing.publication_last_us,&state.timing.publication_max_us,publication);
    const int64_t now=esp_timer_get_time();
    runtime_timing_value(&state.timing.total_last_us,&state.timing.total_max_us,now>begin?(uint64_t)(now-begin):0);
    portEXIT_CRITICAL(&state_lock);
}
/* Called only after the unchanged final guard has already failed; preserve
 * that measured total, including the preceding timing-publication lock. */
static void runtime_timing_fault_total(uint64_t elapsed) {
    portENTER_CRITICAL(&state_lock);
    runtime_timing_value(&state.timing.total_last_us,&state.timing.total_max_us,elapsed);
    portEXIT_CRITICAL(&state_lock);
}
static bool master_drive_error(const P4MasterSnapshot *m){
    for(unsigned a=0;a<3;a++)if(m->drives[a].error||(m->drives[a].status_word&8U))return true;
    return false;
}
static bool core_bus_healthy_locked(uint64_t now){
    const P4MasterSnapshot *m=&state.master;
    return state.boot_verified&&state.machine_config_valid&&state.control_configured&&
        state.control.configured&&!state.control.fault&&!state.drive_recovery_required&&state.mode==P4_RUNNING&&
        !state.workspace_pending&&!state.workspace_error.id&&!p4_message_present(state.workspace_message)&&!state.nc_config_saving&&state.control.epoch==controller_epoch&&
        state.control.sample_us&&now>=state.control.sample_us&&now-state.control.sample_us<=10000&&
        state.stored_limits_revision&&state.control.limits_revision==state.stored_limits_revision&&
        m->state==P4_MASTER_OPERATIONAL&&m->opened&&m->mapped&&m->inputs_valid&&m->di_valid&&m->link_up&&!m->fault&&!master_drive_error(m)&&
        m->last_wkc==P4_MASTER_EXPECTED_WKC&&m->aggregate_al_state==8&&m->sample_time_us&&
        now>=m->sample_time_us&&now-m->sample_time_us<=10000;
}
static unsigned core_event_bit(unsigned kind){
    switch(kind){case P4_CORE_EVENT_BOOT:return P4_CORE_STATUS_BOOT;case P4_CORE_EVENT_BUS:return P4_CORE_STATUS_BUS;
        case P4_CORE_EVENT_DI1:return P4_CORE_STATUS_DI1;case P4_CORE_EVENT_DI2:return P4_CORE_STATUS_DI2;default:return 0;}
}
static unsigned core_status_bits_locked(uint64_t now){
    unsigned bits=0;
    for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++)if(state.core_events[i].pending)bits|=core_event_bit(state.core_events[i].kind);
    if(!core_bus_healthy_locked(now))bits|=P4_CORE_STATUS_NOT_READY;
    if(state.mode==P4_FAULT||state.control.fault||state.drive_recovery_required||master_drive_error(&state.master)||state.master.fault!=P4_MASTER_FAULT_NONE)bits|=P4_CORE_STATUS_FAULT;
    return bits;
}
/* Caller holds state_lock. Automatic commissioning and its retry cleanup
 * allow maintenance ownership without admission of any NC request. */
static bool automatic_service_pending_locked(void){
    const unsigned stop=atomic_load(&stop_requested);
    const bool cleanup=bus_service.armed&&bus_service.episode&&bus_service.automatic_cleanup&&
        bus_service.cleanup_epoch==controller_epoch&&(state.mode==P4_FAULT||state.mode==P4_IDLE);
    if(stop&&!(cleanup&&stop==(STOP_MASTER|STOP_SERVICE_CLEANUP)))return false;
    return cleanup||(state.mode==P4_STARTING&&lifecycle.automatic_service&&!lifecycle.owned&&
        lifecycle.epoch==controller_epoch&&lifecycle.message.command==P4_START&&
        lifecycle.message.revision&&lifecycle.message.revision==lifecycle_highwater);
}
static bool service_owner_allowed_locked(uint64_t now){
    return !have_request&&!request_pending&&!event_ack_pending&&
        !state.control.reference_mask&&!state.control.enable_mask&&!state.control.output.aux_mask&&
        !state.program_ready&&!state.program_preparing&&!program_producer_active&&!program.handed_off&&!program_claim.active&&
        (!owner_token[0]||(state.maintenance_owner&&now<owner_until));
}
static bool manual_velocity_request(const P4ControlRequest *request){
    return request->mode==P4_CONTROL_VELOCITY||request->mode==P4_CONTROL_JOG;
}
static bool manual_request_driving(const P4ControlRequest *request){
    if(request->mode==P4_CONTROL_JOG)
        return request->jog_velocity_mm_s[0]!=0.||request->jog_velocity_mm_s[1]!=0.||request->jog_velocity_mm_s[2]!=0.;
    return request->mode==P4_CONTROL_VELOCITY&&(request->velocity_mm_s!=0.||p4_wheel_armed(request));
}
/* A popped vector can already belong to CPU1 before its snapshot is published. */
static bool jog_in_progress_locked(void){
    return state.control.mode==P4_CONTROL_JOG||
        (have_request&&active_request.mode==P4_CONTROL_JOG&&active_request.id>state.control.command_id);
}
static bool maintenance_available_locked(uint64_t now){
    bool automatic=automatic_service_pending_locked();
    bool mode=(state.mode==P4_IDLE||state.mode==P4_RUNNING||state.mode==P4_FAULT)&&!state.shadow_active;
    if(automatic)mode=!have_request&&!request_pending&&!event_ack_pending&&!state.control.reference_mask&&
        !state.control.enable_mask&&!state.control.output.aux_mask&&!program.handed_off&&!program_claim.active;
    const unsigned stop=atomic_load(&stop_requested);
    const bool stop_allows=!stop||(automatic&&stop==(STOP_MASTER|STOP_SERVICE_CLEANUP));
    const bool manual=jog_in_progress_locked()||(have_request&&active_request.mode==P4_CONTROL_VELOCITY&&
        (request_pending||state.control.mode==P4_CONTROL_VELOCITY));
    return state.boot_verified&&mode&&stop_allows&&!state.files_saving&&!state.nc_config_saving&&!reconfigure_pending&&
        !state.benchmark_active&&!manual&&(!owner_token[0]||now>=owner_until);
}
void p4_runtime_snapshot(P4RuntimeSnapshot *out) {
    portENTER_CRITICAL(&state_lock);
    /* A CORE sample can be published while obtaining the lock. */
    const uint64_t now=(uint64_t)esp_timer_get_time();
    *out=state;
    out->owner_active=owner_token[0]&&now<owner_until;
    out->maintenance_owner=out->owner_active&&state.maintenance_owner;
    out->maintenance_available=maintenance_available_locked(now);
    if(override_begin_pending&&out->owner_active&&!strcmp(owner_token,override_owner)&&
       override_epoch==controller_epoch&&override_id==out->control.program_id&&override_generation==program_generation){
        out->control.override_revision=override_revision;
        out->control.override_requested_percent=override_percent;
    }
    out->core_status_bits=core_status_bits_locked(now);out->core_ack_required_bits=0;
    for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++)if(state.core_events[i].pending&&state.core_events[i].requires_ack)out->core_ack_required_bits|=core_event_bit(state.core_events[i].kind);
    out->core_state=(out->core_status_bits&P4_CORE_MOTION_INHIBIT_MASK)?P4_CORE_STOP:P4_CORE_RUN;
    portEXIT_CRITICAL(&state_lock);
    out->max_alarm_lateness_us=atomic_load(&alarm_max_lateness);
    out->ethernet_rx_drops=p4_raw_drops();
}
bool p4_runtime_ack_event(const char *token,uint64_t epoch,uint64_t id,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    bool ok=false;
    portENTER_CRITICAL(&state_lock);
    const uint64_t now=(uint64_t)esp_timer_get_time();
    if(token&&owner_token[0]&&!strcmp(token,owner_token)&&now<owner_until&&epoch==controller_epoch&&id&&core_bus_healthy_locked(now)){
        for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++)if(state.core_events[i].id==id&&state.core_events[i].pending&&state.core_events[i].requires_ack&&!state.core_events[i].recovering){state.core_events[i].pending=false;ok=true;break;}
    }
    portEXIT_CRITICAL(&state_lock);
    if(!ok)pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21139);
    return ok;
}
const char *p4_admin_token(void){return network.admin_key;}
/* Cancellation invalidates all later window publication immediately. Actual
 * buffer retirement additionally waits for the CPU1 claim/detach and CPU0 pin. */
static void program_invalidate_locked(void){
    ++preparation_generation;state.program_ready=false;override_begin_pending=false;
    pipnc_diagnostic_clear(&state.program_override_error);state.program_override_message=p4_message(P4_MSG_NONE);
    if(published_stream)p4_stream_cancel(published_stream);
}
static void clear_touch_input_locked(void){
    touch_input_limited=false;touch_input_until_us=0;
    memset(touch_jog_until_us,0,sizeof(touch_jog_until_us));
}
static void brake_manual_locked(uint64_t now,unsigned axes){
    if(!have_request||!manual_request_driving(&active_request))return;
    P4ControlRequest next=active_request;
    if(next.mode==P4_CONTROL_JOG){
        for(unsigned a=0;a<3;a++)if(axes&(1U<<a)){
            next.jog_velocity_mm_s[a]=0.;touch_jog_until_us[a]=0;
        }
        next.id=++command_id; /* A changed vector, including a watchdog brake, has a new ID. */
    }
    if(p4_wheel_armed(&next))next.wheel_action=P4_WHEEL_BRAKE;
    next.velocity_mm_s=0.;next.sequence=++request_sequence;
    next.deadline_us=now+P4_CONTROL_LEASE_US-UINT64_C(10000);
    active_request=pending_request=next;request_pending=true;
    if(!manual_request_driving(&next))clear_touch_input_locked();
}
/* Check freshness while holding the same lock as submission or mailbox pop. */
static void expire_manual_locked(uint64_t now){
    if(!have_request||!manual_request_driving(&active_request))return;
    if(active_request.mode==P4_CONTROL_JOG&&active_request.jog_touch&&!touch_input_limited){
        unsigned expired=0;
        for(unsigned a=0;a<3;a++)
            if(active_request.jog_velocity_mm_s[a]!=0.&&touch_jog_until_us[a]<=now)expired|=1U<<a;
        if(expired)brake_manual_locked(now,expired);
        return;
    }
    const uint64_t deadline=touch_input_limited?touch_input_until_us:active_request.deadline_us;
    if(deadline<=now||(!touch_input_limited&&deadline-now<=30000U))brake_manual_locked(now,7);
}
/* Admission ends with the session. Already accepted native commands retain
 * their binding; only continuous hand input and unsubmitted preparation end. */
static void detach_owner_locked(uint64_t now){
    owner_token[0]=0;owner_until=0;state.owner_active=false;state.maintenance_owner=false;state.owner_name[0]=0;
    brake_manual_locked(now,7);
    if((state.program_preparing||state.program_ready)&&!program.handed_off&&!program_claim.active&&
       !(have_request&&active_request.mode==P4_CONTROL_PROGRAM))program_invalidate_locked();
}
/* Check activity before STOP withdraws the accepted work and enters STOPPING. */
static bool operator_stop_can_hold_locked(uint64_t now){
    const P4ControlSnapshot *c=&state.control;
    if(!core_bus_healthy_locked(now)||(state.master.digital_inputs&3U)!=3U||
       c->mode!=P4_CONTROL_HOLD||c->reference_mask!=7||c->enable_mask!=7||
       c->program_active||c->program_attached||c->recovery_active||
       request_pending||jog_in_progress_locked()||event_ack_pending||state.program_preparing||state.program_ready||
       program.handed_off||program_claim.active||state.files_saving||state.shadow_active)return false;
    for(unsigned a=0;a<3;a++)
        if(c->planned_velocity[a]!=0.||c->output_velocity[a]!=0.||
           c->output.control[a]!=5||c->output.velocity[a])return false;
    return true;
}
/* Caller holds state_lock. Concurrent hard STOP always wins over HOLD. */
static void request_stop_with_maintenance_locked(bool preserve_owner,bool allow_idle_hold){
    const bool keep_bus=(state.mode==P4_RUNNING||state.mode==P4_STOPPING||state.mode==P4_CONFIGURING)&&!state.shadow_active&&
        state.master.state==P4_MASTER_OPERATIONAL&&state.master.opened&&state.master.fault==P4_MASTER_FAULT_NONE;
    const bool keep_hold=allow_idle_hold&&keep_bus&&operator_stop_can_hold_locked((uint64_t)esp_timer_get_time());
    if(!keep_bus&&bus_service.armed){
        const uint64_t now=(uint64_t)esp_timer_get_time();
        bus_service.retry_due_us=now>UINT64_MAX-1000000U?UINT64_MAX:now+1000000U;
    }
    boot_autostart_pending=false;lifecycle.message.revision=0;
    const unsigned stop=keep_hold?STOP_IDLE_HOLD:keep_bus?STOP_NC:STOP_MASTER;
    atomic_fetch_or_explicit(&stop_requested,stop,memory_order_release);
    if(!preserve_owner){owner_token[0]=0;owner_until=0;state.owner_active=false;state.maintenance_owner=false;state.owner_name[0]=0;}
    have_request=request_pending=event_ack_pending=false;clear_touch_input_locked();program_invalidate_locked();
    if(state.mode!=P4_UPDATING&&state.mode!=P4_CONFIGURING&&state.mode!=P4_BOOTCHECK)state.mode=P4_STOPPING;
}
static void request_stop_locked(void){bus_service.automatic_cleanup=false;request_stop_with_maintenance_locked(false,false);}
static void new_controller_epoch_locked(void){
    if(state.boot_verified)boot_autostart_pending=false;
    bus_service.automatic_cleanup=false;
    lifecycle.message.revision=0;
    ++controller_epoch;state.controller_epoch=controller_epoch;
    owner_token[0]=0;owner_until=0;state.owner_active=false;state.maintenance_owner=false;state.owner_name[0]=0;
    have_request=request_pending=event_ack_pending=false;clear_touch_input_locked();
    terminal_result_valid=false;program_invalidate_locked();
}
/* Caller holds state_lock. A queue publication is only a wakeup: its exact
 * revision must still own the authoritative reservation at consumption. */
static bool lifecycle_current_locked(LifecycleCommand message){
    if(!message.revision||lifecycle.message.revision!=message.revision||lifecycle.message.command!=message.command||
       lifecycle.epoch!=controller_epoch||atomic_load(&stop_requested))return false;
    P4Mode expected=message.command==P4_START?P4_STARTING:message.command==P4_RUN_SHADOW?P4_SHADOW:message.command==P4_RECOVER?P4_RECOVERING:P4_BENCHMARK;
    if(state.mode!=expected)return false;
    if(lifecycle.owned&&(!owner_token[0]||strcmp(lifecycle.owner,owner_token)||
       (uint64_t)esp_timer_get_time()>=owner_until))return false;
    return message.command!=P4_RUN_SHADOW||(state.shadow_active&&shadow_revision==message.revision);
}
static bool op_recovery_quiet_locked(void){
    const P4ControlSnapshot *c=&state.control;const P4MasterSnapshot *m=&state.master;
    bool quiet=state.mode==P4_RUNNING&&m->state==P4_MASTER_OPERATIONAL&&m->opened&&m->mapped&&m->inputs_valid&&
        !m->fault&&m->actuators_off&&!m->motion_enabled&&!m->stage_valid&&m->di_valid&&(m->digital_inputs&3U)==3U&&
        !c->enable_mask&&!c->reference_mask&&!c->output.aux_mask&&!c->program_active&&!c->program_attached&&!c->recovery_active&&
        !state.program_preparing&&!state.program_ready&&!state.files_saving&&!state.nc_config_saving&&!program_producer_active&&!program_claim.active&&
        !request_pending&&!event_ack_pending;
    for(unsigned a=0;a<3;a++)quiet=quiet&&!c->output.control[a]&&!c->output.velocity[a]&&c->planned_velocity[a]==0.&&c->output_velocity[a]==0.;
    return quiet;
}
static void lifecycle_withdraw_locked(LifecycleCommand message){
    if(lifecycle.message.revision!=message.revision||lifecycle.message.command!=message.command)return;
    lifecycle.message.revision=0;
    P4Mode expected=message.command==P4_START?P4_STARTING:message.command==P4_RUN_SHADOW?P4_SHADOW:message.command==P4_RECOVER?P4_RECOVERING:P4_BENCHMARK;
    if(state.mode==expected)state.mode=lifecycle.previous;
    if(message.command==P4_BENCH)state.benchmark_active=false;
}
static bool lifecycle_command(const char *token,uint64_t epoch,bool owned,bool boot,uint64_t service_revision,P4Command command,PipNcDiagnostic *error) {
    bool allowed=false;P4Mode previous;
    LifecycleCommand message={.command=command};
    portENTER_CRITICAL(&state_lock);
    previous=state.mode;
    const bool automatic_service=boot||service_revision;
    bool boot_allowed=true;
    if(boot){
        boot_allowed=boot_autostart_pending&&command==P4_START&&state.network_config_valid&&
            service_owner_allowed_locked((uint64_t)esp_timer_get_time())&&!have_request&&!request_pending&&!event_ack_pending&&!reconfigure_pending&&
            !state.program_ready&&!program.handed_off&&!program_claim.active&&
            state.master.state==P4_MASTER_STOPPED&&!state.master.opened&&!state.master.motion_enabled&&
            state.master.fault==P4_MASTER_FAULT_NONE&&!state.control.reference_mask&&
            !state.control.enable_mask&&!state.control.output.aux_mask;
        for(unsigned i=0;boot_allowed&&i<sizeof(state.master.outputs);i++)if(state.master.outputs[i])boot_allowed=false;
        boot_autostart_pending=false; /* Consume even a rejected boot attempt. */
    }
    bool authorized=boot_allowed&&(!service_revision||(command==P4_START&&bus_service.armed&&bus_service.revision==service_revision&&
        service_owner_allowed_locked((uint64_t)esp_timer_get_time())&&!have_request&&!request_pending&&!event_ack_pending&&!state.program_preparing))&&(!owned||((command==P4_START||command==P4_RUN_SHADOW)&&token&&owner_token[0]&&!strcmp(token,owner_token)&&
        epoch==controller_epoch&&(uint64_t)esp_timer_get_time()<owner_until));
    if(authorized&&!state.files_saving&&!state.nc_config_saving&&!reconfigure_pending&&lifecycle_highwater<UINT32_MAX&&!atomic_load(&stop_requested)){
        if(command==P4_START && state.boot_verified && state.mode==P4_IDLE && state.ethernet_ready && state.machine_config_valid&&state.control_configured&&!state.program_preparing&&!program_producer_active&&!state.shadow_active&&!state.benchmark_active){state.runtime_error=p4_message(P4_MSG_NONE);state.mode=P4_STARTING;allowed=true;}
        if(command==P4_BENCH && state.boot_verified && state.mode==P4_IDLE&&!state.program_preparing&&!program_producer_active&&!state.shadow_active&&!state.benchmark_active){state.mode=P4_BENCHMARK;state.benchmark_active=true;allowed=true;}
        if(command==P4_RECOVER && state.boot_verified && (state.mode==P4_IDLE||state.mode==P4_FAULT||op_recovery_quiet_locked())&&!state.program_preparing&&!program_producer_active&&!state.shadow_active&&!state.benchmark_active){state.mode=P4_RECOVERING;allowed=true;}
        if(command==P4_RUN_SHADOW && state.boot_verified && state.mode==P4_IDLE && state.control_configured&&!state.program_preparing&&!program_producer_active&&!state.shadow_active&&!state.benchmark_active){state.mode=P4_SHADOW;state.shadow_active=true;state.shadow_passed=false;state.shadow_error=p4_message(P4_MSG_NONE);allowed=true;}
    }
    if(allowed){
        bus_service.automatic_cleanup=false;
        if(command==P4_START&&!service_revision){bus_service.armed=true;if(bus_service.revision<UINT64_MAX)++bus_service.revision;}
        boot_autostart_pending=false; /* Explicit lifecycle intent takes precedence. */
        message.revision=++lifecycle_highwater;lifecycle.message=message;lifecycle.epoch=controller_epoch;lifecycle.owned=owned;lifecycle.automatic_service=automatic_service;lifecycle.previous=previous;
        lifecycle.owner[0]=0;if(owned)memcpy(lifecycle.owner,owner_token,sizeof(lifecycle.owner));
        if(command==P4_RUN_SHADOW){shadow_revision=message.revision;shadow_preparing=true;shadow_worker_revision=shadow_detached_revision=0;state.shadow_window_handoffs=0;}
    }
    portEXIT_CRITICAL(&state_lock);
    if(allowed && command==P4_RUN_SHADOW){
        if(xTaskCreatePinnedToCore(shadow_prepare_task,"p4_shadow_prep",16384,(void*)(uintptr_t)message.revision,1,NULL,0)==pdPASS)return true;
    }else if(allowed && xQueueSend(commands,&message,0)==pdTRUE)return true;
    if(allowed){
        portENTER_CRITICAL(&state_lock);
        if(lifecycle.message.revision==message.revision){
            lifecycle_withdraw_locked(message);
        }
        if(command==P4_RUN_SHADOW&&shadow_revision==message.revision){state.shadow_active=false;shadow_revision=0;shadow_preparing=false;}
        portEXIT_CRITICAL(&state_lock);
    }
    if(!authorized)pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21138);
    else if(command==P4_START && !state.machine_config_valid)
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21137);
    else pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21136);
    return false;
}
void p4_runtime_stop(const char *token,uint64_t epoch){
    portENTER_CRITICAL(&state_lock);
    const bool owns_current_session=token&&owner_token[0]&&!strcmp(token,owner_token)&&
        epoch==controller_epoch&&(uint64_t)esp_timer_get_time()<owner_until;
    bus_service.automatic_cleanup=false;
    request_stop_with_maintenance_locked(owns_current_session,true);
    portEXIT_CRITICAL(&state_lock);
}
bool p4_runtime_command(P4Command command,PipNcDiagnostic *error) {
    pipnc_diagnostic_clear(error);
    if(command==P4_STOP){p4_runtime_stop(NULL,0);return true;}
    if(command==P4_MASTER_STOP){
        portENTER_CRITICAL(&state_lock);
        bus_service.armed=false;if(bus_service.revision<UINT64_MAX)++bus_service.revision;
        atomic_fetch_or_explicit(&stop_requested,STOP_MASTER,memory_order_release);
        bus_service.automatic_cleanup=false;
        request_stop_with_maintenance_locked(false,false);portEXIT_CRITICAL(&state_lock);return true;
    }
    return lifecycle_command(NULL,0,false,false,0,command,error);
}
bool p4_runtime_owned_command(const char *token,uint64_t epoch,P4Command command,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(command!=P4_START&&command!=P4_RUN_SHADOW){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21135);return false;}
    return lifecycle_command(token,epoch,true,false,0,command,error);
}
/* CPU1 calls this only while stopped, after the normal boot-health gate.
 * The lifecycle lock rechecks/consumes the intent: an already completed STOP
 * or a newer epoch/owner must also defeat a delayed boot publication. */
static void boot_autostart(void){
    portENTER_CRITICAL(&state_lock);bool attempt=boot_autostart_pending&&state.boot_verified;portEXIT_CRITICAL(&state_lock);
    if(attempt){PipNcDiagnostic ignored={0};(void)lifecycle_command(NULL,0,false,true,0,P4_START,&ignored);}
}
static bool token_matches(const char *token){return token&&owner_token[0]&&strcmp(token,owner_token)==0;}
bool p4_runtime_owned(const char *token){
    const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&state_lock);bool valid=token_matches(token)&&now<owner_until;portEXIT_CRITICAL(&state_lock);return valid;
}
static bool runtime_acquire(const char *name,uint64_t expected_epoch,char token[33],PipNcDiagnostic *error){
    uint32_t random[4];esp_fill_random(random,sizeof(random));
    const uint64_t now=(uint64_t)esp_timer_get_time();bool allowed=false;
    portENTER_CRITICAL(&state_lock);
    if(expected_epoch&&expected_epoch!=controller_epoch){
        /* Reconfiguration must not let an old GUI acquire the new controller
         * and then stop it while retiring the old session. */
    }else if(state.files_saving||state.nc_config_saving||reconfigure_pending){
        /* An old SD callback must unwind before a new owner can act, even if
         * priority STOP has already finished closing the previous controller. */
    }else{
        if(owner_token[0]&&now>=owner_until)detach_owner_locked(now);
        if(maintenance_available_locked(now)){
            const bool automatic=automatic_service_pending_locked();
            snprintf(owner_token,sizeof(owner_token),"%08"PRIx32"%08"PRIx32"%08"PRIx32"%08"PRIx32,random[0],random[1],random[2],random[3]);
            memcpy(token,owner_token,33);owner_until=now+UINT64_C(2000000);client_sequence=0;
            state.owner_active=true;state.maintenance_owner=automatic||(core_status_bits_locked(now)&P4_CORE_MOTION_INHIBIT_MASK)!=0;
            snprintf(state.owner_name,sizeof(state.owner_name),"%s",name&&*name?name:"Browser");allowed=true;
        }
    }
    portEXIT_CRITICAL(&state_lock);
    if(!allowed)pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21134);
    return allowed;
}
bool p4_runtime_acquire(const char *name,char token[33],PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    return runtime_acquire(name,0,token,error);
}
bool p4_runtime_acquire_checked(const char *name,uint64_t epoch,char token[33],PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!epoch){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21133);return false;}
    return runtime_acquire(name,epoch,token,error);
}
void p4_runtime_release(const char *token){
    portENTER_CRITICAL(&state_lock);
    if(token_matches(token))detach_owner_locked((uint64_t)esp_timer_get_time());
    portEXIT_CRITICAL(&state_lock);
}
static bool jog_request_allowed_locked(const P4ControlRequest *request){
    const P4ControlSnapshot *c=&state.control;
    if(request->axis!=-1||request->id||request->aux_mask!=c->output.aux_mask||
       (c->mode!=P4_CONTROL_HOLD&&c->mode!=P4_CONTROL_JOG)||c->fault||c->recovery_active||
       c->reference_mask!=7||c->enable_mask!=7||c->limits_revision!=state.stored_limits_revision||
       state.workspace_pending||state.program_preparing||state.program_ready||c->program_active||c->program_attached||
       (request_pending&&pending_request.mode!=P4_CONTROL_JOG&&pending_request.mode!=P4_CONTROL_HOLD))return false;
    const bool continuing=have_request&&active_request.mode==P4_CONTROL_JOG&&
        active_request.epoch==request->epoch&&active_request.jog_touch==request->jog_touch;
    if((jog_in_progress_locked()&&!continuing)||(c->mode==P4_CONTROL_JOG&&c->jog_touch!=request->jog_touch))return false;
    for(unsigned a=0;a<3;a++){
        const double velocity=request->jog_velocity_mm_s[a];
        if(!isfinite(velocity)||fabs(velocity)>machine.axis[a].max_speed)return false;
        if(!velocity||(continuing&&(active_request.jog_velocity_mm_s[a]!=0.||
            (request->jog_touch&&(c->jog_mask&(1U<<a))))))continue;
        /* A separate axis can join the vector once that axis is in confirmed
         * PDO HOLD. A live TOUCH contact can resume an axis at its HOLD edge. */
        const uint8_t *pdo=state.master.outputs+1+8*a;
        const bool reversing_touch=continuing&&request->jog_touch&&
            (c->jog_touch_hold_pending&(1U<<a))&&pdo[4]==1;
        if((c->jog_mask&(1U<<a))||c->output.control[a]!=5||c->output.velocity[a]||
           c->planned_velocity[a]!=0.||c->output_velocity[a]!=0.||
           (pdo[4]!=5&&!reversing_touch)||pdo[5]||pdo[6]||pdo[7])return false;
    }
    return true;
}
static bool runtime_control_input(const char *token,uint64_t sequence,const P4ControlRequest *choice,bool renew,bool release,bool touch,uint64_t input_until,const uint64_t jog_until[3],uint64_t *assigned_id,PipNcDiagnostic *error){
    const uint64_t now=(uint64_t)esp_timer_get_time();bool accepted=false;
    P4ControlRequest bounded_jog;
    bool valid_jog=true;
    if(jog_until){
        bounded_jog=*choice;choice=&bounded_jog;
        for(unsigned a=0;a<3;a++)if(bounded_jog.jog_velocity_mm_s[a]!=0.){
            const uint64_t until=jog_until[a];
            if(!isfinite(bounded_jog.jog_velocity_mm_s[a])||!until||(until>now&&until-now>100000U))valid_jog=false;
            else if(until<=now)bounded_jog.jog_velocity_mm_s[a]=0.;
        }
    }
    portENTER_CRITICAL(&state_lock);
    if(!token_matches(token)||now>=owner_until||!sequence||sequence<=client_sequence){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21132);
    }else if(touch&&(!choice||(choice->mode!=P4_CONTROL_VELOCITY&&choice->mode!=P4_CONTROL_JOG)||
                    renew||release||!valid_jog||(!jog_until&&(input_until<=now||input_until-now>100000U)))){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21131);
    }else if(choice&&choice->mode==P4_CONTROL_JOG&&choice->jog_touch!=touch){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21131);
    }else if(choice&&choice->wheel_action!=P4_WHEEL_NONE&&(!touch||!p4_wheel_armed(choice))){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21131);
    }else if(renew&&!choice&&!release&&!have_request&&
             (state.mode==P4_IDLE||state.mode==P4_FAULT||state.mode==P4_STARTING||state.mode==P4_SHADOW||state.mode==P4_UPDATING)){
        client_sequence=sequence;owner_until=now+UINT64_C(2000000);accepted=true;
    }else if(!renew&&!release&&(state.nc_config_saving||state.files_saving)){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21130);
    }else if(!renew&&!release&&choice&&(core_status_bits_locked(now)&P4_CORE_MOTION_INHIBIT_MASK)&&
        (choice->mode==P4_CONTROL_HOME||choice->mode==P4_CONTROL_ABSOLUTE||
         manual_request_driving(choice)||
         (choice->mode==P4_CONTROL_PROGRAM&&!choice->pause)||choice->mode==P4_CONTROL_EVENT_ACK||choice->aux_mask)){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21129);
    }else if(choice&&choice->epoch!=controller_epoch){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21128);
    }else if(state.mode!=P4_RUNNING && !(renew&&state.mode==P4_CONFIGURING)){
        pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21127);
    }else{
        client_sequence=sequence;owner_until=now+UINT64_C(2000000);
        if(renew)expire_manual_locked(now);
        if(renew&&(!have_request||!manual_request_driving(&active_request)||
           (p4_wheel_armed(&active_request)&&!request_pending&&state.control.mode==P4_CONTROL_HOLD&&
            state.control.command_id==active_request.id))){accepted=true;}
        else if(!renew&&(!state.control_configured||state.program_preparing)){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21126);
        }else if(!renew&&(!state.control.sample_us||now<state.control.sample_us||now-state.control.sample_us>10000||!state.control.limits_revision)){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21125);
        }else if(!renew&&!release&&choice&&choice->mode==P4_CONTROL_JOG&&!jog_request_allowed_locked(choice)){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21123);
        }else if(!renew&&!release&&choice&&choice->mode!=P4_CONTROL_JOG&&jog_in_progress_locked()){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21123);
        }else if(release&&(!have_request||!manual_velocity_request(&active_request))){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21124);
        }else if(!renew&&!release&&choice&&choice->mode==P4_CONTROL_VELOCITY&&choice->id&&
            (!have_request||active_request.mode!=P4_CONTROL_VELOCITY||choice->id!=active_request.id||choice->axis!=active_request.axis||
             choice->acceleration!=active_request.acceleration||choice->deceleration!=active_request.deceleration||
             choice->speed_mm_s!=active_request.speed_mm_s||choice->aux_mask!=active_request.aux_mask||
             (p4_wheel_armed(choice)?!p4_wheel_armed(&active_request)||choice->wheel_p!=active_request.wheel_p||
                choice->wheel_v!=active_request.wheel_v||choice->wheel_d!=active_request.wheel_d||
                choice->wheel_filter_ms!=active_request.wheel_filter_ms||
                (state.control.mode==P4_CONTROL_HOLD&&state.control.command_id==choice->id):
                active_request.wheel_action!=P4_WHEEL_NONE||(active_request.velocity_mm_s==0.&&choice->velocity_mm_s!=0.)))){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21123);
        }else if(!renew&&!release&&choice&&choice->mode!=P4_CONTROL_VELOCITY&&choice->mode!=P4_CONTROL_PROGRAM&&choice->mode!=P4_CONTROL_EVENT_ACK&&choice->id){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21122);
        }else if(!renew&&!release&&choice&&(choice->mode==P4_CONTROL_PROGRAM||choice->mode==P4_CONTROL_EVENT_ACK)&&(!choice->id||choice->id!=state.program_id)){
            pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21121);
        }else if(renew||release||choice){
            P4ControlRequest next=renew||release?active_request:*choice;
            if(!renew&&!release&&next.mode!=P4_CONTROL_PROGRAM&&next.mode!=P4_CONTROL_EVENT_ACK){
                next.id=next.mode==P4_CONTROL_HOLD||next.mode==P4_CONTROL_AUX?0:
                    next.mode==P4_CONTROL_VELOCITY&&next.id?next.id:++command_id;
            }
            if(release){
                next.velocity_mm_s=0.;
                if(next.mode==P4_CONTROL_JOG){
                    memset(next.jog_velocity_mm_s,0,sizeof(next.jog_velocity_mm_s));
                    next.id=++command_id;
                }
                if(p4_wheel_armed(&next))next.wheel_action=P4_WHEEL_BRAKE;
            }
            if(!renew)clear_touch_input_locked();
            if(jog_until){
                for(unsigned a=0;a<3;a++)if(next.jog_velocity_mm_s[a]!=0.)touch_jog_until_us[a]=jog_until[a];
            }else if(touch&&p4_wheel_armed(&next)){
                next.wheel_update=request_sequence+1;
                if(next.wheel_action==P4_WHEEL_TRACK)next.wheel_input_until_us=input_until;
                else if(next.wheel_input_until_us<=now)next.wheel_input_until_us=0;
            }else if(touch&&manual_request_driving(&next)){
                touch_input_limited=true;touch_input_until_us=input_until;
            }
            next.epoch=controller_epoch;next.sequence=++request_sequence;next.deadline_us=now+P4_CONTROL_LEASE_US-UINT64_C(10000);
            if(next.mode==P4_CONTROL_EVENT_ACK){
                event_ack_request=next;event_ack_pending=true;
                active_request.pause=false;
            }else{
                pending_request=next;active_request=next;have_request=true;request_pending=true;
            }
            if(assigned_id)*assigned_id=next.id;
            if(!renew&&!release&&choice&&(choice->mode==P4_CONTROL_HOME||choice->mode==P4_CONTROL_ABSOLUTE||
                manual_request_driving(choice)||
                (choice->mode==P4_CONTROL_PROGRAM&&!choice->pause)||choice->mode==P4_CONTROL_EVENT_ACK||choice->aux_mask))state.maintenance_owner=false;
            accepted=true;
        }else pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21120);
    }
    portEXIT_CRITICAL(&state_lock);return accepted;
}
bool p4_runtime_control(const char *token,uint64_t sequence,const P4ControlRequest *request,bool renew,bool release,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    return runtime_control_input(token,sequence,request,renew,release,false,0,NULL,NULL,error);
}
bool p4_runtime_jog_control(const char *token,uint64_t sequence,const P4ControlRequest *request,uint64_t *assigned_id,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!request||request->mode!=P4_CONTROL_JOG||request->jog_touch)
        return pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21131);
    return runtime_control_input(token,sequence,request,false,false,false,0,NULL,assigned_id,error);
}
bool p4_runtime_touch_control(const char *token,uint64_t sequence,const P4ControlRequest *request,uint64_t input_until,uint64_t *assigned_id,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(request&&request->mode==P4_CONTROL_JOG&&request->jog_velocity_mm_s[2]!=0.)
        return pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21131);
    return runtime_control_input(token,sequence,request,false,false,true,input_until,NULL,assigned_id,error);
}
bool p4_runtime_touch_jog_control(const char *token,uint64_t sequence,const P4ControlRequest *request,
    const uint64_t input_until[3],uint64_t *assigned_id,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!input_until||!request||request->mode!=P4_CONTROL_JOG||!request->jog_touch||request->wheel_action!=P4_WHEEL_NONE)
        return pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21131);
    return runtime_control_input(token,sequence,request,false,false,true,0,input_until,assigned_id,error);
}
bool p4_runtime_machine(P4MachineSettings *out){if(!out)return false;portENTER_CRITICAL(&state_lock);*out=machine;portEXIT_CRITICAL(&state_lock);return true;}
/* Caller holds state_lock. Reads and writes share the existing owner/epoch
 * admission; a UI snapshot alone can never authorize this transaction. */
static bool nc_request_quiet_locked(const P4ControlSnapshot *c,bool off,bool hold){
    if(!have_request)return !request_pending;
    const P4ControlRequest *a=&active_request,*p=&pending_request;
    bool quiet=a->epoch==c->epoch&&!a->aux_mask&&
        ((hold&&a->mode==P4_CONTROL_HOLD&&!a->id&&a->axis==-1)||
         (off&&(a->mode==P4_CONTROL_STOP||a->mode==P4_CONTROL_AUX)&&!a->id&&a->axis==-1)||
         (hold&&a->id&&a->id==c->command_id&&
          (a->mode==P4_CONTROL_ABSOLUTE||a->mode==P4_CONTROL_HOME||(a->mode==P4_CONTROL_VELOCITY&&a->velocity_mm_s==0.)||
           (a->mode==P4_CONTROL_JOG&&!manual_request_driving(a)))));
    /* A queued heartbeat may differ only in sequence/deadline. In particular,
     * never retire a new ID or a changed goal merely because the last PDO held. */
    return quiet&&(!request_pending||
        (p->epoch==a->epoch&&p->id==a->id&&p->mode==a->mode&&p->axis==a->axis&&p->target_count==a->target_count&&
         p->velocity_mm_s==a->velocity_mm_s&&p->speed_mm_s==a->speed_mm_s&&p->acceleration==a->acceleration&&
         p->deceleration==a->deceleration&&p->aux_mask==a->aux_mask&&p->pause==a->pause&&
         p->jog_touch==a->jog_touch&&!memcmp(p->jog_velocity_mm_s,a->jog_velocity_mm_s,sizeof(a->jog_velocity_mm_s))&&
         p->event_index==a->event_index&&p->event_nonce==a->event_nonce));
}
static bool nc_config_quiet_locked(const char *token,uint64_t epoch,uint64_t now,bool reserved){
    const P4ControlSnapshot *c=&state.control;
    bool running=state.master.state==P4_MASTER_OPERATIONAL&&state.master.opened;
    bool off=c->enable_mask==0&&(c->mode==P4_CONTROL_STOP||c->mode==P4_CONTROL_AUX);
    bool hold=c->mode==P4_CONTROL_HOLD&&c->finished&&c->reference_mask==7&&c->enable_mask==7;
    bool ok=(reserved||(token_matches(token)&&now<owner_until))&&epoch==controller_epoch&&c->epoch==epoch&&state.boot_verified&&
        (state.control_configured||(reserved&&nc_configuration.pending&&!nc_configuration.preserve_reference&&nc_configuration.epoch==epoch))&&
        !c->fault&&(off||hold)&&!c->output.aux_mask&&
        !atomic_load(&stop_requested)&&(reserved?state.mode==P4_CONFIGURING:(state.mode==P4_RUNNING||state.mode==P4_IDLE))&&
        !state.shadow_active&&!state.benchmark_active&&!state.program_preparing&&!state.program_ready&&
        !program_producer_active&&!program.handed_off&&!program_claim.active&&!c->program_attached&&!c->program_active&&!c->recovery_active&&
        !event_ack_pending&&nc_request_quiet_locked(c,off,hold)&&
        !state.master.recovery_active&&(state.master.outputs[0]&~P4_MASTER_ALIVE_MASK)==0;
    if(running)ok=ok&&state.master.fault==P4_MASTER_FAULT_NONE&&c->sample_us&&now>=c->sample_us&&now-c->sample_us<=10000;
    else ok=ok&&state.master.state==P4_MASTER_STOPPED&&!state.master.opened&&off&&state.master.all_outputs_zero;
    for(unsigned a=0;a<3;a++){
        unsigned control=hold?5:0;
        ok=ok&&c->output.control[a]==control&&!c->output.velocity[a]&&c->planned_velocity[a]==0.&&c->output_velocity[a]==0.;
        for(unsigned b=0;b<8;b++)ok=ok&&state.master.outputs[1+8*a+b]==(b==4?control:0);
    }
    return ok;
}
bool p4_runtime_save_nc_config_checked_result(const char *token,uint64_t epoch,const P4MachineSettings *expected,
    const P4MachineSettings *candidate,P4StorageCommit *commit,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    p4_storage_commit_reset(commit);
    if(!token||!epoch||!expected||!candidate){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21119);return false;}
    typedef struct {P4MachineSettings next,base;P4ControlConfig config;P4MasterMotionCaps caps;} Preparation;
    Preparation *p=calloc(1,sizeof(*p));if(!p){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21118);return false;}
    p->next=*candidate;p->base=*candidate;
    bool preserve=true;
    for(unsigned a=0;a<3;a++){
        const P4AxisSettings *old=&expected->axis[a];P4AxisSettings *base=&p->base.axis[a];
        preserve=preserve&&old->mm_per_rev==candidate->axis[a].mm_per_rev&&old->min_mm==candidate->axis[a].min_mm&&
            old->max_mm==candidate->axis[a].max_mm&&old->home_mm==candidate->axis[a].home_mm;
        base->mm_per_rev=old->mm_per_rev;base->min_mm=old->min_mm;base->max_mm=old->max_mm;base->home_mm=old->home_mm;
        base->max_speed=old->max_speed;base->acceleration=old->acceleration;base->deceleration=old->deceleration;
        base->home_seek_mm_s=old->home_seek_mm_s;base->home_release_mm_s=old->home_release_mm_s;
    }
    bool valid=p4_machine_settings_valid(expected)&&p4_machine_settings_rederive(&p->base,error)&&
        !memcmp(&p->base,expected,sizeof(*expected))&&p4_machine_settings_rederive(&p->next,error)&&
        p4_config_control(&p->next,&p->config)&&p4_master_prepare_motion_caps(&p->next,&p->caps);
    if(!valid){if(error&&!error->id)pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21117);free(p);return false;}
    uint64_t generation=0,revision=0;bool allowed=false,unchanged=false;
    portENTER_CRITICAL(&state_lock);
    if(nc_config_quiet_locked(token,epoch,(uint64_t)esp_timer_get_time(),false)&&!state.files_saving&&!state.nc_config_saving&&!nc_configuration.pending&&
       !memcmp(&machine,expected,sizeof(machine))&&state.stored_limits_revision<UINT64_MAX&&controller_epoch<UINT64_MAX&&preparation_generation<UINT64_MAX){
        unchanged=!memcmp(&p->next,&machine,sizeof(machine));allowed=true;
        if(!unchanged){
            state.mode=P4_CONFIGURING;state.files_saving=state.nc_config_saving=true;generation=++preparation_generation;revision=state.stored_limits_revision+1;
            boot_autostart_pending=false;
            /* Freeze only an already confirmed stop. Terminal ABS/HOME/VEL0
             * heartbeats must not keep resubmitting an old operation while SD
             * persists the new NC frame. A held drive still needs its lease. */
            if(state.control.mode==P4_CONTROL_HOLD){
                active_request=(P4ControlRequest){.epoch=epoch,.sequence=++request_sequence,
                    .deadline_us=(uint64_t)esp_timer_get_time()+P4_CONTROL_LEASE_US-UINT64_C(10000),
                    .mode=P4_CONTROL_HOLD,.axis=-1};
                pending_request=active_request;have_request=request_pending=true;
            }else have_request=request_pending=false;
            clear_touch_input_locked();
        }
    }
    portEXIT_CRITICAL(&state_lock);
    if(!allowed){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21116);free(p);return false;}
    if(unchanged){free(p);return true;}
    xSemaphoreTake(files_lock,portMAX_DELAY);
    bool saved=p4_file_service_save_settings(&p->next,commit,error);
    xSemaphoreGive(files_lock);
    portENTER_CRITICAL(&state_lock);
    bool current=saved&&preparation_generation==generation&&nc_config_quiet_locked(token,epoch,(uint64_t)esp_timer_get_time(),true)&&
        !memcmp(&machine,expected,sizeof(machine));
    if(saved){
        machine=p->next;state.machine_config_valid=true;pipnc_diagnostic_clear(&state.machine_error);state.workspace_pending=true;state.stored_limits_revision=revision;
        const bool live=state.master.state==P4_MASTER_OPERATIONAL&&state.master.opened&&!state.master.fault;
        const bool detached=!state.control.fault&&state.mode!=P4_FAULT&&
            (live||(state.master.state==P4_MASTER_STOPPED&&!state.master.opened&&state.master.all_outputs_zero));
        if(current||detached){
            if(!current){if(live)request_stop_locked();state.mode=P4_CONFIGURING;}
            nc_configuration=(NCConfiguration){.config=p->config,.caps=p->caps,.epoch=controller_epoch,.generation=preparation_generation,
                .limits_revision=revision,.preserve_reference=current&&preserve,.pending=true,.detached=!current};
            pipnc_diagnostic_clear(&state.workspace_error);state.workspace_message=p4_message(P4_MSG_NONE);
            if(!nc_configuration.preserve_reference)state.control_configured=false;
        }else{
            /* A real bus/native fault retains its existing protection. The
             * committed configuration can bind when that closed service is
             * explicitly or automatically reinitialized; no extra bus stop. */
            state.control_configured=false;reconfigure_pending=true;
            state.workspace_message=p4_message(P4_MSG_RUNTIME_NC_APPLY_CANCELLED);
        }
    }else if(state.mode==P4_CONFIGURING){
        /* A failed disk transaction is not a change of the validated active
         * RAM configuration. No new values/revision or motion are published. */
        state.mode=state.master.state==P4_MASTER_OPERATIONAL&&state.master.opened?P4_RUNNING:P4_IDLE;
    }
    state.files_saving=state.nc_config_saving=false;
    portEXIT_CRITICAL(&state_lock);free(p);if(saved)pipnc_diagnostic_clear(error);return saved;
}
bool p4_runtime_save_nc_config_checked(const char *token,uint64_t epoch,const P4MachineSettings *expected,
    const P4MachineSettings *candidate,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    return p4_runtime_save_nc_config_checked_result(token,epoch,expected,candidate,NULL,error);
}
/* File mutation owns only persistence admission, never a firmware or bus
 * mode. CORE STOP/latched notices and WLAN availability are not file errors. */
static bool files_quiet_locked(const char *token,uint64_t epoch,bool checked,bool reserved,uint64_t now){
    const P4ControlSnapshot *c=&state.control;
    const bool off=!c->enable_mask&&(c->mode==P4_CONTROL_STOP||c->mode==P4_CONTROL_AUX);
    const bool hold=c->mode==P4_CONTROL_HOLD&&c->finished&&!c->fault&&c->reference_mask==7&&c->enable_mask==7;
    const bool current_epoch=(!checked&&!epoch)||epoch==controller_epoch;
    bool ok=state.boot_verified&&(state.mode==P4_IDLE||state.mode==P4_RUNNING||state.mode==P4_FAULT)&&
        (reserved||!state.files_saving)&&!state.nc_config_saving&&!reconfigure_pending&&!nc_configuration.pending&&
        !atomic_load(&stop_requested)&&current_epoch&&(!checked||(token_matches(token)&&now<owner_until))&&
        (off||hold)&&(!hold||request_sequence<UINT64_MAX)&&!c->output.aux_mask&&!state.shadow_active&&!state.benchmark_active&&!state.program_preparing&&!state.program_ready&&
        !program_producer_active&&!program.handed_off&&!program_claim.active&&!c->program_attached&&!c->program_active&&!c->recovery_active&&
        !event_ack_pending&&nc_request_quiet_locked(c,off,hold)&&!state.master.recovery_active&&
        (state.master.outputs[0]&~P4_MASTER_ALIVE_MASK)==0;
    if(state.master.state==P4_MASTER_OPERATIONAL){
        const P4MasterSnapshot *m=&state.master;
        ok=ok&&m->opened&&m->mapped&&m->inputs_valid&&!m->fault&&m->last_wkc==P4_MASTER_EXPECTED_WKC&&m->aggregate_al_state==8&&
            m->sample_time_us&&now>=m->sample_time_us&&now-m->sample_time_us<=10000&&
            (!c->configured||(c->epoch==controller_epoch&&c->sample_us&&now>=c->sample_us&&now-c->sample_us<=10000));
    }else ok=ok&&!state.master.opened&&state.master.state==P4_MASTER_STOPPED&&state.master.all_outputs_zero&&off;
    for(unsigned a=0;a<3;a++){
        const unsigned control=hold?5U:0U;
        ok=ok&&c->output.control[a]==control&&!c->output.velocity[a]&&c->planned_velocity[a]==0.&&c->output_velocity[a]==0.;
        for(unsigned byte=0;byte<8;byte++)ok=ok&&state.master.outputs[1+8*a+byte]==(byte==4?control:0);
    }
    return ok;
}
bool p4_runtime_begin_update(bool allow_running_bus){
    portENTER_CRITICAL(&state_lock);
    const uint64_t now=(uint64_t)esp_timer_get_time();
    const bool running=state.mode==P4_RUNNING&&state.master.state==P4_MASTER_OPERATIONAL;
    const bool closed=state.master.state==P4_MASTER_STOPPED&&!state.master.opened&&
        (state.mode==P4_IDLE||(allow_running_bus&&state.mode==P4_FAULT));
    const bool allowed=(closed||(allow_running_bus&&running))&&files_quiet_locked(NULL,0,false,false,now);
    if(allowed){
        update_origin=state.mode;
        state.mode=P4_UPDATING;
        if(running)request_stop_locked(); /* UPDATING selects the existing CPU1 master stop and blocks new starts. */
    }
    portEXIT_CRITICAL(&state_lock);
    if(!allowed||!running)return allowed;

    /* Wait outside the lock. Flash starts only after CPU1 has closed the
     * cyclic worker and published zero outputs. SAFE-OP is best effort. */
    const uint64_t shutdown_at=now+UINT64_C(1000000);
    do{
        portENTER_CRITICAL(&state_lock);
        const bool reserved=state.mode==P4_UPDATING;
        const bool stopped=state.master.state==P4_MASTER_STOPPED&&!state.master.opened&&state.master.all_outputs_zero&&
            !state.control.enable_mask&&!state.control.output.aux_mask;
        portEXIT_CRITICAL(&state_lock);
        if(!reserved)return false;
        if(stopped)return true;
        vTaskDelay(1);
    }while((uint64_t)esp_timer_get_time()<shutdown_at);
    p4_runtime_end_update();
    return false;
}
void p4_runtime_end_update(void){
    portENTER_CRITICAL(&state_lock);
    if(state.mode==P4_UPDATING){
        if(update_origin==P4_FAULT)state.mode=P4_FAULT;
        else state.mode=state.master.opened?P4_STOPPING:P4_IDLE;
    }
    portEXIT_CRITICAL(&state_lock);
}
static bool files_begin(const char *token,uint64_t epoch,bool checked,bool mutating,bool closed_only,PipNcDiagnostic *error){
    if(mutating){
        portENTER_CRITICAL(&state_lock);
        bool allowed=files_quiet_locked(token,epoch,checked,false,(uint64_t)esp_timer_get_time())&&
            (!closed_only||(state.master.state==P4_MASTER_STOPPED&&!state.master.opened));
        if(allowed){
            state.files_saving=true;
            /* Keep only the confirmed HOLD, not a finished HOME/ABS identity
             * whose later renewal could look like fresh work during the save. */
            if(state.control.mode==P4_CONTROL_HOLD){
                active_request=(P4ControlRequest){.epoch=controller_epoch,.sequence=++request_sequence,
                    .deadline_us=(uint64_t)esp_timer_get_time()+P4_CONTROL_LEASE_US-UINT64_C(10000),.mode=P4_CONTROL_HOLD,.axis=-1};
                pending_request=active_request;have_request=request_pending=true;
            }else have_request=request_pending=false;
            clear_touch_input_locked();
        }
        portEXIT_CRITICAL(&state_lock);
        if(!allowed){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21115);return false;}
    }
    xSemaphoreTake(files_lock,portMAX_DELAY);
    if(mutating){
        portENTER_CRITICAL(&state_lock);
        bool current=files_quiet_locked(token,epoch,checked,true,(uint64_t)esp_timer_get_time())&&
            (!closed_only||(state.master.state==P4_MASTER_STOPPED&&!state.master.opened));
        if(!current)state.files_saving=false;
        portEXIT_CRITICAL(&state_lock);
        if(!current){xSemaphoreGive(files_lock);pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21114);return false;}
    }
    return true;
}
bool p4_runtime_files_begin(bool mutating,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);return files_begin(NULL,0,false,mutating,false,error);}
bool p4_runtime_files_try_read(PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    return xSemaphoreTake(files_lock,0)==pdTRUE||pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21105);
}
bool p4_runtime_files_begin_checked(const char *token,uint64_t epoch,bool mutating,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    return files_begin(token,epoch,true,mutating,false,error);
}
bool p4_runtime_program_file_write_begin(uint64_t epoch,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!epoch)return pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21115);
    return files_begin(NULL,epoch,false,true,false,error);
}
void p4_runtime_files_end(bool mutating){
    xSemaphoreGive(files_lock);
    if(mutating){portENTER_CRITICAL(&state_lock);state.files_saving=false;portEXIT_CRITICAL(&state_lock);}
}
bool p4_runtime_save_machine_result(const void *data,size_t length,P4StorageCommit *commit,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    p4_storage_commit_reset(commit);
    if(!files_begin(NULL,0,false,true,true,error)){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21113);return false;}
    P4MachineSettings next;
    bool saved=p4_file_service_save_machine(data,length,&next,commit,error);
    if(!saved){p4_runtime_files_end(true);return false;}
    portENTER_CRITICAL(&state_lock);machine=next;state.machine_config_valid=true;pipnc_diagnostic_clear(&state.machine_error);
    state.mode=P4_CONFIGURING;reconfigure_pending=true;state.shadow_passed=false;portEXIT_CRITICAL(&state_lock);p4_runtime_files_end(true);return true;
}
bool p4_runtime_save_machine(const void *data,size_t length,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);return p4_runtime_save_machine_result(data,length,NULL,error);}
bool p4_runtime_recover_machine(bool restore_backup,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!files_begin(NULL,0,false,true,true,error)){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21112);return false;}
    P4MachineSettings next;
    bool recovered=p4_file_service_recover_machine(restore_backup,&next,error);
    portENTER_CRITICAL(&state_lock);
    if(recovered){machine=next;state.machine_config_valid=true;state.shadow_passed=false;pipnc_diagnostic_clear(&state.machine_error);state.mode=P4_CONFIGURING;reconfigure_pending=true;}
    portEXIT_CRITICAL(&state_lock);p4_runtime_files_end(true);return recovered;
}
bool p4_runtime_clear_program(const char *token,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    const uint64_t now=(uint64_t)esp_timer_get_time();bool allowed=false;
    portENTER_CRITICAL(&state_lock);
    if(token_matches(token)&&now<owner_until&&!state.files_saving&&!state.program_preparing&&!program.handed_off&&!program_claim.active&&!request_pending){
        program.ready=false;program_invalidate_locked();
        allowed=true;
    }
    portEXIT_CRITICAL(&state_lock);
    if(!allowed)pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21111);
    return allowed;
}
bool p4_runtime_save_workspace_checked_result(const char *token,const P4MachineSettings *candidate,const P4MachineSettings *expected,P4StorageCommit *commit,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    p4_storage_commit_reset(commit);
    if(!candidate||!expected){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21110);return false;}
    P4MachineSettings next=*candidate,current;
    if(!p4_machine_settings_rederive(&next,error))return false;
    p4_runtime_machine(&current);
    if(!p4_machine_settings_core_equal(&current,&next))
        return pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21109);
    P4ControlConfig cfg;
    if(!p4_config_control(&next,&cfg))return false;
    const uint64_t now=(uint64_t)esp_timer_get_time();bool allowed=false;uint64_t revision=0,epoch=0;
    portENTER_CRITICAL(&state_lock);
    bool held=state.control.reference_mask==7&&state.control.enable_mask==7&&state.control.mode==P4_CONTROL_HOLD&&!state.control.fault&&state.control.output.aux_mask==0;
    for(unsigned a=0;a<3;a++)held=held&&state.control.output.control[a]==5&&state.control.output.velocity[a]==0&&state.control.output_velocity[a]==0.&&state.control.planned_velocity[a]==0.;
    if(token_matches(token)&&now<owner_until&&state.mode==P4_RUNNING&&!state.files_saving&&!atomic_load(&stop_requested)&&held&&
       !memcmp(&machine,expected,sizeof(machine))&&
       state.control.sample_us&&now>=state.control.sample_us&&now-state.control.sample_us<=10000&&!program.handed_off&&
       !state.program_ready&&!state.program_preparing&&!program_producer_active&&!program_claim.active&&!request_pending&&!event_ack_pending){
        state.mode=P4_CONFIGURING;state.files_saving=true;revision=state.control.limits_revision+1;epoch=controller_epoch;allowed=true;
    }
    portEXIT_CRITICAL(&state_lock);
    if(!allowed){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21108);return false;}
    xSemaphoreTake(files_lock,portMAX_DELAY);
    bool saved=p4_file_service_save_pos(&next,&next,commit,error);
    xSemaphoreGive(files_lock);
    portENTER_CRITICAL(&state_lock);
    if(saved){
        machine=next;workspace_config=cfg;workspace_epoch=epoch;
        workspace_limits=(P4ControlLimits){.revision=revision,.z_guard=cfg.work_enabled&&cfg.work.z_guard};
        for(unsigned a=0;a<3;a++){
            workspace_limits.min_count[a]=cfg.work_enabled?(int64_t)llround(cfg.work.min[a]*cfg.counts_per_mm[a]):cfg.min_count[a];
            workspace_limits.max_count[a]=cfg.work_enabled?(int64_t)llround(cfg.work.max[a]*cfg.counts_per_mm[a]):cfg.max_count[a];
        }
        workspace_pending=true;state.workspace_pending=true;pipnc_diagnostic_clear(&state.workspace_error);state.workspace_message=p4_message(P4_MSG_NONE);state.stored_limits_revision=revision;
    }else if(state.mode==P4_CONFIGURING){
        state.mode=state.master.state==P4_MASTER_OPERATIONAL&&state.master.opened?P4_RUNNING:P4_IDLE;
    }
    state.files_saving=false;
    portEXIT_CRITICAL(&state_lock);return saved;
}
bool p4_runtime_save_workspace_checked(const char *token,const P4MachineSettings *candidate,const P4MachineSettings *expected,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    return p4_runtime_save_workspace_checked_result(token,candidate,expected,NULL,error);
}
bool p4_runtime_save_workspace(const char *token,const P4MachineSettings *candidate,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    P4MachineSettings expected;p4_runtime_machine(&expected);
    return p4_runtime_save_workspace_checked(token,candidate,&expected,error);
}
typedef struct {
    char *source;cJSON *compile_context;char name[96];double percent;uint64_t id,generation;
    P4MachineSettings machine;P4ControlConfig config;P4ControlSnapshot snapshot;
    cJSON *tools;
    PipNcDiagnostic tools_error;
    bool admit;
} ProgramPreparation;
static uint64_t last_preparation_id;
void p4_runtime_cancel_program_preparation(const char *token,uint64_t epoch,uint64_t id){
    portENTER_CRITICAL(&state_lock);
    const bool preparing=state.program_preparing&&program_preparation_generation==preparation_generation;
    const bool ready=state.program_ready&&state.program_id==id&&program_generation==preparation_generation;
    if(token_matches(token)&&epoch==controller_epoch&&id&&id==last_preparation_id&&
       (preparing||ready)&&!program.handed_off&&!program_claim.active&&
       !(have_request&&active_request.mode==P4_CONTROL_PROGRAM&&active_request.id==id))
        program_invalidate_locked();
    portEXIT_CRITICAL(&state_lock);
}
bool p4_runtime_abort_program(const char *token,uint64_t epoch,uint64_t id,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&state_lock);
    bool current=token_matches(token)&&now<owner_until&&epoch==controller_epoch&&id&&
        ((state.program_preparing&&last_preparation_id==id)||
         (state.program_id==id&&(state.program_ready||program.handed_off||program_claim.active||
             (request_pending&&pending_request.mode==P4_CONTROL_PROGRAM&&pending_request.id==id))));
    if(current)request_stop_locked();
    portEXIT_CRITICAL(&state_lock);
    return current||pipnc_diagnostic_fail(error,PIPNC_DIAG_UI_PROGRAM_RUN_IDENTITY);
}
uint64_t p4_runtime_program_preparation_id(const char *token,uint64_t epoch){
    const uint64_t now=(uint64_t)esp_timer_get_time();uint64_t id=0;
    portENTER_CRITICAL(&state_lock);
    if(token_matches(token)&&now<owner_until&&controller_epoch==epoch&&
       (state.mode==P4_IDLE||state.mode==P4_RUNNING))id=last_preparation_id;
    portEXIT_CRITICAL(&state_lock);return id;
}
/* CPU0 owns the sole producer pin. A ready horizon is not a complete plan:
 * this task continues replenishment while CPU1 executes, and stays available
 * at a confirmed pause for an explicit future-window override. */
static void program_produce(P4Program *producer,uint64_t generation,uint64_t epoch){
    for(;;){
        portENTER_CRITICAL(&state_lock);
        bool current=program_generation==generation&&preparation_generation==generation&&controller_epoch==epoch&&
            program.stream==producer->stream&&!atomic_load(&stop_requested)&&
            (program.ready||program.handed_off||program_claim.active);
        portEXIT_CRITICAL(&state_lock);
        if(!current)break;
        if(p4_program_produce_step(producer,32)<0){
            portENTER_CRITICAL(&state_lock);
            if(program_generation==generation&&preparation_generation==generation&&controller_epoch==epoch&&
               program.stream==producer->stream&&!atomic_load(&stop_requested)){
                program.ready=false;state.program_ready=false;
                state.program_message=p4_message_present(producer->message)?producer->message:p4_message(P4_MSG_STREAM_PREPARE);
            }
            portEXIT_CRITICAL(&state_lock);break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    p4_stream_cancel(producer->stream);
    while(!p4_stream_producer_done(producer->stream)){
        (void)p4_program_produce_step(producer,32);vTaskDelay(pdMS_TO_TICKS(1));
    }
    portENTER_CRITICAL(&state_lock);
    if(program_generation==generation&&program.stream==producer->stream){program_producer_active=false;state.program_producer_active=false;}
    portEXIT_CRITICAL(&state_lock);
}
static void program_prepare_task(void *arg){
    ProgramPreparation *input=arg;P4Program next={0};
    const cJSON *selected=cJSON_GetObjectItemCaseSensitive(input->tools,"selected_tool");
    bool success=input->tools&&p4_program_prepare_with_context(&next,input->source,input->name,input->id,&input->machine,&input->config,&input->snapshot,input->admit,input->percent,input->tools,cJSON_IsNumber(selected)?selected->valueint:0,input->compile_context);
    if(!input->tools)next.error=input->tools_error;
    cJSON_Delete(input->tools);
    char *document=next.document?native_program_json_print(next.document):NULL;
    if(!document)success=next.ready=false;
    /* The immutable blob supplies source/CODE reads. The stream's stable IR
     * owns analytic geometry independently, so no cached JSON tree is kept. */
    cJSON_Delete(next.document);next.document=NULL;
    xSemaphoreTake(program_lock,portMAX_DELAY);
    P4Program old={0},producer={0};char *old_document=NULL;
    portENTER_CRITICAL(&state_lock);
    bool current=state.program_preparing&&program_preparation_generation==input->generation&&preparation_generation==input->generation&&controller_epoch==input->snapshot.epoch&&
        !program.handed_off&&!program_claim.active&&!program_producer_active;
    if(current){
        old=program;old_document=program_document;
        program=next;memset(&next,0,sizeof(next));program_document=document;document=NULL;
        published_stream=program.stream;
        program_generation=input->generation;
        if(success&&program.ready&&program.stream){producer=program;program_producer_active=true;state.program_producer_active=true;}
        state.program_id=input->id;state.program_ready=success&&program.ready;state.program_motion_count=program.motion_count;state.program_event_count=program.event_count;state.program_estimated_seconds=program.estimated_seconds;
        memcpy(state.program_offset_count,program.offset_count,sizeof(state.program_offset_count));
        snprintf(state.program_name,sizeof(state.program_name),"%s",program.name);snprintf(state.program_key,sizeof(state.program_key),"%s",program.key);
        state.program_error=program.error;state.program_message=program.message;
    }
    if(program_preparation_generation==input->generation){state.program_preparing=false;program_preparation_generation=0;}
    portEXIT_CRITICAL(&state_lock);
    xSemaphoreGive(program_lock);
    p4_program_dispose(&old);cJSON_free(old_document);
    p4_program_dispose(&next);cJSON_free(document);
    const uint64_t generation=input->generation,epoch=input->snapshot.epoch;
    cJSON_Delete(input->compile_context);free(input->source);free(input);
    if(producer.stream)program_produce(&producer,generation,epoch);
    vTaskDelete(NULL);
}
char *p4_runtime_program_document(void){
    return p4_runtime_program_document_bound(NULL);
}
char *p4_runtime_program_document_bound(P4RuntimeSnapshot *snapshot){
    if(!program_lock)return NULL;
    xSemaphoreTake(program_lock,portMAX_DELAY);
    char *result=program_document?strdup(program_document):NULL;
    if(snapshot)p4_runtime_snapshot(snapshot);
    xSemaphoreGive(program_lock);return result;
}
bool p4_runtime_prepare_program_snapshot(const char *token,const char *source,const char *name,double percent,
    const cJSON *context,cJSON *tools,PipNcDiagnostic tools_error,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!source||!source[0]||strlen(source)>P4_PROGRAM_SOURCE_MAX||!isfinite(percent)||percent<1.||percent>100.||(context&&!cJSON_IsObject(context))){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21107);return false;}
    ProgramPreparation *input=calloc(1,sizeof(*input));if(!input){pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21106);return false;}
    input->source=strdup(source);input->compile_context=context?cJSON_Duplicate(context,true):NULL;
    if(!input->source||(context&&!input->compile_context)){cJSON_Delete(input->compile_context);free(input->source);free(input);pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21106);return false;}
    snprintf(input->name,sizeof(input->name),"%s",name&&*name?name:"");input->percent=percent;
    input->tools=tools;input->tools_error=tools_error;
    bool allowed=false;const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&state_lock);
    if(token_matches(token)&&now<owner_until&&!(core_status_bits_locked(now)&P4_CORE_MOTION_INHIBIT_MASK)&&!state.files_saving&&!state.program_preparing&&!state.benchmark_active&&!state.shadow_active&&!program.handed_off&&!program_claim.active&&!program_producer_active&&!request_pending&&
       (state.mode==P4_IDLE||state.mode==P4_RUNNING)&&
       !jog_in_progress_locked()&&!state.control.program_active&&!state.control.recovery_active){
        bool stationary=true;for(unsigned a=0;a<3;a++)if(state.control.output_velocity[a]!=0.||state.control.planned_velocity[a]!=0.)stationary=false;
        if(stationary){input->machine=machine;input->config=controller_config;input->snapshot=state.control;input->snapshot.epoch=controller_epoch;
            input->admit=state.mode==P4_RUNNING&&state.control.reference_mask==7&&!state.control.fault;
            input->id=++command_id;last_preparation_id=input->id;input->generation=++preparation_generation;program_preparation_generation=input->generation;state.program_preparing=true;state.program_ready=false;pipnc_diagnostic_clear(&state.program_override_error);state.program_override_message=p4_message(P4_MSG_NONE);terminal_result_valid=false;allowed=true;}
    }
    portEXIT_CRITICAL(&state_lock);
    if(!allowed){cJSON_Delete(input->compile_context);free(input->source);free(input);pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21105);return false;}
    if(xTaskCreatePinnedToCore(program_prepare_task,"p4_compile",16384,input,1,NULL,0)!=pdPASS){
        portENTER_CRITICAL(&state_lock);if(program_preparation_generation==input->generation){state.program_preparing=false;program_preparation_generation=0;}portEXIT_CRITICAL(&state_lock);cJSON_Delete(input->compile_context);free(input->source);free(input);pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21104);return false;
    }
    return true;
}
/* Caller holds state_lock. The producer may have filled the entire remainder
 * of a short program before an override arrives. CPU1 owns the playback rate. */
static bool program_override_current_locked(const char *token,uint64_t epoch,uint64_t id,uint64_t now){
    return token_matches(token)&&now<owner_until&&epoch==controller_epoch&&id&&
        id==state.program_id&&id==state.control.program_id&&state.control.program_active&&
        !atomic_load(&stop_requested)&&!(core_status_bits_locked(now)&P4_CORE_MOTION_INHIBIT_MASK)&&
        !state.program_preparing&&program.handed_off&&program_generation==preparation_generation;
}
bool p4_runtime_override(const char *token,uint64_t epoch,uint64_t id,double percent,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    bool allowed=false;const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&state_lock);
    if(isfinite(percent)&&percent>=1.&&percent<=100.&&state.control.can_override&&program_override_current_locked(token,epoch,id,now)){
        uint64_t latest=state.control.override_revision;
        /* Admission can race a consumed request whose cyclic snapshot is
         * still unpublished. Revisions also order mailbox replacements. */
        if(override_epoch==epoch&&override_id==id&&override_generation==program_generation&&override_revision>latest)latest=override_revision;
        if(latest<TRAJECTORY_MAX_OVERRIDE_REVISION){
            override_percent=percent;override_revision=latest+1;
            override_epoch=epoch;override_id=id;override_generation=program_generation;
            memcpy(override_owner,owner_token,sizeof(override_owner));
            override_begin_pending=true;pipnc_diagnostic_clear(&state.program_override_error);state.program_override_message=p4_message(P4_MSG_NONE);allowed=true;
        }
    }
    portEXIT_CRITICAL(&state_lock);
    if(allowed)return true;
    pipnc_diagnostic_fail(error,PIPNC_DIAG_RUNTIME_21103);return false;
}
static void publish_master(void) {
    P4MasterSnapshot snapshot;p4_master_snapshot(&snapshot);
    portENTER_CRITICAL(&state_lock);state.master=snapshot;portEXIT_CRITICAL(&state_lock);
}
static bool IRAM_ATTR alarm_callback(gptimer_handle_t timer,const gptimer_alarm_event_data_t *event,void *ctx) {
    (void)timer;(void)ctx;
    uint32_t late=event->count_value>event->alarm_value?event->count_value-event->alarm_value:0;
    if(late>atomic_load(&alarm_max_lateness))atomic_store(&alarm_max_lateness,late);
    BaseType_t wake=pdFALSE;vTaskNotifyGiveFromISR(realtime_task,&wake);return wake==pdTRUE;
}
/* Explicit CPU0 benchmark only. The real controller, program and references
 * are never handed these private synthetic planning inputs or buffers. */
static void benchmark_plan(P4PlanBenchmarkResult *out,bool *available){
    typedef struct {P4MachineSettings machine;P4ControlConfig config;} Inputs;
    memset(out,0,sizeof(*out));*available=false;
    Inputs *inputs=malloc(sizeof(*inputs));
    if(!inputs){pipnc_diagnostic_fail(&out->error,PIPNC_DIAG_RUNTIME_21102);return;}
    portENTER_CRITICAL(&state_lock);
    bool allowed=state.mode==P4_BENCHMARK&&state.benchmark_active&&state.master.state==P4_MASTER_STOPPED&&!atomic_load(&stop_requested);
    if(allowed){inputs->machine=machine;inputs->config=controller_config;}
    portEXIT_CRITICAL(&state_lock);
    char *source=NULL;size_t length=0;bool loaded=false;
    if(allowed){
        xSemaphoreTake(files_lock,portMAX_DELAY);
        portENTER_CRITICAL(&state_lock);
        allowed=state.mode==P4_BENCHMARK&&state.master.state==P4_MASTER_STOPPED&&!atomic_load(&stop_requested);
        portEXIT_CRITICAL(&state_lock);
        if(allowed)loaded=p4_file_service_benchmark_source(&source,&length,&out->error);
        xSemaphoreGive(files_lock);
    }
    if(loaded){
        portENTER_CRITICAL(&state_lock);
        allowed=state.mode==P4_BENCHMARK&&state.master.state==P4_MASTER_STOPPED&&!atomic_load(&stop_requested);
        portEXIT_CRITICAL(&state_lock);
        if(allowed){*available=true;(void)p4_plan_benchmark_run(out,source,&inputs->machine,&inputs->config);}
    }
    if(!allowed)pipnc_diagnostic_fail(&out->error,PIPNC_DIAG_RUNTIME_21101);
    else if(!loaded&&!out->error.id)pipnc_diagnostic_fail(&out->error,PIPNC_DIAG_RUNTIME_21100);
    free(source);free(inputs);
}
static void benchmark_task(void *arg) {
    (void)arg;P4BenchmarkResult result;p4_benchmark_run(&result);
    P4PlanBenchmarkResult plan;bool plan_available=false;
    benchmark_plan(&plan,&plan_available);
    portENTER_CRITICAL(&state_lock);
    state.plan_benchmark=plan;state.plan_benchmark_available=plan_available;
    state.benchmark=result;state.benchmark_available=true;state.benchmark_active=false;
    if(state.mode==P4_BENCHMARK)state.mode=P4_IDLE;
    portEXIT_CRITICAL(&state_lock);vTaskDelete(NULL);
}
static void publish_control(void) {
    P4ControlSnapshot snapshot;p4_control_snapshot(&controller,&snapshot);
    portENTER_CRITICAL(&state_lock);bool terminal=terminal_result_valid;portEXIT_CRITICAL(&state_lock);
    if(terminal&&!snapshot.fault&&!snapshot.program_id&&terminal_result.epoch==snapshot.epoch){
        snapshot.program_id=terminal_result.program_id;snapshot.program_finished=true;
        snapshot.program_boundary=terminal_result.program_boundary;snapshot.event_index=terminal_result.event_index;
        snapshot.program_source_line=terminal_result.program_source_line;snapshot.program_source_index=terminal_result.program_source_index;
        snapshot.program_piece_index=terminal_result.program_piece_index;snapshot.program_elapsed_seconds=terminal_result.program_elapsed_seconds;
        snapshot.program_total_seconds=terminal_result.program_total_seconds;snapshot.program_progress_mm=terminal_result.program_progress_mm;
        snapshot.program_piece_progress_mm=terminal_result.program_piece_progress_mm;snapshot.program_phase=P4_PHASE_COMPLETE;snapshot.program_error=p4_message(P4_MSG_NONE);
        snapshot.program_streaming=terminal_result.program_streaming;snapshot.program_total_known=terminal_result.program_total_known;
        snapshot.program_buffered_seconds=terminal_result.program_buffered_seconds;
        snapshot.program_window_generation=terminal_result.program_window_generation;snapshot.program_published_generation=terminal_result.program_published_generation;
        snapshot.program_acknowledged_generation=terminal_result.program_acknowledged_generation;
    }
    portENTER_CRITICAL(&state_lock);state.control=snapshot;portEXIT_CRITICAL(&state_lock);
}
static void configure_controller(void) {
    P4MachineSettings copy;p4_runtime_machine(&copy);
    P4ControlConfig config;const bool valid=p4_config_control(&copy,&config);
    portENTER_CRITICAL(&state_lock);controller_config=config;new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);
    const bool ready=valid&&p4_control_init(&controller,controller_epoch,&controller_config);
    if(!ready){uint64_t output_sequence=controller.output_sequence;memset(&controller,0,sizeof(controller));controller.epoch=controller_epoch;controller.output_sequence=output_sequence;}
    (void)p4_master_configure(&copy);
    portENTER_CRITICAL(&state_lock);
    state.controller_epoch=controller_epoch;state.control_configured=ready;
    state.shadow_passed=false;have_request=request_pending=event_ack_pending=false;clear_touch_input_locked();reconfigure_pending=false;
    state.stored_limits_revision=1;state.workspace_pending=ready;pipnc_diagnostic_clear(&state.workspace_error);state.workspace_message=p4_message(P4_MSG_NONE);
    state.program_ready=false;portEXIT_CRITICAL(&state_lock);publish_control();
}
/* CPU1 only, while the bus is closed. CONFIGURING owns the whole apply,
 * including the final publication after reconfigure_pending is cleared. An
 * OTA/file reservation can only follow completion, never be overwritten by it. */
static void reconfigure_controller_pending(void){
    portENTER_CRITICAL(&state_lock);
    const bool apply=reconfigure_pending&&!state.files_saving&&!state.nc_config_saving&&!atomic_load(&stop_requested)&&
        (state.mode==P4_IDLE||state.mode==P4_CONFIGURING);
    if(apply)state.mode=P4_CONFIGURING;
    portEXIT_CRITICAL(&state_lock);
    if(!apply)return;
    configure_controller();
    portENTER_CRITICAL(&state_lock);
    if(state.mode==P4_CONFIGURING)state.mode=P4_IDLE;
    portEXIT_CRITICAL(&state_lock);
}
static bool shadow_cleanup(uint32_t revision) {
    portENTER_CRITICAL(&state_lock);
    bool ours=revision&&shadow_revision==revision&&state.shadow_active&&shadow_cleanup_revision!=revision&&
        !shadow_preparing&&!shadow_producer_active&&(shadow_worker_revision!=revision||shadow_detached_revision==revision);
    if(ours)shadow_cleanup_revision=revision;
    portEXIT_CRITICAL(&state_lock);
    if(ours){
        P4ShadowSnapshot result={0};p4_shadow_snapshot(&shadow,&result);
        p4_shadow_dispose(&shadow);
        portENTER_CRITICAL(&state_lock);
        if(shadow_revision==revision){
            if(!state.shadow_passed&&!p4_message_present(state.shadow_error))state.shadow_error=p4_message_present(result.error)?result.error:p4_message(P4_MSG_SHADOW_ABORTED);
            state.shadow_active=false;shadow_revision=shadow_worker_revision=shadow_detached_revision=0;shadow_preparing=false;
            lifecycle_withdraw_locked((LifecycleCommand){.command=P4_RUN_SHADOW,.revision=revision});
            if(state.mode==P4_SHADOW)state.mode=P4_IDLE;
        }
        portEXIT_CRITICAL(&state_lock);
    }
    return ours;
}
/* CPU1 only publishes detach/cancellation. The already running CPU0 actor
 * keeps the source pin, acknowledges producer cancellation and disposes it. */
static void shadow_retire(uint32_t revision){
    portENTER_CRITICAL(&state_lock);
    bool ours=revision&&shadow_revision==revision&&state.shadow_active&&shadow_cleanup_revision!=revision;
    if(ours){
        p4_shadow_cancel(&shadow);
        shadow_detached_revision=revision;
    }
    portEXIT_CRITICAL(&state_lock);
}
static void shadow_prepare_task(void *arg) {
    const uint32_t revision=(uint32_t)(uintptr_t)arg;
    LifecycleCommand message={.command=P4_RUN_SHADOW,.revision=revision};
    portENTER_CRITICAL(&state_lock);bool current=lifecycle_current_locked(message);portEXIT_CRITICAL(&state_lock);
    bool ready=false;
    if(current){P4MachineSettings copy;p4_runtime_machine(&copy);P4ControlConfig cfg;ready=p4_config_control(&copy,&cfg)&&p4_shadow_prepare(&shadow,&cfg,&copy);}
    portENTER_CRITICAL(&state_lock);current=lifecycle_current_locked(message);
    if(shadow_revision==revision){shadow_preparing=false;shadow_producer_active=ready;}
    portEXIT_CRITICAL(&state_lock);
    bool queued=ready&&current&&xQueueSend(commands,&message,0)==pdTRUE;
    for(;;){
        portENTER_CRITICAL(&state_lock);
        bool ours=revision&&shadow_revision==revision&&state.shadow_active&&shadow_cleanup_revision!=revision;
        bool claimed=ours&&shadow_worker_revision==revision;
        current=ours&&queued&&state.mode==P4_SHADOW&&!atomic_load(&stop_requested)&&
            (claimed||lifecycle_current_locked(message));
        if(ours&&!current&&!claimed)shadow_detached_revision=revision;
        const bool detached=ours&&shadow_detached_revision==revision;
        portEXIT_CRITICAL(&state_lock);
        if(!ours)break; /* A previously completed generation owns no data now. */
        if(!current||detached)p4_shadow_cancel(&shadow);
        if(detached){
            if(ready&&shadow.program.stream&&!p4_stream_producer_done(shadow.program.stream)){
                (void)p4_shadow_produce_step(&shadow,32);vTaskDelay(pdMS_TO_TICKS(1));continue;
            }
            portENTER_CRITICAL(&state_lock);
            if(shadow_revision==revision)shadow_producer_active=false;
            portEXIT_CRITICAL(&state_lock);
            if(shadow_cleanup(revision)){vTaskDelete(NULL);return;}
            vTaskDelay(pdMS_TO_TICKS(1));continue;
        }
        if(ready&&p4_shadow_produce_step(&shadow,32)<0){
            p4_shadow_cancel(&shadow);
            portENTER_CRITICAL(&state_lock);
            if(current&&shadow_revision==revision&&state.mode==P4_SHADOW&&!atomic_load(&stop_requested)){
                state.shadow_error=p4_message(P4_MSG_RUNTIME_SHADOW_PLANNING);
                if(shadow_worker_revision!=revision){lifecycle_withdraw_locked(message);shadow_detached_revision=revision;queued=false;}
            }
            portEXIT_CRITICAL(&state_lock);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    vTaskDelete(NULL);
}
/* state_lock protects this certificate, including the interval after Pop and
 * before native Attach. STOP invalidates its generation; CPU0 may retire the
 * buffers only after active=false and the controller has detached them. */
static bool program_claim_current_locked(void){
    return program_claim.active&&program_claim.generation&&
        program_claim.generation==program_generation&&program_generation==preparation_generation&&
        program_claim.id==program.id&&program_claim.id==state.program_id&&
        program_claim.epoch==controller_epoch&&state.mode==P4_RUNNING&&!atomic_load(&stop_requested);
}
static bool take_request(P4ControlRequest *request){
    portENTER_CRITICAL(&state_lock);
    expire_manual_locked((uint64_t)esp_timer_get_time());
    bool pending=event_ack_pending||request_pending;
    if(event_ack_pending&&(!request_pending||event_ack_request.sequence<pending_request.sequence)){*request=event_ack_request;event_ack_pending=false;}
    else if(request_pending){*request=pending_request;request_pending=false;}
    if(pending&&(request->mode==P4_CONTROL_PROGRAM||request->mode==P4_CONTROL_EVENT_ACK)){
        program_claim=(ProgramClaim){.generation=program_generation,.id=request->id,.epoch=request->epoch,.active=true};
        if(!program_claim_current_locked()){program_claim.active=false;pending=false;}
    }
    portEXIT_CRITICAL(&state_lock);return pending;
}
static bool program_claim_current(void){
    portENTER_CRITICAL(&state_lock);bool valid=program_claim_current_locked();portEXIT_CRITICAL(&state_lock);return valid;
}
static void program_claim_finish(bool invalid){
    if(invalid)p4_control_abort(&controller,p4_message(P4_MSG_RUNTIME_PROGRAM_BINDING_CANCELLED));
    portENTER_CRITICAL(&state_lock);
    if(invalid||!controller.events)program.handed_off=false;
    program_claim.active=false;
    portEXIT_CRITICAL(&state_lock);
}
static void controller_input(const P4MasterSnapshot *m,P4ControlInput *in){
    memset(in,0,sizeof(*in));in->sample_us=m->sample_time_us;in->fresh=m->inputs_valid;in->operational=m->state==P4_MASTER_OPERATIONAL;
    in->actual_aux_mask=(m->outputs[0]&P4_MASTER_AUX_MASK)>>P4_MASTER_AUX_SHIFT;
    for(unsigned i=0;i<3;i++){
        in->counter[i]=m->drives[i].counter_raw;in->encoder_status[i]=m->drives[i].encoder_status;in->status[i]=m->drives[i].status_word;
        const uint8_t *p=m->outputs+1+8*i;in->actual_control[i]=(uint16_t)p[4]|(uint16_t)p[5]<<8;
        in->actual_velocity[i]=(int16_t)((uint16_t)p[6]|(uint16_t)p[7]<<8);
    }
}
static bool program_binding(void){
    P4ControlSnapshot c;p4_control_snapshot(&controller,&c);
    return p4_program_binding_matches(&program,&c);
}
/* CPU1 rechecks the live binding after the asynchronous request. */
static void override_commands(void){
    portENTER_CRITICAL(&state_lock);
    if(!override_begin_pending){portEXIT_CRITICAL(&state_lock);return;}
    override_begin_pending=false;
    const uint64_t epoch=override_epoch,id=override_id,revision=override_revision,generation=override_generation;
    double percent=override_percent;
    bool current=program_generation==generation&&program_override_current_locked(override_owner,epoch,id,(uint64_t)esp_timer_get_time());
    portEXIT_CRITICAL(&state_lock);
    if(!current||p4_control_override_begin(&controller,epoch,id,revision,percent)<0){
        portENTER_CRITICAL(&state_lock);
        if(program_generation==generation&&controller_epoch==epoch&&override_revision==revision)
            state.program_override_message=p4_message(P4_MSG_RUNTIME_OVERRIDE_STALE);
        portEXIT_CRITICAL(&state_lock);
    }
}
static void owner_commands(void){
    for(unsigned pending=0;pending<2;pending++){
    P4ControlRequest request;
    if(!take_request(&request))return;
    const bool claimed=request.mode==P4_CONTROL_PROGRAM||request.mode==P4_CONTROL_EVENT_ACK;
    if(claimed&&!program_claim_current()){program_claim_finish(true);continue;}
    if(request.mode==P4_CONTROL_PROGRAM&&!program.handed_off){
        if(!program_binding()||p4_control_attach_program(&controller,program.stream,program.events)<0){
            portENTER_CRITICAL(&state_lock);state.program_message=p4_message(P4_MSG_RUNTIME_PROGRAM_BINDING_STALE);portEXIT_CRITICAL(&state_lock);
            p4_control_abort(&controller,p4_message(P4_MSG_RUNTIME_PROGRAM_BINDING));program_claim_finish(false);return;
        }
        portENTER_CRITICAL(&state_lock);program.handed_off=true;state.program_ready=false;portEXIT_CRITICAL(&state_lock);
    }
    if(claimed&&!program_claim_current()){program_claim_finish(true);continue;}
    if(p4_control_request(&controller,&request)<0){
        portENTER_CRITICAL(&state_lock);state.runtime_error=p4_message(P4_MSG_RUNTIME_REQUEST_REJECTED);portEXIT_CRITICAL(&state_lock);
        p4_control_abort(&controller,p4_message(P4_MSG_RUNTIME_REQUEST_REJECTED));
    }
    if(claimed)program_claim_finish(!program_claim_current());
    }
}
static void terminal_program(void){
    if(!program.handed_off||controller.mode!=P4_CONTROL_HOLD||!controller.finished||
       !controller.events||!controller.events->finished||controller.events->active||
       (controller.stream&&!controller.stream_state.finished))return;
    P4ControlRequest hold={.epoch=controller.epoch,.mode=P4_CONTROL_HOLD,.axis=-1};
    P4ControlSnapshot result;p4_control_snapshot(&controller,&result);
    portENTER_CRITICAL(&state_lock);
    hold.sequence=++request_sequence;hold.deadline_us=controller.deadline_us;
    portEXIT_CRITICAL(&state_lock);
    if(p4_control_request(&controller,&hold)<0||!p4_control_detach_program(&controller))return;
    portENTER_CRITICAL(&state_lock);
    program.handed_off=false;program.ready=false;state.program_ready=false;
    terminal_result=result;terminal_result_valid=true;
    active_request=hold;have_request=true;request_pending=event_ack_pending=false;
    portEXIT_CRITICAL(&state_lock);
}
/* CPU1 only, at a fresh quiet bus boundary (or already stopped). No storage,
 * allocation, planner, SDO, commissioning or timer operation occurs here. */
static bool nc_detached_off_locked(const NCConfiguration *next,uint64_t now){
    const P4ControlSnapshot *c=&state.control;const P4MasterSnapshot *m=&state.master;
    bool ok=(state.mode==P4_CONFIGURING||(state.mode==P4_IDLE&&m->state==P4_MASTER_STOPPED&&!m->opened))&&
        !state.files_saving&&!state.nc_config_saving&&!atomic_load(&stop_requested)&&
        next->epoch==controller_epoch&&next->limits_revision==state.stored_limits_revision&&
        c->configured&&!c->fault&&c->epoch==controller_epoch&&!c->reference_mask&&!c->enable_mask&&!c->output.aux_mask&&
        (c->mode==P4_CONTROL_STOP||c->mode==P4_CONTROL_AUX)&&
        !state.program_ready&&!state.program_preparing&&!program_producer_active&&!program.handed_off&&!program_claim.active&&
        !c->program_attached&&!c->program_active&&!c->recovery_active&&!have_request&&!request_pending&&!event_ack_pending&&
        !m->recovery_active&&(m->outputs[0]&~P4_MASTER_ALIVE_MASK)==0;
    if(m->state==P4_MASTER_OPERATIONAL)ok=ok&&m->opened&&m->mapped&&m->inputs_valid&&!m->fault&&
        m->last_wkc==P4_MASTER_EXPECTED_WKC&&m->aggregate_al_state==8&&m->sample_time_us&&now>=m->sample_time_us&&now-m->sample_time_us<=10000&&
        c->sample_us&&now>=c->sample_us&&now-c->sample_us<=10000;
    else ok=ok&&m->state==P4_MASTER_STOPPED&&!m->opened&&m->all_outputs_zero;
    for(unsigned a=0;a<3;a++){
        ok=ok&&!c->output.control[a]&&!c->output.velocity[a]&&c->planned_velocity[a]==0.&&c->output_velocity[a]==0.;
        for(unsigned byte=0;byte<8;byte++)ok=ok&&!m->outputs[1+8*a+byte];
    }
    return ok;
}
static bool apply_nc_configuration(bool running){
    portENTER_CRITICAL(&state_lock);
    if(!nc_configuration.pending){portEXIT_CRITICAL(&state_lock);return true;}
    NCConfiguration next=nc_configuration;const uint64_t now=(uint64_t)esp_timer_get_time();
    const bool binding=next.epoch==controller_epoch&&next.limits_revision==state.stored_limits_revision;
    if(!binding){nc_configuration.pending=false;portEXIT_CRITICAL(&state_lock);return true;}
    if(next.detached&&!running){
        /* After an explicit close the last core input may still be HOLD5.
         * Never fabricate a fresh OFF sample. The existing closed initializer
         * binds the committed machine without starting any service or motion. */
        nc_configuration.pending=false;reconfigure_pending=true;state.control_configured=false;
        portEXIT_CRITICAL(&state_lock);return true;
    }
    bool current=!next.detached&&preparation_generation==next.generation&&nc_config_quiet_locked(NULL,next.epoch,now,true);
    if(!current&&!next.detached&&running&&!state.control.fault&&state.master.state==P4_MASTER_OPERATIONAL&&!state.master.fault){
        request_stop_locked();nc_configuration.detached=true;nc_configuration.preserve_reference=false;
        nc_configuration.generation=preparation_generation;state.control_configured=false;
        portEXIT_CRITICAL(&state_lock);return true;
    }
    if(next.detached){current=nc_detached_off_locked(&next,now);}
    if(!current&&next.detached){portEXIT_CRITICAL(&state_lock);return true;}
    nc_configuration.pending=false;
    portEXIT_CRITICAL(&state_lock);
    uint64_t next_epoch=next.preserve_reference?next.epoch:next.epoch+1;
    bool applied=current&&p4_control_reconfigure(&controller,next.epoch,next_epoch,&next.config,next.preserve_reference)==0&&
        p4_master_apply_motion_caps(&next.caps);
    portENTER_CRITICAL(&state_lock);
    /* Once explicitly committed, this is a configuration certificate, not a
     * request to replay the former owner. A later STOP is still checked before
     * any output stage and is never overwritten here. */
    current=next.epoch==controller_epoch&&next.limits_revision==state.stored_limits_revision;
    if(applied&&current){
        if(!next.preserve_reference)new_controller_epoch_locked();
        controller_config=next.config;state.control_configured=true;state.workspace_pending=true;
        state.workspace_message=p4_message(P4_MSG_NONE);
        if(state.mode==P4_CONFIGURING)state.mode=running?P4_RUNNING:P4_IDLE;
    }else{
        state.control_configured=false;state.workspace_pending=true;reconfigure_pending=true;
        state.workspace_message=p4_message(P4_MSG_RUNTIME_NC_APPLY_CANCELLED);
    }
    portEXIT_CRITICAL(&state_lock);
    if(!applied||!current){p4_control_abort(&controller,p4_message(P4_MSG_RUNTIME_NC_CONFIGURATION_CANCELLED));return false;}
    return true;
}
static bool apply_workspace(bool running){
    portENTER_CRITICAL(&state_lock);
    if(!workspace_pending){portEXIT_CRITICAL(&state_lock);return true;}
    P4ControlConfig cfg=workspace_config;
    P4ControlLimits limits=workspace_limits;uint64_t epoch=workspace_epoch;
    workspace_pending=false;
    portEXIT_CRITICAL(&state_lock);
    bool applied=!running||p4_control_set_limits(&controller,epoch,&limits)==0;
    portENTER_CRITICAL(&state_lock);
    if(applied){
        controller_config=cfg;state.workspace_pending=!running;
        if(state.mode==P4_CONFIGURING)state.mode=running?P4_RUNNING:P4_IDLE;
    }else{
        state.workspace_message=p4_message(P4_MSG_RUNTIME_WORKSPACE_APPLY_CANCELLED);
        state.workspace_pending=true;
    }
    portEXIT_CRITICAL(&state_lock);return applied;
}
static void runtime_stopped(P4Message reason){
    p4_control_abort(&controller,reason);(void)p4_master_motion_permission(false);p4_master_stop();
    portENTER_CRITICAL(&state_lock);have_request=request_pending=event_ack_pending=false;clear_touch_input_locked();program.handed_off=false;terminal_result_valid=false;program_invalidate_locked();portEXIT_CRITICAL(&state_lock);
    publish_master();publish_control();
}
static bool bus_fault_retryable(const P4MasterSnapshot *m){
    return m->fault==P4_MASTER_FAULT_LINK||m->fault==P4_MASTER_FAULT_WKC||m->fault==P4_MASTER_FAULT_SEND||
        m->fault==P4_MASTER_FAULT_STATE||(m->fault==P4_MASTER_FAULT_TOPOLOGY&&m->discovered_slaves<P4_MASTER_SLAVES);
}
/* Central bus-event policy. The transport driver has no UI/owner semantics.
 * Every interruption withdraws the old NC job; recovery only restores zero
 * communication, never a reference, owner, enable or previously accepted move. */
static bool raise_bus_interruption(const P4MasterSnapshot *m){
    if(!m||!bus_fault_retryable(m))return false;
    const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&state_lock);
    if(!bus_service.armed||(!bus_service.episode&&bus_service.next_event_id==UINT64_MAX)){
        portEXIT_CRITICAL(&state_lock);return false;
    }
    P4CoreEvent *event=&state.core_events[1];
    const bool same_episode=bus_service.episode;
    const bool automatic_attempt=automatic_service_pending_locked();
    if(!bus_service.episode){
        *event=(P4CoreEvent){.id=bus_service.next_event_id++,.raised_us=now,.kind=P4_CORE_EVENT_BUS,.pending=true,.requires_ack=true};
        event->cause=p4_message_present(m->fault_reason)?m->fault_reason:p4_message(P4_MSG_CORE_BUS_INTERRUPTED);
        bus_service.episode=true;
    }
    event->recovering=true;bus_service.retry_due_us=now>UINT64_MAX-1000000U?UINT64_MAX:now+1000000U;
    const bool preserve=same_episode&&state.maintenance_owner&&automatic_attempt&&
        service_owner_allowed_locked(now)&&!controller.enable_mask&&!controller.home.reference_mask&&!controller.events&&!controller.stream&&!controller.output.aux_mask;
    request_stop_with_maintenance_locked(preserve,false);state.mode=P4_FAULT;
    if(automatic_attempt){
        bus_service.automatic_cleanup=true;bus_service.cleanup_epoch=controller_epoch;
        atomic_fetch_or_explicit(&stop_requested,STOP_SERVICE_CLEANUP,memory_order_release);
    }
    state.runtime_error=event->cause;
    portEXIT_CRITICAL(&state_lock);
    runtime_stopped(p4_message(P4_MSG_RUNTIME_BUS_INTERRUPTION));return true;
}
/* Stopped CPU1 only. One bounded commissioning attempt per second at most.
 * A captured revision is rechecked by normal lifecycle admission, so an
 * explicit maintenance stop between this check and enqueue always wins. */
static void bus_retry(void){
    uint64_t revision=0;const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&state_lock);
    if(owner_token[0]&&now>=owner_until)detach_owner_locked(now);
    if(bus_service.armed&&state.boot_verified&&state.network_config_valid&&now>=bus_service.retry_due_us&&
       (state.mode==P4_IDLE||state.mode==P4_FAULT)&&!atomic_load(&stop_requested)&&
       !state.shadow_active&&!state.benchmark_active&&!state.files_saving&&!state.nc_config_saving&&!reconfigure_pending&&
       service_owner_allowed_locked(now)&&!have_request&&!request_pending&&!event_ack_pending&&!state.program_preparing&&
       !program_producer_active&&!program.handed_off&&!program_claim.active&&
       state.machine_config_valid&&state.control_configured&&!controller.fault){
        revision=bus_service.revision;state.mode=P4_IDLE;
        bus_service.retry_due_us=now>UINT64_MAX-1000000U?UINT64_MAX:now+1000000U;
    }
    portEXIT_CRITICAL(&state_lock);
    if(revision){PipNcDiagnostic ignored={0};(void)lifecycle_command(NULL,0,false,false,revision,P4_START,&ignored);}
}
/* CPU1, inside the measured cycle. Revoke any queued PDO before the regular
 * exchange; keep the timer, mapping, counter phase and native safety monitor.
 * Native STOP is not a ramp/replay and confirms physical OFF on fresh inputs. */
static bool runtime_nc_stopped(void){
    (void)p4_master_motion_permission(false);
    if(controller.configured){
        P4ControlRequest stop={.epoch=controller.epoch,.mode=P4_CONTROL_STOP,.axis=-1};
        portENTER_CRITICAL(&state_lock);
        if(request_sequence==UINT64_MAX){portEXIT_CRITICAL(&state_lock);return false;}
        stop.sequence=++request_sequence;portEXIT_CRITICAL(&state_lock);
        if(p4_control_request(&controller,&stop)<0)return false;
    }
    portENTER_CRITICAL(&state_lock);
    have_request=request_pending=event_ack_pending=false;clear_touch_input_locked();
    program.handed_off=false;terminal_result_valid=false;program_invalidate_locked();
    portEXIT_CRITICAL(&state_lock);return true;
}
static bool runtime_idle_stopped(void){
    if(controller.mode!=P4_CONTROL_HOLD||controller.fault||controller.home.active||
       controller.events||controller.stream||controller.recovery_active||
       controller.home.reference_mask!=7||controller.enable_mask!=7||
       !p4_master_stop_aux_in_hold())return false;
    P4ControlRequest hold={.epoch=controller.epoch,.deadline_us=controller.deadline_us,
        .mode=P4_CONTROL_HOLD,.axis=-1};
    portENTER_CRITICAL(&state_lock);
    if(request_sequence<UINT64_MAX)hold.sequence=++request_sequence;
    terminal_result_valid=false;
    portEXIT_CRITICAL(&state_lock);
    return hold.sequence&&p4_control_request(&controller,&hold)==0;
}
/* CPU1 renews accepted autonomous operations only from consecutive healthy
 * PDO samples. Nonzero hand velocity always has a separate input deadline. */
static void renew_core_deadline(const P4ControlInput *input){
    const uint64_t now=input->sample_us;
    if(input->fresh&&input->operational&&controller.sample_us&&now>controller.sample_us&&
       now-controller.sample_us<=10000U&&controller.deadline_us>now&&now<=UINT64_MAX-P4_CONTROL_LEASE_US&&
       ((controller.mode!=P4_CONTROL_VELOCITY&&controller.mode!=P4_CONTROL_JOG)||
        !manual_request_driving(&controller.request)))
        controller.deadline_us=now+P4_CONTROL_LEASE_US;
}
/* CPU1 consumes only actual fresh EL1018 data. A high level clears the input
 * condition itself; no GUI acknowledgement invents an external release. */
static void observe_external_inputs(const P4MasterSnapshot *m,bool protect){
    const uint64_t now=(uint64_t)esp_timer_get_time();
    if(!m->inputs_valid||!m->di_valid||!m->sample_time_us||now<m->sample_time_us||now-m->sample_time_us>2000U)return;
    const unsigned mask=m->digital_inputs&3U,low=(~mask)&3U;const bool drive_bad=master_drive_error(m);
    bool stop=false;
    portENTER_CRITICAL(&state_lock);
    if(low&&(!di_service.power_episode||(di_service.have_sample&&di_service.last_mask==3U))){
        di_service.power_episode=true;di_service.reset_attempted=false;di_service.reset_pending=false;
        di_service.reset_needed=state.drive_recovery_required;
    }
    for(unsigned i=0;i<2;i++){
        P4CoreEvent *event=&state.core_events[i+2];
        if(low&(1U<<i)){
            if(!event->pending){
                const uint64_t id=bus_service.next_event_id;
                if(bus_service.next_event_id<UINT64_MAX)++bus_service.next_event_id;
                *event=(P4CoreEvent){.id=id,.raised_us=now,.kind=i?P4_CORE_EVENT_DI2:P4_CORE_EVENT_DI1,.pending=true};
                event->cause=p4_message(i?P4_MSG_CORE_CONTACTOR_OFF:P4_MSG_CORE_SHUTDOWN_OPEN);stop=true;
            }
        }else event->pending=false;
    }
    if(drive_bad){
        if(!di_service.power_episode)di_service.unexpected_drive_error=true;
        if(!state.drive_recovery_required){state.drive_recovery_required=true;stop=true;}
        if(di_service.power_episode)di_service.reset_needed=true;
    }
    if(mask==3U&&di_service.power_episode){
        if(di_service.reset_needed&&!di_service.unexpected_drive_error&&!controller.fault&&!di_service.reset_attempted){di_service.reset_pending=true;di_service.reset_epoch=controller_epoch;}
        else if(!di_service.reset_needed)di_service.power_episode=false;
    }
    di_service.have_sample=true;di_service.last_mask=(uint8_t)mask;
    if(stop&&protect)request_stop_locked();
    portEXIT_CRITICAL(&state_lock);
}
static void request_external_recovery(void){
    if(!di_service.reset_pending||di_service.reset_attempted||di_service.unexpected_drive_error||controller.fault)return;
    if(di_service.reset_epoch!=controller_epoch){di_service.reset_pending=false;di_service.reset_attempted=true;return;}
    PipNcDiagnostic error={0};
    if(p4_runtime_command(P4_RECOVER,&error)){di_service.reset_pending=false;di_service.reset_attempted=true;}
}
static void realtime_worker(void *arg) {
    configure_controller();
    esp_err_t initialized=p4_raw_init();
    portENTER_CRITICAL(&state_lock);state.ethernet_ready=initialized==ESP_OK;portEXIT_CRITICAL(&state_lock);
    if(initialized!=ESP_OK)ESP_LOGE(TAG,"Ethernet init: %s",esp_err_to_name(initialized));
    gptimer_handle_t timer=NULL;gptimer_config_t cfg={.clk_src=GPTIMER_CLK_SRC_DEFAULT,.direction=GPTIMER_COUNT_UP,.resolution_hz=1000000};
    ESP_ERROR_CHECK(gptimer_new_timer(&cfg,&timer));
    gptimer_event_callbacks_t callbacks={.on_alarm=alarm_callback};ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer,&callbacks,NULL));
    gptimer_alarm_config_t alarm={.alarm_count=1000,.reload_count=0,.flags.auto_reload_on_alarm=true};
    ESP_ERROR_CHECK(gptimer_set_alarm_action(timer,&alarm));ESP_ERROR_CHECK(gptimer_enable(timer));
    bool running=false,shadow_running=false;unsigned nc_stopping=0;publish_master();
    if(arg)xSemaphoreGive((SemaphoreHandle_t)arg);
    for(;;){
        const unsigned stop=atomic_exchange_explicit(&stop_requested,0,memory_order_acq_rel);
        if(stop){
            const bool close_bus=(stop&STOP_CLOSE_BUS)||!running||shadow_running;
            if(close_bus&&running){ESP_ERROR_CHECK(gptimer_stop(timer));running=false;}
            portENTER_CRITICAL(&state_lock);
            uint32_t stopped_shadow=state.shadow_active&&!shadow_preparing&&shadow_cleanup_revision!=shadow_revision?shadow_revision:0;
            if(stopped_shadow){shadow_worker_revision=stopped_shadow;shadow_detached_revision=0;}
            portEXIT_CRITICAL(&state_lock);
            if(stopped_shadow){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));shadow_running=false;shadow_retire(stopped_shadow);}
            if(close_bus){
                nc_stopping=0;runtime_stopped(p4_message(P4_MSG_RUNTIME_OPERATOR_STOP));ulTaskNotifyTake(pdTRUE,0);
                portENTER_CRITICAL(&state_lock);if(state.mode!=P4_UPDATING&&state.mode!=P4_CONFIGURING&&state.mode!=P4_BOOTCHECK)state.mode=P4_IDLE;portEXIT_CRITICAL(&state_lock);
            }else nc_stopping|=stop;
            xQueueReset(commands);
        }
        if(!running){override_commands();(void)apply_nc_configuration(false);(void)apply_workspace(false);}
        if(!running)reconfigure_controller_pending();
        if(!running)boot_autostart();
        if(!running)bus_retry();
        if(running&&!shadow_running)request_external_recovery();
        LifecycleCommand message;
        if(xQueueReceive(commands,&message,running?0:pdMS_TO_TICKS(10))==pdTRUE){
            /* CPU0 may publish its prepared queue entry after CPU1 already
             * completed STOP/reset. Its earlier check is not admission here. */
            const P4Command command=message.command;
            portENTER_CRITICAL(&state_lock);bool current=lifecycle_current_locked(message);
            if(command==P4_RUN_SHADOW&&shadow_worker_revision==message.revision)current=false;
            bool old_shadow=command==P4_RUN_SHADOW&&message.revision&&shadow_revision==message.revision&&state.shadow_active&&shadow_worker_revision!=message.revision&&shadow_cleanup_revision!=message.revision;
            if(command==P4_RUN_SHADOW&&(current||old_shadow)){shadow_worker_revision=message.revision;shadow_detached_revision=0;}
            if(!current)lifecycle_withdraw_locked(message);
            portEXIT_CRITICAL(&state_lock);
            if(!current){
                if(old_shadow){
                    p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_SHADOW_START_CANCELLED));
                    shadow_retire(message.revision);
                }
                continue;
            }
            const bool recover_op=running&&!shadow_running&&command==P4_RECOVER;
            if(running){ESP_ERROR_CHECK(gptimer_stop(timer));running=false;}
            ulTaskNotifyTake(pdTRUE,0);
            if(recover_op){
                bool core_off=!controller.enable_mask&&!controller.home.reference_mask&&!controller.events&&!controller.stream&&!controller.output.aux_mask;
                for(unsigned a=0;a<3;a++)core_off=core_off&&!controller.output.control[a]&&!controller.output.velocity[a]&&
                    controller.motion[a].ramp_velocity==0.&&controller.motion[a].output_velocity==0.;
                const int recovered=core_off?p4_master_recover_drives():-1;P4MasterSnapshot recovered_bus;p4_master_snapshot(&recovered_bus);publish_master();
                portENTER_CRITICAL(&state_lock);current=lifecycle_current_locked(message);portEXIT_CRITICAL(&state_lock);
                if(current&&recovered_bus.state==P4_MASTER_OPERATIONAL){
                    /* A rejected preflight may not have touched a newer queued
                     * stage. Revoke it before publishing the replacement OFF. */
                    (void)p4_master_motion_permission(false);
                    portENTER_CRITICAL(&state_lock);
                    new_controller_epoch_locked();state.drive_recovery_required=recovered<0;
                    if(recovered==0){memset(&di_service,0,sizeof(di_service));state.runtime_error=p4_message(P4_MSG_NONE);}
                    else state.runtime_error=p4_message_present(recovered_bus.recovery_error)?recovered_bus.recovery_error:p4_message(P4_MSG_RUNTIME_DRIVE_RESET_REJECTED);
                    state.workspace_pending=true;state.mode=P4_RECOVERING;
                    portEXIT_CRITICAL(&state_lock);
                    if(!p4_control_init(&controller,controller_epoch,&controller_config)){runtime_fault(p4_message(P4_MSG_RUNTIME_CONTROLLER_RECOVERY));runtime_stopped(p4_message(P4_MSG_RUNTIME_CONTROLLER_RECOVERY));continue;}
                    ulTaskNotifyTake(pdTRUE,0);ESP_ERROR_CHECK(gptimer_set_raw_count(timer,0));
                    portENTER_CRITICAL(&state_lock);current=!atomic_load(&stop_requested)&&state.mode==P4_RECOVERING;
                    if(current){state.mode=P4_RUNNING;bus_service.armed=true;}portEXIT_CRITICAL(&state_lock);
                    if(current){nc_stopping=false;ESP_ERROR_CHECK(gptimer_start(timer));running=true;continue;}
                }
                if(recovered_bus.state!=P4_MASTER_OPERATIONAL&&!raise_bus_interruption(&recovered_bus))runtime_fault(p4_message_present(recovered_bus.fault_reason)?recovered_bus.fault_reason:p4_message(P4_MSG_RUNTIME_DRIVE_RECOVERY_BUS));
                runtime_stopped(p4_message(P4_MSG_RUNTIME_DRIVE_RECOVERY_CANCELLED));continue;
            }
            if(command==P4_BENCH){if(xTaskCreatePinnedToCore(benchmark_task,"p4_benchmark",12288,NULL,3,NULL,0)!=pdPASS){portENTER_CRITICAL(&state_lock);state.benchmark_active=false;state.mode=P4_IDLE;portEXIT_CRITICAL(&state_lock);}}
            else{
                if(command==P4_RECOVER)runtime_stopped(p4_message(P4_MSG_RUNTIME_RECOVER));
                const int result=command==P4_RECOVER?p4_master_start_recovery():p4_master_start();publish_master();
                if(result==0){
                    portENTER_CRITICAL(&state_lock);current=lifecycle_current_locked(message);if(!current)lifecycle_withdraw_locked(message);portEXIT_CRITICAL(&state_lock);
                    if(!current){
                        runtime_stopped(p4_message(P4_MSG_RUNTIME_START_CANCELLED));
                        if(command==P4_RUN_SHADOW){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_SHADOW_START_CANCELLED));shadow_retire(message.revision);}
                        continue;
                    }
                    if(command!=P4_RUN_SHADOW&&controller.configured){
                        portENTER_CRITICAL(&state_lock);new_controller_epoch_locked();portEXIT_CRITICAL(&state_lock);
                        if(!p4_control_init(&controller,controller_epoch,&controller_config)){runtime_fault(p4_message(P4_MSG_RUNTIME_CONTROLLER_RESTART));runtime_stopped(p4_message(P4_MSG_RUNTIME_CONTROLLER_RESTART));continue;}
                    }
                    if(command==P4_RUN_SHADOW){
                        shadow_running=p4_shadow_begin(&shadow,(uint64_t)esp_timer_get_time(),4);
                        if(!shadow_running){runtime_fault(p4_message(P4_MSG_RUNTIME_SHADOW_START));runtime_stopped(p4_message(P4_MSG_RUNTIME_SHADOW_START));shadow_retire(message.revision);continue;}
                    }
                    ulTaskNotifyTake(pdTRUE,0);ESP_ERROR_CHECK(gptimer_set_raw_count(timer,0));
                    portENTER_CRITICAL(&state_lock);
                    current=!atomic_load(&stop_requested)&&state.mode==(command==P4_RUN_SHADOW?P4_SHADOW:command==P4_RECOVER?P4_RECOVERING:P4_STARTING);
                    if(current){
                        lifecycle.message.revision=0;state.mode=shadow_running?P4_SHADOW:P4_RUNNING;
                        if(!shadow_running){
                            if(command==P4_RECOVER)bus_service.armed=true;
                            bus_service.episode=false;state.core_events[1].recovering=false;
                        }
                    }
                    portEXIT_CRITICAL(&state_lock);
                    if(!current){
                        runtime_stopped(p4_message(P4_MSG_RUNTIME_START_CANCELLED));
                        if(shadow_running){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_SHADOW_START_CANCELLED));shadow_running=false;shadow_retire(message.revision);}
                        continue;
                    }
                    ESP_ERROR_CHECK(gptimer_start(timer));running=true;
                }else{
                    if(!raise_bus_interruption(&state.master)){
                        runtime_fault(p4_message_present(state.master.fault_reason)?state.master.fault_reason:p4_message(P4_MSG_RUNTIME_BUS_START));runtime_stopped(p4_message(P4_MSG_RUNTIME_BUS_START));
                    }
                    p4_master_diagnose_fault();publish_master();
                    if(command==P4_RUN_SHADOW){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_BUS_START));shadow_retire(message.revision);}
                }
            }
        }
        if(!running){publish_master();publish_control();continue;}
        const uint32_t notifications=ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(100));
        if(notifications!=1){
            ESP_ERROR_CHECK(gptimer_stop(timer));running=false;
            if(shadow_running){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_MISSED_1MS_TICK));shadow_running=false;shadow_retire(shadow_revision);}
            runtime_fault(p4_message(P4_MSG_RUNTIME_TIMER_MISSED));
            runtime_stopped(p4_message(P4_MSG_RUNTIME_MISSED_1MS_TICK));portENTER_CRITICAL(&state_lock);state.skipped_alarms+=notifications?notifications-1:0;
            portEXIT_CRITICAL(&state_lock);continue;
        }
        const int64_t begin=esp_timer_get_time();
        if(atomic_load(&stop_requested)&STOP_CLOSE_BUS)continue;
        unsigned stopped_nc=nc_stopping;nc_stopping=0;
        if(!stopped_nc)override_commands();
        if(!shadow_running){
            const uint64_t now=(uint64_t)begin;
            portENTER_CRITICAL(&state_lock);
            if(owner_token[0]&&now>=owner_until)detach_owner_locked(now);
            portEXIT_CRITICAL(&state_lock);
            if(!stopped_nc&&!atomic_load(&stop_requested))owner_commands();
            /* NC STOP can arrive after the timer wake. Withdraw movement and
             * still exchange the PDO on this tick.
             * Only consume the exact NC flag, never a concurrent master stop. */
            unsigned pending_stop=atomic_load(&stop_requested);
            while(pending_stop&&!(pending_stop&STOP_CLOSE_BUS)){
                if(atomic_compare_exchange_strong_explicit(&stop_requested,&pending_stop,0,memory_order_acq_rel,memory_order_acquire)){
                    stopped_nc|=pending_stop;xQueueReset(commands);break;
                }
            }
            if(stopped_nc&&!(stopped_nc==STOP_IDLE_HOLD&&runtime_idle_stopped())&&!runtime_nc_stopped()){
                runtime_fault(p4_message(P4_MSG_RUNTIME_NC_STOP_REJECTED));ESP_ERROR_CHECK(gptimer_stop(timer));running=false;runtime_stopped(p4_message(P4_MSG_RUNTIME_NC_STOP_REJECTED));continue;
            }
        }
        if(atomic_load(&stop_requested)&STOP_CLOSE_BUS)continue;
        const int64_t bus_begin=esp_timer_get_time();
        p4_master_cycle();P4MasterSnapshot current;p4_master_snapshot(&current);
        const int64_t bus_end=esp_timer_get_time();
        const uint64_t bus_us=(uint64_t)(bus_end-bus_begin),control_prefix_us=(uint64_t)(bus_begin-begin);
        if(current.state!=P4_MASTER_OPERATIONAL){
            runtime_timing_record(begin,bus_us,control_prefix_us,0);
            ESP_ERROR_CHECK(gptimer_stop(timer));running=false;
            if(!raise_bus_interruption(&current)){
                runtime_fault(p4_message_present(current.fault_reason)?current.fault_reason:p4_message(P4_MSG_RUNTIME_BUS_NOT_OPERATIONAL));p4_control_abort(&controller,p4_message(P4_MSG_RUNTIME_BUS_FAULT));
            }
            p4_master_diagnose_fault();publish_master();publish_control();
            if(shadow_running){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_BUS_FAULT));shadow_running=false;shadow_retire(shadow_revision);}continue;
        }
        if(atomic_load(&stop_requested))continue;
        observe_external_inputs(&current,!shadow_running);
        if(atomic_load(&stop_requested))continue;
        bool control_failed=false;P4Message control_error={0};
        if(shadow_running){
            const int64_t before=esp_timer_get_time();(void)p4_shadow_step(&shadow,(uint64_t)before);
            p4_shadow_record_timing(&shadow,(uint32_t)(esp_timer_get_time()-before));
            P4ShadowSnapshot result;p4_shadow_snapshot(&shadow,&result);
            const uint64_t elapsed=(uint64_t)(esp_timer_get_time()-begin);
            if(elapsed>1000){
                if(result.failed)runtime_fault(p4_message_present(result.error)?result.error:p4_message(P4_MSG_RUNTIME_SHADOW_FAILED));
                p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS));p4_shadow_snapshot(&shadow,&result);
            }
            portENTER_CRITICAL(&state_lock);state.shadow_cycles=result.cycles;if(elapsed>state.shadow_max_us)state.shadow_max_us=elapsed;
            state.shadow_window_handoffs=result.window_handoffs;
            memcpy(state.shadow_phase_last_us,result.phase_last_us,sizeof(state.shadow_phase_last_us));
            memcpy(state.shadow_phase_max_us,result.phase_max_us,sizeof(state.shadow_phase_max_us));
            state.shadow_error=result.error;portEXIT_CRITICAL(&state_lock);
            if(!result.active){
                runtime_timing_record(begin,bus_us,control_prefix_us+(uint64_t)(esp_timer_get_time()-bus_end),0);
                if(result.failed)runtime_fault(p4_message_present(result.error)?result.error:p4_message(P4_MSG_RUNTIME_SHADOW_FAILED));
                ESP_ERROR_CHECK(gptimer_stop(timer));running=shadow_running=false;runtime_stopped(p4_message(P4_MSG_RUNTIME_SHADOW_COMPLETE));
                portENTER_CRITICAL(&state_lock);state.shadow_passed=result.passed&&!result.failed&&!atomic_load(&stop_requested)&&state.mode==P4_SHADOW;portEXIT_CRITICAL(&state_lock);
                shadow_retire(shadow_revision);
                continue;
            }
        }else if(controller.configured){
            P4ControlInput input;controller_input(&current,&input);P4ControlOutput output={0};
            uint64_t step_us=0;
            control_failed=!apply_nc_configuration(true);
            if(control_failed)control_error=p4_message(P4_MSG_RUNTIME_NC_CONFIGURATION_REJECTED);
            if(!control_failed){
                renew_core_deadline(&input);
                const int64_t step_begin=esp_timer_get_time();
                control_failed=p4_control_step(&controller,&input,&output)<0;
                step_us=(uint64_t)(esp_timer_get_time()-step_begin);
            }
            if(!control_failed&&!controller.limits_revision){
                P4ControlLimits limits={.z_guard=controller_config.work_enabled&&controller_config.work.z_guard};
                portENTER_CRITICAL(&state_lock);limits.revision=state.stored_limits_revision;portEXIT_CRITICAL(&state_lock);
                for(unsigned a=0;a<3;a++){
                    limits.min_count[a]=controller_config.work_enabled?(int64_t)llround(controller_config.work.min[a]*controller_config.counts_per_mm[a]):controller_config.min_count[a];
                    limits.max_count[a]=controller_config.work_enabled?(int64_t)llround(controller_config.work.max[a]*controller_config.counts_per_mm[a]):controller_config.max_count[a];
                }
                control_failed=p4_control_set_limits(&controller,controller_epoch,&limits)<0;
                if(!control_failed){portENTER_CRITICAL(&state_lock);state.workspace_pending=false;portEXIT_CRITICAL(&state_lock);}
            }
            if(!control_failed){control_failed=!apply_workspace(true);if(control_failed)control_error=p4_message(P4_MSG_RUNTIME_WORKSPACE_LIMITS_REJECTED);}
            if(!control_failed)terminal_program();
            if(atomic_load(&stop_requested)&&!controller.fault)continue;
            const int64_t at=esp_timer_get_time();
            const uint64_t elapsed=(uint64_t)(at-begin);
            P4ControlOverrun overrun;
            const P4ControlOverrun *overrun_report=NULL;
            if(elapsed>1000){
                if(!control_failed){
                    control_error=p4_message(P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS);
                    capture_control_overrun(&overrun,at,elapsed,bus_us,control_prefix_us,step_us);
                    overrun_report=&overrun;
                }
                control_failed=true;p4_control_abort(&controller,p4_message(P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS));
            }
            if(!control_failed){
                if(atomic_load(&stop_requested))continue;
                bool nonzero=output.aux_mask!=0;for(unsigned i=0;i<3;i++)nonzero=nonzero||output.control[i]!=0||output.velocity[i]!=0;
                if(nonzero){
                    P4MasterOutputFrame frame={.sequence=output.sequence,.aux_mask=output.aux_mask,.reset_authorized=output.reset_authorized};
                    memcpy(frame.control,output.control,sizeof(frame.control));memcpy(frame.velocity,output.velocity,sizeof(frame.velocity));
                    if(!current.motion_enabled&&!p4_master_motion_permission(true)){control_failed=true;control_error=p4_message(P4_MSG_RUNTIME_MASTER_OUTPUT_PERMISSION);}
                    if(!control_failed&&!p4_master_stage(&frame,output.valid_until_us)){control_failed=true;control_error=p4_message(P4_MSG_RUNTIME_MASTER_OUTPUT_STAGE);}
                }else if(current.motion_enabled)(void)p4_master_motion_permission(false);
            }
            if(control_failed){
                runtime_timing_record(begin,bus_us,control_prefix_us+(uint64_t)(esp_timer_get_time()-bus_end),0);
                runtime_fault_with_overrun(p4_message_present(control_error)?control_error:p4_message_present(controller.error)?controller.error:p4_message(P4_MSG_RUNTIME_CONTROLLER_FAULT),overrun_report);
                ESP_ERROR_CHECK(gptimer_stop(timer));running=false;runtime_stopped(p4_message(P4_MSG_RUNTIME_CONTROLLER_FAULT));continue;
            }
        }
        const int64_t publication_begin=esp_timer_get_time();
        if(stopped_nc){portENTER_CRITICAL(&state_lock);if(state.mode==P4_STOPPING&&!atomic_load(&stop_requested))state.mode=P4_RUNNING;portEXIT_CRITICAL(&state_lock);}
        publish_master();publish_control();
        const int64_t publication_end=esp_timer_get_time();
        runtime_timing_record(begin,bus_us,control_prefix_us+(uint64_t)(publication_begin-bus_end),(uint64_t)(publication_end-publication_begin));
        const uint64_t total_us=(uint64_t)(esp_timer_get_time()-begin);
        if(running&&total_us>1000){
            runtime_timing_fault_total(total_us);runtime_fault(p4_message(P4_MSG_RUNTIME_PUBLICATION_EXCEEDED_1MS));
            ESP_ERROR_CHECK(gptimer_stop(timer));running=false;
            if(shadow_running){p4_shadow_abort(&shadow,p4_message(P4_MSG_RUNTIME_PUBLICATION_EXCEEDED_1MS));shadow_running=false;shadow_retire(shadow_revision);}
            runtime_stopped(p4_message(P4_MSG_RUNTIME_PUBLICATION_EXCEEDED_1MS));
            portENTER_CRITICAL(&state_lock);state.shadow_passed=false;portEXIT_CRITICAL(&state_lock);
        }
    }
}
static void wifi_work(void *arg){
    (void)arg;
    for(;;){
        const uint64_t now=(uint64_t)esp_timer_get_time();
        portENTER_CRITICAL(&state_lock);
        const P4WifiAction action=p4_wifi_retry_action(&wifi_retry,now);
        const uint32_t wait_ms=p4_wifi_retry_wait_ms(&wifi_retry,now);
        if(action==P4_WIFI_CONNECT&&state.wifi_connect_attempts<UINT32_MAX)++state.wifi_connect_attempts;
        if(action==P4_WIFI_START_STATION&&state.wifi_station_restart_attempts<UINT32_MAX)++state.wifi_station_restart_attempts;
        portEXIT_CRITICAL(&state_lock);
        if(action==P4_WIFI_NO_ACTION){
            TickType_t wait_ticks=wait_ms==UINT32_MAX?portMAX_DELAY:pdMS_TO_TICKS(wait_ms);
            ulTaskNotifyTake(pdTRUE,wait_ticks?wait_ticks:1);
            continue;
        }
        /* Hosted RPC can wait for the C6. Keep it out of the SDK event loop
         * and out of the motion worker. No CORE action follows a WLAN fact. */
        if(action==P4_WIFI_CHECK_LINK){
            wifi_ap_record_t ap;
            const esp_err_t result=esp_wifi_sta_get_ap_info(&ap);
            const uint64_t finished=(uint64_t)esp_timer_get_time();
            portENTER_CRITICAL(&state_lock);
            const bool result_changed=result!=state.wifi_last_link_check_result;
            if(state.wifi_link_checks<UINT32_MAX)++state.wifi_link_checks;
            state.wifi_last_link_check_result=result;
            /* An unsupported or unresponsive RPC gives no association result. */
            const bool lost=(result==ESP_ERR_WIFI_NOT_CONNECT||result==ESP_ERR_WIFI_NOT_STARTED)&&
                p4_wifi_retry_link_failed(&wifi_retry,now,finished,result==ESP_ERR_WIFI_NOT_STARTED);
            if(lost){state.wifi_connected=false;state.wifi_ip[0]=0;}
            portEXIT_CRITICAL(&state_lock);
            if(lost)ESP_LOGW(TAG,"WLAN-Statusabfrage: %s, neuer Verbindungsversuch",esp_err_to_name(result));
            else if(result!=ESP_OK&&result_changed)
                ESP_LOGW(TAG,"WLAN-Statusabfrage: %s",esp_err_to_name(result));
        }else if(action==P4_WIFI_START_STATION){
            const esp_err_t result=esp_wifi_start();
            const uint64_t finished=(uint64_t)esp_timer_get_time();
            portENTER_CRITICAL(&state_lock);
            if(wifi_retry.phase==P4_WIFI_STARTING){
                if(result==ESP_OK)p4_wifi_retry_start(&wifi_retry,finished);
                else p4_wifi_retry_station_stopped(&wifi_retry,finished);
            }
            portEXIT_CRITICAL(&state_lock);
            if(result!=ESP_OK)ESP_LOGW(TAG,"WLAN-Station starten: %s",esp_err_to_name(result));
        }else if(action==P4_WIFI_CONNECT){
            const esp_err_t result=esp_wifi_connect();
            const uint64_t finished=(uint64_t)esp_timer_get_time();
            portENTER_CRITICAL(&state_lock);
            state.wifi_last_connect_result=result;
            if(result!=ESP_OK&&wifi_retry.phase==P4_WIFI_CONNECTING){
                if(result==ESP_ERR_WIFI_NOT_STARTED)p4_wifi_retry_station_stopped(&wifi_retry,finished);
                else p4_wifi_retry_later(&wifi_retry,finished);
            }
            portEXIT_CRITICAL(&state_lock);
            if(result!=ESP_OK)ESP_LOGW(TAG,"WLAN connect: %s",esp_err_to_name(result));
        }else (void)esp_wifi_disconnect();
    }
}
static void wifi_event(void *arg,esp_event_base_t base,int32_t id,void *data){
    (void)arg;
    const uint64_t now=(uint64_t)esp_timer_get_time();
    char ip[16]={0};bool online=false;
    const bool disconnected=base==WIFI_EVENT&&id==WIFI_EVENT_STA_DISCONNECTED;
    const bool station_stopped=base==WIFI_EVENT&&id==WIFI_EVENT_STA_STOP;
    const unsigned reason=disconnected?((const wifi_event_sta_disconnected_t*)data)->reason:0;
    if(base==IP_EVENT&&id==IP_EVENT_STA_GOT_IP){
        const ip_event_got_ip_t *event=data;
        snprintf(ip,sizeof(ip),IPSTR,IP2STR(&event->ip_info.ip));
    }
    portENTER_CRITICAL(&state_lock);
    const P4WifiPhase previous=wifi_retry.phase;
    if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_START)p4_wifi_retry_start(&wifi_retry,now);
    else if(station_stopped){
        if(wifi_retry_worker)p4_wifi_retry_station_stopped(&wifi_retry,now);
        state.wifi_connected=false;state.wifi_ip[0]=0;
    }else if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_CONNECTED)p4_wifi_retry_associated(&wifi_retry,now);
    else if(disconnected){
        state.wifi_connected=false;state.wifi_ip[0]=0;
        if(state.wifi_disconnect_count<UINT64_MAX)++state.wifi_disconnect_count;
        state.wifi_last_disconnect_reason=reason;state.wifi_last_disconnect_us=now;
        p4_wifi_retry_later(&wifi_retry,now);
    }else if(base==IP_EVENT&&id==IP_EVENT_STA_GOT_IP){
        online=p4_wifi_retry_got_ip(&wifi_retry,now);
        if(online){
            state.wifi_connected=true;memcpy(state.wifi_ip,ip,sizeof(ip));state.wifi_last_got_ip_us=now;
        }
    }else if(base==IP_EVENT&&id==IP_EVENT_STA_LOST_IP){
        state.wifi_connected=false;state.wifi_ip[0]=0;
        p4_wifi_retry_lost_ip(&wifi_retry,now);
    }else if(base==ESP_HOSTED_EVENT&&id==ESP_HOSTED_EVENT_TRANSPORT_FAILURE){
        if(state.wifi_transport_failures<UINT32_MAX)++state.wifi_transport_failures;
        state.wifi_last_transport_failure_us=now;
        if(wifi_retry.phase!=P4_WIFI_STOPPED){
            state.wifi_connected=false;state.wifi_ip[0]=0;
            /* A stale station link may still be associated. Clear it at the
             * IP timeout before making a fresh connect call. */
            p4_wifi_retry_lost_ip(&wifi_retry,now);
        }
    }
    const bool changed=previous!=wifi_retry.phase;
    portEXIT_CRITICAL(&state_lock);
    if(changed&&wifi_retry_worker)xTaskNotifyGive(wifi_retry_worker);
    if(station_stopped&&changed)ESP_LOGW(TAG,"WLAN-Station gestoppt, erneuter Start geplant");
    if(disconnected)ESP_LOGW(TAG,"WLAN getrennt (Grund %u)",reason);
    if(online)ESP_LOGI(TAG,"WLAN verbunden: http://%s/  http://%s.local/",ip,network.hostname);
}
static void wifi_start(void) {
    const bool station=network.mode==P4_SETTINGS_STATION;
    esp_netif_t *interface=station?esp_netif_create_default_wifi_sta():esp_netif_create_default_wifi_ap();assert(interface);
    ESP_ERROR_CHECK(esp_netif_set_hostname(interface,network.hostname));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(ESP_HOSTED_EVENT,ESP_HOSTED_EVENT_TRANSPORT_FAILURE,wifi_event,NULL));
    if(station){
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,NULL));
        assert(xTaskCreatePinnedToCore(wifi_work,"p4_wifi",4096,NULL,3,&wifi_retry_worker,0)==pdPASS);
    }
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();init.nvs_enable=0;
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    wifi_config_t wifi={0};
    if(station) {
        memcpy(wifi.sta.ssid,network.ssid,strlen(network.ssid));
        memcpy(wifi.sta.password,network.password,strlen(network.password));
        wifi.sta.threshold.authmode=network.password[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&wifi));
    }else {
        const char *ssid=network.ssid;
        memcpy(wifi.ap.ssid,ssid,strlen(ssid));wifi.ap.ssid_len=strlen(ssid);
        memcpy(wifi.ap.password,network.password,strlen(network.password));
        wifi.ap.channel=1;wifi.ap.max_connection=4;
        wifi.ap.authmode=network.password[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&wifi));
        portENTER_CRITICAL(&state_lock);snprintf(state.wifi_ip,sizeof(state.wifi_ip),"192.168.4.1");portEXIT_CRITICAL(&state_lock);
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    /* This controller uses continuous operator leases, not battery operation.
     * Avoid buffering incoming commands until the next modem-sleep DTIM. */
    if(station)ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    memset(&wifi,0,sizeof(wifi));
    ESP_ERROR_CHECK(mdns_init());ESP_ERROR_CHECK(mdns_hostname_set(network.hostname));
    ESP_ERROR_CHECK(mdns_instance_name_set("PipNC ESP32-P4"));
    ESP_ERROR_CHECK(mdns_service_add(NULL,"_http","_tcp",80,NULL,0));
    ESP_LOGI(TAG,"Netzwerk: %s, Hostname %s; Zugangsdaten ausschliesslich aus Network.ini",station?"Station":"Access Point",network.hostname);
}
static void boot_health_complete(bool healthy){
    portENTER_CRITICAL(&state_lock);
    state.boot_verified=healthy;
    if(!healthy){
        boot_autostart_pending=false;
        if(!p4_message_present(state.runtime_error))state.runtime_error=p4_message(P4_MSG_RUNTIME_BOOT_CHECK);
    }
    /* Never turn a prior fault/STOP into IDLE while publishing boot health. */
    if(state.mode==P4_BOOTCHECK)state.mode=!healthy?P4_FAULT:atomic_load(&stop_requested)?P4_STOPPING:P4_IDLE;
    portEXIT_CRITICAL(&state_lock);
}
static void health_task(void *arg) {
    (void)arg;
    /* Web initialization has finished before this task is created. Wait for
     * the real worker to initialize its timer and Ethernet. A missing station
     * is still independent of firmware health and OTA confirmation. */
    const bool worker_ready=xSemaphoreTake(realtime_initialized,pdMS_TO_TICKS(2000))==pdTRUE;
    /* The complete UI snapshot is >3 KiB on RV32. Keep it off this small
     * boot-check task's stack; only the Ethernet-ready flag is needed here. */
    portENTER_CRITICAL(&state_lock);bool ethernet_ready=state.ethernet_ready;portEXIT_CRITICAL(&state_lock);
    bool healthy=worker_ready && realtime_task && ethernet_ready && heap_caps_check_integrity_all(true) &&
        heap_caps_get_total_size(MALLOC_CAP_SPIRAM)>=16*1024*1024;
    esp_ota_img_states_t ota_state;
    if(esp_ota_get_state_partition(esp_ota_get_running_partition(),&ota_state)==ESP_OK && ota_state==ESP_OTA_IMG_PENDING_VERIFY) {
        if(healthy)ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
        else ESP_ERROR_CHECK(esp_ota_mark_app_invalid_rollback_and_reboot());
    }
    boot_health_complete(healthy);
    ESP_LOGI(TAG,"Boot-Selbsttest: %s; EtherCAT-Bootstart einmalig ohne Antriebsfreigabe",healthy?"OK":"FEHLER");vTaskDelete(NULL);
}
/* Only bulk CPU0 workers cooperate. The bounded HTTP control/status task at
 * priority4 must not sleep inside each response and delay operator renewals. */
static void json_cooperate(void){preparation_yield();}
static void *json_allocate(size_t size){
    json_cooperate();
    /* Short HTTP/status JSON is bounded and latency-sensitive. Keep its many
     * small nodes in SRAM; large source/preview trees stay in bulk-task PSRAM. */
    unsigned caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    if(xPortGetCoreID()==0&&!xPortInIsrContext()&&uxTaskPriorityGet(NULL)>=4)caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    void *value=heap_caps_malloc(size,caps);
    if(!value&&(caps&MALLOC_CAP_INTERNAL))value=heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    return value;
}
static void json_release(void *value){json_cooperate();heap_caps_free(value);}
typedef struct {uint32_t calls;int64_t last_yield_us;bool initialized;} PreparationCooperation;
static void preparation_cooperate(PreparationCooperation *work){
    if(xPortGetCoreID()!=0||xPortInIsrContext()||uxTaskPriorityGet(NULL)>=4)return;
    if((++work->calls&63U)!=0)return;
    const int64_t now=esp_timer_get_time();
    if(!work->initialized||now<0||now<work->last_yield_us){
        work->last_yield_us=now;work->initialized=now>=0;return;
    }
    if((uint64_t)now-(uint64_t)work->last_yield_us<UINT64_C(1000))return;
    vTaskDelay(1); /* One scheduler tick; never an artificial delay per item. */
    work->last_yield_us=esp_timer_get_time();work->initialized=work->last_yield_us>=0;
}
static void preparation_yield(void){static _Thread_local PreparationCooperation work;preparation_cooperate(&work);}
/* A file burst must release the shared SDMMC host to Hosted-WLAN after each
 * read block. Unlike compiler cooperation, this is never batched/throttled. */
static void files_cooperate(void){vTaskDelay(1);}
void app_main(void) {
    snprintf(state.firmware_version,sizeof(state.firmware_version),"%s",esp_app_get_description()->version);
    bootloader_random_enable();controller_epoch=((uint64_t)esp_random()<<16)^esp_random();if(!controller_epoch)controller_epoch=1;bootloader_random_disable();
    cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);
    p4_program_set_yield(preparation_yield);
    p4_program_set_clock(esp_timer_get_time);
    /* Shared JSON traversal cooperates only in bulk CPU0 tasks. State/ACK
     * formatting in the bounded HTTPD task never inserts a scheduler sleep. */
    native_program_set_yield(json_cooperate);
    p4_shadow_set_clock(esp_timer_get_time);
    program_lock=xSemaphoreCreateMutex();assert(program_lock);
    files_lock=xSemaphoreCreateMutex();assert(files_lock);
    /* Configuration files are the only credential source; never copy secrets to
     * application NVS, firmware constants, public status or serial logs. */
    char source[48];PipNcDiagnostic error={0};
    bool missing=false;
    const bool configured=p4_file_service_boot_network(&network,source,sizeof(source),&missing,
                                                       (uint32_t)(controller_epoch&UINT32_C(0x7fffffff)),&error);
    if(!configured && !missing) {
        ESP_LOGE(TAG,"Network.ini diagnostic=%u; WLAN and EtherCAT remain off.",error.id);return;
    }
    if(!configured) {
        memset(&network,0,sizeof(network));network.mode=P4_SETTINGS_AP;
        snprintf(network.ssid,sizeof(network.ssid),"pipnc");
        snprintf(network.hostname,sizeof(network.hostname),"pipnc");
        state.network_error=error;
        snprintf(source,sizeof(source),"fallback");
        ESP_LOGW(TAG,"Network.ini nicht verfuegbar; Hotspot pipnc / http://pipnc.local/");
    }
    state.network_config_valid=configured;state.network_fallback=!configured;state.admin_configured=network.admin_key[0]!=0;
    snprintf(state.network_source,sizeof(state.network_source),"%s",source);
    snprintf(state.hostname,sizeof(state.hostname),"%s",network.hostname);
    p4_file_service_set_cooperate(files_cooperate);
    state.machine_config_valid=p4_file_service_boot_machine(&machine,state.machine_source,sizeof(state.machine_source),&state.machine_error);
    if(!state.machine_config_valid)ESP_LOGW(TAG,"Machine.ini diagnostic=%u; Master locked, WLAN available.",state.machine_error.id);
    if(!state.admin_configured)ESP_LOGW(TAG,"Network.ini: kein Admin-Schluessel; alle schreibenden Webaktionen gesperrt.");
    /* NVS is required by SDK components; Wi-Fi itself explicitly uses RAM. */
    ESP_ERROR_CHECK(nvs_flash_init());ESP_ERROR_CHECK(esp_netif_init());ESP_ERROR_CHECK(esp_event_loop_create_default());
    commands=xQueueCreateStatic(1,sizeof(LifecycleCommand),command_queue_bytes,&command_queue_storage);assert(commands);
    ESP_LOGI(TAG,"ESP32-P4: CPU1 EtherCAT/Motion, CPU0 Web/Compiler; Start ohne Antriebsfreigabe.");
    static StaticSemaphore_t realtime_initialized_storage;
    realtime_initialized=xSemaphoreCreateBinaryStatic(&realtime_initialized_storage);assert(realtime_initialized);
    assert(xTaskCreatePinnedToCore(realtime_worker,"p4_ec",12288,realtime_initialized,20,&realtime_task,1)==pdPASS);
    wifi_start();ESP_ERROR_CHECK(p4_web_start());
    assert(xTaskCreatePinnedToCore(health_task,"p4_health",4096,NULL,2,NULL,0)==pdPASS);
}
