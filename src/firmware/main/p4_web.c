#include "p4_message_json.h"
#include "p4_diagnostic_json.h"
#include "p4_storage_commit_json.h"
#include "p4_web.h"
#include "p4_runtime.h"
#include "p4_files.h"
#include "p4_network_json.h"
#include "p4_storage.h"
#include "p4_ui.h"
#include "p4_ui_http.h"
#include "p4_hosted_cpu0.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "lwip/sockets.h"
#include <stdatomic.h>
#include "mbedtls/sha256.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define P4_PROJECT "pipnc_p4_probe"
#define OTA_DEADLINE_US INT64_C(120000000)
#define INTERNAL_CAPS (MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)
#define PSRAM_CAPS (MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)
static httpd_handle_t server;

static void response_headers(httpd_req_t *req) {
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(req,"X-Frame-Options","DENY");
}
/* httpd_send is the public raw request transport, without the SDK's separate
 * writes for every header fragment. Normal request cleanup remains with HTTPD. */
static esp_err_t status_raw_response(httpd_req_t *req,const char *status,const char *payload){
    static const char format[]="HTTP/1.1 %s\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n%s\r\n";
    static const char exhausted[]="{\"ok\":false,\"message\":{\"id\":22001,\"params\":{}}}";
    char scratch[512];bool close=strcmp(status,"200 OK")!=0;
    size_t payload_size=strlen(payload);
    int header=snprintf(scratch,sizeof(scratch),format,status,payload_size,close?"Connection: close\r\n":"");
    char *packet=NULL;bool allocated=false;size_t size=0;
    if(header>0&&(size_t)header<sizeof(scratch)&&payload_size<=SIZE_MAX-(size_t)header){
        size=(size_t)header+payload_size;packet=cJSON_malloc(size);
    }
    if(packet){
        allocated=true;memcpy(packet,scratch,(size_t)header);memcpy(packet+header,payload,payload_size);
    }else{
        close=true;payload_size=sizeof(exhausted)-1;
        header=snprintf(scratch,sizeof(scratch),format,"500 Internal Server Error",payload_size,"Connection: close\r\n");
        if(header<=0||(size_t)header>=sizeof(scratch)||payload_size>sizeof(scratch)-(size_t)header){
            httpd_sess_trigger_close(req->handle,httpd_req_to_sockfd(req));return ESP_FAIL;
        }
        memcpy(scratch+header,exhausted,payload_size);packet=scratch;size=(size_t)header+payload_size;
    }
    const int socket=httpd_req_to_sockfd(req);struct timeval previous={0};socklen_t previous_size=sizeof(previous);
    esp_err_t result=ESP_FAIL;
    const bool saved=getsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&previous,&previous_size)==0&&previous_size==sizeof(previous);
    if(saved){
        const int64_t deadline=esp_timer_get_time()+INT64_C(100000);size_t sent=0;
        while(sent<size){
            const int64_t remaining=deadline-esp_timer_get_time();
            /* lwIP truncates timeval to milliseconds: zero would mean forever. */
            if(remaining<1000)break;
            const int64_t ms=remaining/1000<50?remaining/1000:50;
            const struct timeval wait={.tv_sec=0,.tv_usec=(long)(ms*1000)};
            if(setsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&wait,sizeof(wait))!=0)break;
            int count=httpd_send(req,packet+sent,size-sent);
            if(count<=0||(size_t)count>size-sent||esp_timer_get_time()>=deadline)break;
            sent+=(size_t)count;
        }
        if(sent==size)result=ESP_OK;
        if(setsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&previous,sizeof(previous))!=0)result=ESP_FAIL;
    }
    if(allocated)cJSON_free(packet);
    if(result!=ESP_OK||close)httpd_sess_trigger_close(req->handle,socket);
    return result;
}
static esp_err_t json_response(httpd_req_t *req,const char *status,cJSON *object) {
    const int64_t began=esp_timer_get_time();
    response_headers(req);httpd_resp_set_status(req,status);httpd_resp_set_type(req,"application/json");
    char *body=object?cJSON_PrintUnformatted(object):NULL;cJSON_Delete(object);
    const char *payload=body;
    if(!payload){status="500 Internal Server Error";httpd_resp_set_status(req,status);payload="{\"ok\":false,\"message\":{\"id\":22001,\"params\":{}}}";}
    const bool live_status=!strcmp(req->uri,"/api/status");
    const int64_t prepared=esp_timer_get_time();
    esp_err_t result=live_status?status_raw_response(req,status,payload):httpd_resp_send(req,payload,HTTPD_RESP_USE_STRLEN);
    const int64_t sent=esp_timer_get_time();cJSON_free(body);
    if(live_status&&(prepared-began>=50000||sent-prepared>=50000))
        ESP_LOGW("PipNC-HTTP","Status serialization=%"PRId64"us send=%"PRId64"us",prepared-began,sent-prepared);
    return result;
}
static PipNcDiagnostic diagnostic_or(PipNcDiagnostic value,uint32_t fallback){return value.id?value:pipnc_diagnostic(fallback);}
static esp_err_t error_response(httpd_req_t *req,const char *status,PipNcDiagnostic error) {
    /* Rejected bodies are not drained or reused as a second request. */
    httpd_resp_set_hdr(req,"Connection","close");
    cJSON *j=cJSON_CreateObject();if(j&&(!cJSON_AddBoolToObject(j,"ok",false)||!p4_message_put(j,"message",p4_diagnostic_json(error)))){cJSON_Delete(j);j=NULL;}
    esp_err_t result=json_response(req,status,j);
    httpd_sess_trigger_close(req->handle,httpd_req_to_sockfd(req));
    return result;
}
static bool authenticated(httpd_req_t *req) {
    if(p4_ui_basic_authenticated(req))return req->method!=HTTP_POST||p4_ui_same_origin(req);
    const char *expected=p4_admin_token();char value[160];
    if(!expected||!*expected||strlen(expected)>128)return false;
    size_t size=httpd_req_get_hdr_value_len(req,"Authorization");
    if(size<8||size>=sizeof(value)||httpd_req_get_hdr_value_str(req,"Authorization",value,sizeof(value))!=ESP_OK)return false;
    size_t n=strlen(expected);if(size!=7+n||memcmp(value,"Bearer ",7))return false;
    unsigned difference=0;for(size_t i=0;i<n;i++)difference|=(unsigned char)value[7+i]^(unsigned char)expected[i];
    return difference==0;
}
static const char *mode_name(P4Mode mode) {
    switch(mode){case P4_BOOTCHECK:return "bootcheck";case P4_IDLE:return "idle";case P4_STARTING:return "starting";case P4_RUNNING:return "running";
        case P4_CONFIGURING:return "configuring";case P4_RECOVERING:return "recovering";case P4_SHADOW:return "shadow";case P4_FAULT:return "fault";case P4_BENCHMARK:return "benchmark";case P4_UPDATING:return "updating";case P4_STOPPING:return "stopping";default:return "unknown";}
}
static void add_u64(cJSON *o,const char *key,uint64_t value) {
    if(value<=UINT64_C(9007199254740991))cJSON_AddNumberToObject(o,key,(double)value);
    else {char text[24];snprintf(text,sizeof(text),"%"PRIu64,value);cJSON_AddStringToObject(o,key,text);}
}
static cJSON *bytes_json(const uint8_t *bytes,size_t count) {
    cJSON *a=cJSON_CreateArray();if(!a)return NULL;
    for(size_t i=0;i<count;i++)cJSON_AddItemToArray(a,cJSON_CreateNumber(bytes[i]));
    return a;
}
static cJSON *timing_json(const P4BenchmarkTiming *t) {
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    if(!cJSON_AddNumberToObject(o,"calls",t->calls))goto bad;
    if(!cJSON_AddNumberToObject(o,"max_us",t->max_us))goto bad;
    if(!cJSON_AddNumberToObject(o,"calls_at_or_over_1ms",t->calls_at_or_over_1ms))goto bad;
    if(!cJSON_AddNumberToObject(o,"mean_us",t->mean_us))goto bad;
    if(!cJSON_AddNumberToObject(o,"rms_us",t->rms_us))goto bad;
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *heap_json(P4BenchmarkHeap h) {
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    if(!cJSON_AddNumberToObject(o,"internal_free",h.internal_free))goto bad;
    if(!cJSON_AddNumberToObject(o,"internal_largest",h.internal_largest))goto bad;
    if(!cJSON_AddNumberToObject(o,"psram_free",h.psram_free))goto bad;
    if(!cJSON_AddNumberToObject(o,"psram_largest",h.psram_largest))goto bad;
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *live_heap_json(void) {
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    /* Largest-block queries traverse the entire TLSF pool under its heap
     * lock. Live status must never make CPU1 allocation wait for that walk. */
    cJSON_AddNumberToObject(o,"internal_free",(double)heap_caps_get_free_size(INTERNAL_CAPS));
    cJSON_AddNumberToObject(o,"psram_free",(double)heap_caps_get_free_size(PSRAM_CAPS));
    cJSON_AddNumberToObject(o,"internal_minimum",(double)heap_caps_get_minimum_free_size(INTERNAL_CAPS));
    cJSON_AddNumberToObject(o,"psram_minimum",(double)heap_caps_get_minimum_free_size(PSRAM_CAPS));
    cJSON_AddNullToObject(o,"internal_largest");cJSON_AddNullToObject(o,"psram_largest");
    cJSON_AddBoolToObject(o,"largest_available",false);return o;
}
static cJSON *benchmark_json(const P4BenchmarkResult *b) {
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
#define NUMBER(field) if(!cJSON_AddNumberToObject(o,#field,b->field))goto bad
    NUMBER(version);NUMBER(passed);NUMBER(error_code);NUMBER(checks);NUMBER(total_us);NUMBER(pointer_bytes);NUMBER(double_bytes);
    NUMBER(motion_axis_bytes);NUMBER(homing_cycle_bytes);NUMBER(path_state_bytes);NUMBER(trajectory_state_bytes);NUMBER(events_state_bytes);
    NUMBER(trajectory_hot_prefix_bytes);NUMBER(events_hot_prefix_bytes);NUMBER(small_internal_bytes);NUMBER(plan_alloc_bytes);
    NUMBER(segments);NUMBER(pieces);NUMBER(motion_ticks);NUMBER(path_ticks);NUMBER(trajectory_ticks);NUMBER(prepare_budget);
    NUMBER(maximum_following_mm);NUMBER(final_endpoint_error_mm);NUMBER(planned_seconds);
#undef NUMBER
    if(!p4_message_put(o,"error",p4_diagnostic_json(b->error)))goto bad;

    if(!p4_message_put(o,"heap_before",heap_json(b->before)))goto bad;
    if(!p4_message_put(o,"heap_after",heap_json(b->after)))goto bad;
    if(!p4_message_put(o,"timer_empty",timing_json(&b->timer_empty)))goto bad;
    if(!p4_message_put(o,"motion3",timing_json(&b->motion3)))goto bad;
    if(!p4_message_put(o,"path",timing_json(&b->path)))goto bad;
    if(!p4_message_put(o,"prepare",timing_json(&b->prepare)))goto bad;
    if(!p4_message_put(o,"trajectory",timing_json(&b->trajectory)))goto bad;
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *receive_timing_json(const P4MasterReceiveTiming *t){
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    add_u64(o,"cycle",t->cycle);
    if(!cJSON_GetObjectItemCaseSensitive(o,"cycle")||!cJSON_AddBoolToObject(o,"valid",t->valid))goto bad;
#define TRACE_NUMBER(field) if(!cJSON_AddNumberToObject(o,#field,t->field))goto bad
    TRACE_NUMBER(stage_mask);TRACE_NUMBER(lrw_send_us);TRACE_NUMBER(lrw_wait_us);TRACE_NUMBER(al_send_us);TRACE_NUMBER(al_wait_us);TRACE_NUMBER(pre_fault_us);
    TRACE_NUMBER(lrw_send_max_us);TRACE_NUMBER(lrw_wait_max_us);TRACE_NUMBER(al_send_max_us);TRACE_NUMBER(al_wait_max_us);TRACE_NUMBER(al_wkc);
#undef TRACE_NUMBER
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *master_json(const P4MasterSnapshot *m) {
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    cJSON_AddStringToObject(o,"state",m->state_name);cJSON_AddNumberToObject(o,"recovery_phase",m->recovery_phase);if(!p4_message_put(o,"recovery_error",p4_message_json(m->recovery_error)))goto bad;
    if(!p4_message_put(o,"fault_reason",p4_message_json(m->fault_reason)))goto bad;
#define NUMBER(field) cJSON_AddNumberToObject(o,#field,m->field)
#define BOOLEAN(field) cJSON_AddBoolToObject(o,#field,m->field)
#define COUNTER(field) add_u64(o,#field,m->field)
    NUMBER(fault);NUMBER(discovered_slaves);NUMBER(aggregate_al_state);NUMBER(last_wkc);NUMBER(expected_wkc);NUMBER(mapped_bytes);
    NUMBER(output_bytes);NUMBER(input_bytes);NUMBER(sdo_writes_ok);NUMBER(sdo_readbacks_ok);NUMBER(fault_slave);NUMBER(fault_index);NUMBER(fault_subindex);NUMBER(reference_inputs);
    BOOLEAN(opened);BOOLEAN(mapped);BOOLEAN(link_up);BOOLEAN(inputs_valid);BOOLEAN(all_outputs_zero);BOOLEAN(actuators_off);BOOLEAN(cyclic_templates_active);BOOLEAN(safeop_requested);BOOLEAN(safeop_confirmed);BOOLEAN(watchdog_verified);BOOLEAN(fault_details_collected);
    NUMBER(fault_diagnostic_us);NUMBER(digital_inputs);BOOLEAN(di_valid);BOOLEAN(motion_enabled);BOOLEAN(controller_owned);BOOLEAN(stage_valid);COUNTER(stage_sequence);COUNTER(stage_rejections);COUNTER(stage_expirations);if(!p4_message_put(o,"stage_error",p4_message_json(m->stage_error)))goto bad;
    COUNTER(commission_attempts);COUNTER(cycles);COUNTER(valid_cycles);COUNTER(wc_incomplete_cycles);COUNTER(wc_incomplete_streak);COUNTER(max_wc_incomplete_streak);
    COUNTER(receive_timeout_cycles);COUNTER(send_errors);COUNTER(drive_fault_cycles);COUNTER(link_loss_count);COUNTER(deadline_misses);COUNTER(unexpected_counter_changes);COUNTER(output_invariant_failures);
    COUNTER(first_fault_cycle);COUNTER(first_fault_us);COUNTER(sample_time_us);
    NUMBER(last_roundtrip_us);NUMBER(max_roundtrip_us);NUMBER(last_cycle_us);NUMBER(max_cycle_us);NUMBER(last_period_us);NUMBER(max_period_us);NUMBER(max_late_us);
    if(!p4_message_put(o,"receive_timing",receive_timing_json(&m->receive_timing)))goto bad;
#undef NUMBER
#undef BOOLEAN
#undef COUNTER
    if(!p4_message_put(o,"outputs",bytes_json(m->outputs,sizeof(m->outputs))))goto bad;
    if(!p4_message_put(o,"inputs",bytes_json(m->inputs,sizeof(m->inputs))))goto bad;
    cJSON *slaves=cJSON_AddArrayToObject(o,"slaves"),*drives=cJSON_AddArrayToObject(o,"drives");
    for(unsigned i=0;slaves&&i<P4_MASTER_SLAVES;i++){
        const P4MasterSlave *s=&m->slaves[i];cJSON *v=cJSON_CreateObject();if(!v)break;
        cJSON_AddNumberToObject(v,"position",i);cJSON_AddNumberToObject(v,"vendor_id",s->vendor_id);cJSON_AddNumberToObject(v,"product_code",s->product_code);
        cJSON_AddNumberToObject(v,"revision",s->revision);cJSON_AddNumberToObject(v,"configured_address",s->configured_address);
        cJSON_AddNumberToObject(v,"al_state",s->al_state);cJSON_AddNumberToObject(v,"al_status",s->al_status);cJSON_AddItemToArray(slaves,v);
        cJSON_AddBoolToObject(v,"fault_state_valid",s->fault_state_valid);cJSON_AddNumberToObject(v,"fault_read_wkc",s->fault_read_wkc);
        cJSON_AddNumberToObject(v,"fault_al_state",s->fault_al_state);cJSON_AddNumberToObject(v,"fault_al_status",s->fault_al_status);
    }
    for(unsigned i=0;drives&&i<P4_MASTER_DRIVES;i++){
        const P4MasterDrive *d=&m->drives[i];cJSON *v=cJSON_CreateObject();if(!v)goto bad;
        if(!cJSON_AddItemToArray(drives,v)){cJSON_Delete(v);goto bad;
        }
        cJSON_AddNumberToObject(v,"axis",i);cJSON_AddNumberToObject(v,"encoder_status",d->encoder_status);cJSON_AddNumberToObject(v,"counter_raw",d->counter_raw);
        cJSON_AddNumberToObject(v,"latch_raw",d->latch_raw);cJSON_AddNumberToObject(v,"status_word",d->status_word);cJSON_AddNumberToObject(v,"counter_delta",d->counter_delta);
        /* Internal diagnostic counts, no physical position or trusted reference. */
        if(d->counter_accumulated>=-INT64_C(9007199254740991)&&d->counter_accumulated<=INT64_C(9007199254740991))cJSON_AddNumberToObject(v,"counter_accumulated",(double)d->counter_accumulated);
        else {char text[24];snprintf(text,sizeof(text),"%"PRId64,d->counter_accumulated);cJSON_AddStringToObject(v,"counter_accumulated",text);}
        cJSON_AddBoolToObject(v,"reference_input",d->reference_input);cJSON_AddBoolToObject(v,"input2",d->input2);cJSON_AddBoolToObject(v,"warning",d->warning);
        cJSON_AddBoolToObject(v,"error",d->error);cJSON_AddBoolToObject(v,"sync_error",d->sync_error);if(!p4_message_put(v,"input_bytes",bytes_json(d->input_bytes,sizeof(d->input_bytes))))goto bad;
    }
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *plan_benchmark_json(const P4PlanBenchmarkResult *p) {
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    if(!cJSON_AddBoolToObject(o,"ready",p->ready)||!p4_message_put(o,"message",p4_message_json(p4_message(p->message_id)))||!p4_message_put(o,"successor_message",p4_message_json(p4_message(p->successor_message_id)))||!p4_message_put(o,"error",p4_diagnostic_json(p->error))||
       !cJSON_AddBoolToObject(o,"synthetic_context",true)||!cJSON_AddBoolToObject(o,"physical_motion",false)||
       !cJSON_AddBoolToObject(o,"rolling",p->rolling)||!cJSON_AddBoolToObject(o,"total_known",p->total_known)||
       !cJSON_AddStringToObject(o,"source_name","haase-sphere-burnin-100mm-1mm.nc")||!cJSON_AddStringToObject(o,"document_key",p->key))goto bad;
#define PLAN_NUMBER(field) if(!cJSON_AddNumberToObject(o,#field,p->field))goto bad
    PLAN_NUMBER(source_bytes);PLAN_NUMBER(motion_count);PLAN_NUMBER(event_count);PLAN_NUMBER(window_segments);
    PLAN_NUMBER(stream_bytes);PLAN_NUMBER(event_bytes);PLAN_NUMBER(buffer_bytes);PLAN_NUMBER(buffered_seconds);
    PLAN_NUMBER(successor_batches);
    if(!(p->total_known&&isfinite(p->planned_seconds)&&p->planned_seconds>=0.?cJSON_AddNumberToObject(o,"planned_seconds",p->planned_seconds):cJSON_AddNullToObject(o,"planned_seconds")))goto bad;
#undef PLAN_NUMBER
    if(!cJSON_AddBoolToObject(o,"successor_checked",p->successor_checked)||!cJSON_AddBoolToObject(o,"successor_required",p->successor_required)||
       !cJSON_AddBoolToObject(o,"successor_ready",p->successor_ready)||!cJSON_AddBoolToObject(o,"successor_clock_valid",p->successor_clock_valid)||
       false)goto bad;
    if(p->successor_clock_valid){add_u64(o,"successor_us",p->successor_us);if(!cJSON_GetObjectItemCaseSensitive(o,"successor_us"))goto bad;
    }
    else if(!cJSON_AddNullToObject(o,"successor_us"))goto bad;
    cJSON *start=cJSON_AddArrayToObject(o,"synthetic_start_count");if(!start)goto bad;
    for(unsigned a=0;a<3;a++){
        cJSON *value=cJSON_CreateNumber((double)p->synthetic_start_count[a]);if(!value)goto bad;
        if(!cJSON_AddItemToArray(start,value)){cJSON_Delete(value);goto bad;
        }
    }
    cJSON *timing=cJSON_AddObjectToObject(o,"timing");if(!timing||!cJSON_AddBoolToObject(timing,"clock_valid",p->timing.clock_valid))goto bad;
#define PLAN_TIME(field) do{add_u64(timing,#field,p->timing.field);if(!cJSON_GetObjectItemCaseSensitive(timing,#field))goto bad;}while(0)
    PLAN_TIME(compiler_us);PLAN_TIME(resolved_us);PLAN_TIME(lookahead_us);PLAN_TIME(total_us);
#undef PLAN_TIME
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *control_json(const P4ControlSnapshot *s);
static cJSON *machine_json(const P4MachineSettings *m,bool ini);
static const char *ui_reason_name(unsigned reason) {
    static const char *const names[]={"none","oom","serialize","wrong_fd","socket_deadline","socket_send","socket_option","input_frame","client_free"};
    return reason<sizeof(names)/sizeof(names[0])?names[reason]:"unknown";
}
static cJSON *ui_transport_json(void) {
    P4UiDiagnostics d={0};p4_ui_diagnostics(&d);
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
#define UI_NUMBER(field) if(!cJSON_AddNumberToObject(o,#field,d.field))goto bad
    UI_NUMBER(build_last_us);UI_NUMBER(build_max_us);UI_NUMBER(format_last_us);UI_NUMBER(format_max_us);
    UI_NUMBER(send_last_us);UI_NUMBER(send_max_us);UI_NUMBER(frames_sent);UI_NUMBER(states_skipped);UI_NUMBER(send_failures);
    UI_NUMBER(failures);UI_NUMBER(client_frees);UI_NUMBER(last_error);UI_NUMBER(last_failure_error);
    UI_NUMBER(last_reason);UI_NUMBER(last_failure_reason);
    UI_NUMBER(last_failure_sent_bytes);UI_NUMBER(last_failure_total_bytes);UI_NUMBER(last_failure_fd);
    UI_NUMBER(last_failure_kind);UI_NUMBER(last_failure_role);
    UI_NUMBER(pump_wake_last_us);UI_NUMBER(pump_wake_max_us);UI_NUMBER(pump_queue_last_us);UI_NUMBER(pump_queue_max_us);
#undef UI_NUMBER
    if(!cJSON_AddStringToObject(o,"last_reason_name",ui_reason_name((unsigned)d.last_reason))||
       !cJSON_AddStringToObject(o,"last_failure_reason_name",ui_reason_name((unsigned)d.last_failure_reason)))goto bad;
    return o;
bad:cJSON_Delete(o);return NULL;
}
/* Only boot totals accompany routine status. Per-task records are explicit
 * diagnostics, never a repeated browser live-state payload. */
static cJSON *hosted_cpu0_json(bool details) {
    P4HostedCpu0Snapshot d={0};p4_hosted_cpu0_snapshot(&d);
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    if(!cJSON_AddBoolToObject(o,"installed",d.installed))goto bad;
#define HOSTED_NUMBER(field) if(!cJSON_AddNumberToObject(o,#field,d.field))goto bad
    HOSTED_NUMBER(created);HOSTED_NUMBER(started);HOSTED_NUMBER(create_failures);
    HOSTED_NUMBER(affinity_failures);HOSTED_NUMBER(records_dropped);HOSTED_NUMBER(record_count);
#undef HOSTED_NUMBER
    if(details){
        cJSON *records=cJSON_AddArrayToObject(o,"tasks");if(!records)goto bad;
        for(unsigned i=0;i<d.record_count&&i<P4_HOSTED_CPU0_TASK_RECORDS;i++){
            const P4HostedCpu0Task *t=&d.tasks[i];cJSON *r=cJSON_CreateObject();
            if(!r)goto bad;
            if(!cJSON_AddItemToArray(records,r)){cJSON_Delete(r);goto bad;
            }
            if(!cJSON_AddStringToObject(r,"name",t->name)||!cJSON_AddNumberToObject(r,"priority",t->priority)||
               !cJSON_AddNumberToObject(r,"stack_bytes",t->stack_bytes)||!cJSON_AddBoolToObject(r,"created",t->created)||
               !cJSON_AddBoolToObject(r,"started",t->started))goto bad;
            if(t->started){
                if(!cJSON_AddNumberToObject(r,"affinity_core",t->affinity_core)||!cJSON_AddNumberToObject(r,"observed_core",t->observed_core))goto bad;
            }else if(!cJSON_AddNullToObject(r,"affinity_core")||!cJSON_AddNullToObject(r,"observed_core"))goto bad;
        }
    }
    return o;
bad:cJSON_Delete(o);return NULL;
}
static esp_err_t status_handler(httpd_req_t *req) {
    const int64_t began=esp_timer_get_time();
    P4RuntimeSnapshot s;p4_runtime_snapshot(&s);cJSON *j=cJSON_CreateObject();if(!j)return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22001));
    const esp_app_desc_t *app=esp_app_get_description();
    cJSON_AddBoolToObject(j,"ok",true);cJSON_AddStringToObject(j,"project_name",app->project_name);cJSON_AddStringToObject(j,"version",app->version);
    cJSON_AddStringToObject(j,"idf_version",app->idf_ver);cJSON_AddStringToObject(j,"mode",mode_name(s.mode));cJSON_AddBoolToObject(j,"ethernet_ready",s.ethernet_ready);cJSON_AddBoolToObject(j,"boot_verified",s.boot_verified);
    if(!p4_message_put(j,"runtime_error",p4_message_json(s.runtime_error)))goto bad;
    if(!p4_message_put(j,"workspace_message",p4_message_json(s.workspace_message)))goto bad;
    if(!p4_message_put(j,"program_message",p4_message_json(s.program_message)))goto bad;
    if(!p4_message_put(j,"program_override_message",p4_message_json(s.program_override_message)))goto bad;
    cJSON_AddStringToObject(j,"core_state",s.core_state==P4_CORE_RUN?"RUN":"STOP");
    cJSON_AddNumberToObject(j,"core_status_bits",s.core_status_bits);
    cJSON_AddNumberToObject(j,"core_ack_required_bits",s.core_ack_required_bits);
    cJSON_AddBoolToObject(j,"drive_recovery_required",s.drive_recovery_required);
    cJSON_AddBoolToObject(j,"files_saving",s.files_saving);
    cJSON *core_events=cJSON_AddArrayToObject(j,"core_events");
    for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++){
        const P4CoreEvent *event=&s.core_events[i];cJSON *item=cJSON_CreateObject();
        if(!item||!cJSON_AddItemToArray(core_events,item)){cJSON_Delete(item);cJSON_Delete(j);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22001));}
        add_u64(item,"id",event->id);add_u64(item,"raised_us",event->raised_us);
        cJSON_AddNumberToObject(item,"kind",event->kind);
        cJSON_AddBoolToObject(item,"pending",event->pending);cJSON_AddBoolToObject(item,"recovering",event->recovering);
        cJSON_AddBoolToObject(item,"requires_ack",event->requires_ack);if(!p4_message_put(item,"cause",p4_message_json(event->cause)))goto bad;
    }
    if(!p4_message_put(j,"ui_transport",ui_transport_json()))goto bad;
    if(!p4_message_put(j,"hosted_cpu0",hosted_cpu0_json(false)))goto bad;
    add_u64(j,"uptime_us",(uint64_t)esp_timer_get_time());
    add_u64(j,"server_time_us",(uint64_t)esp_timer_get_time());add_u64(j,"controller_epoch",s.controller_epoch);
    if(!p4_message_put(j,"control",control_json(&s.control)))goto bad;
    cJSON_AddBoolToObject(j,"control_configured",s.control_configured);cJSON_AddBoolToObject(j,"shadow_passed",s.shadow_passed);cJSON_AddBoolToObject(j,"shadow_active",s.shadow_active);
    add_u64(j,"shadow_cycles",s.shadow_cycles);add_u64(j,"shadow_max_us",s.shadow_max_us);if(!p4_message_put(j,"shadow_error",p4_message_json(s.shadow_error)))goto bad;
    cJSON_AddNumberToObject(j,"shadow_window_handoffs",s.shadow_window_handoffs);
    cJSON *rt=cJSON_AddObjectToObject(j,"realtime_timing");
#define RT_TIME(field) cJSON_AddNumberToObject(rt,#field,s.timing.field)
    RT_TIME(bus_last_us);RT_TIME(bus_max_us);RT_TIME(control_last_us);RT_TIME(control_max_us);
    RT_TIME(publication_last_us);RT_TIME(publication_max_us);RT_TIME(total_last_us);RT_TIME(total_max_us);
#undef RT_TIME
    if(s.control_overrun.at_us){
        const P4ControlOverrun *sample=&s.control_overrun;
        cJSON *overrun=cJSON_AddObjectToObject(rt,"last_control_overrun");if(!overrun)goto bad;
#define OVERRUN_TIME(field) add_u64(overrun,#field,sample->field)
        OVERRUN_TIME(at_us);OVERRUN_TIME(elapsed_us);OVERRUN_TIME(bus_us);OVERRUN_TIME(prefix_us);
        OVERRUN_TIME(control_step_us);OVERRUN_TIME(postbus_other_us);OVERRUN_TIME(program_id);
#undef OVERRUN_TIME
        cJSON_AddNumberToObject(overrun,"control_mode",sample->control_mode);
        cJSON_AddNumberToObject(overrun,"program_source_line",sample->program_source_line);
        cJSON_AddNumberToObject(overrun,"program_source_index",sample->program_source_index);
        cJSON_AddNumberToObject(overrun,"program_curve_kind",sample->program_curve_kind);
    }
    cJSON *shadow_timing=cJSON_AddObjectToObject(j,"shadow_timing");
    const char *shadow_phases[]={"input","control","plant","admission"};
    for(unsigned i=0;i<4;i++){
        char key[32];snprintf(key,sizeof(key),"%s_last_us",shadow_phases[i]);cJSON_AddNumberToObject(shadow_timing,key,s.shadow_phase_last_us[i]);
        snprintf(key,sizeof(key),"%s_max_us",shadow_phases[i]);cJSON_AddNumberToObject(shadow_timing,key,s.shadow_phase_max_us[i]);
    }
    cJSON_AddBoolToObject(j,"owner_active",s.owner_active);cJSON_AddStringToObject(j,"owner_name",s.owner_name);
    cJSON_AddBoolToObject(j,"program_preparing",s.program_preparing);cJSON_AddBoolToObject(j,"program_ready",s.program_ready);add_u64(j,"program_id",s.program_id);
    cJSON_AddStringToObject(j,"program_name",s.program_name);cJSON_AddStringToObject(j,"program_key",s.program_key);if(!p4_message_put(j,"program_error",p4_diagnostic_json(s.program_error)))goto bad;
    cJSON_AddNumberToObject(j,"program_motion_count",s.program_motion_count);cJSON_AddNumberToObject(j,"program_event_count",s.program_event_count);cJSON_AddNumberToObject(j,"program_estimated_seconds",s.program_estimated_seconds);
    cJSON_AddBoolToObject(j,"workspace_pending",s.workspace_pending);cJSON_AddBoolToObject(j,"nc_config_saving",s.nc_config_saving);add_u64(j,"stored_limits_revision",s.stored_limits_revision);if(!p4_message_put(j,"workspace_error",p4_diagnostic_json(s.workspace_error)))goto bad;
    P4MachineSettings configuration;p4_runtime_machine(&configuration);if(!p4_message_put(j,"configuration",machine_json(&configuration,false)))goto bad;
    cJSON *network=cJSON_AddObjectToObject(j,"network");
    cJSON_AddBoolToObject(network,"config_valid",s.network_config_valid);cJSON_AddBoolToObject(network,"fallback",s.network_fallback);cJSON_AddBoolToObject(network,"connected",s.wifi_connected);
    cJSON_AddStringToObject(network,"hostname",s.hostname);cJSON_AddStringToObject(network,"ip",s.wifi_ip);
    add_u64(network,"disconnect_count",s.wifi_disconnect_count);cJSON_AddNumberToObject(network,"last_disconnect_reason",s.wifi_last_disconnect_reason);
    add_u64(network,"last_disconnect_us",s.wifi_last_disconnect_us);add_u64(network,"last_got_ip_us",s.wifi_last_got_ip_us);
    cJSON_AddNumberToObject(network,"connect_attempts",s.wifi_connect_attempts);
    cJSON_AddNumberToObject(network,"last_connect_result",s.wifi_last_connect_result);
    cJSON_AddNumberToObject(network,"link_checks",s.wifi_link_checks);
    cJSON_AddNumberToObject(network,"last_link_check_result",s.wifi_last_link_check_result);
    cJSON_AddNumberToObject(network,"station_restart_attempts",s.wifi_station_restart_attempts);
    cJSON_AddNumberToObject(network,"transport_failures",s.wifi_transport_failures);
    add_u64(network,"last_transport_failure_us",s.wifi_last_transport_failure_us);
    cJSON_AddStringToObject(network,"source",s.network_source);cJSON_AddBoolToObject(network,"admin_configured",s.admin_configured);
    if(!p4_message_put(network,"error",p4_diagnostic_json(s.network_error)))goto bad;
    cJSON *machine=cJSON_AddObjectToObject(j,"machine_config");
    cJSON_AddBoolToObject(machine,"valid",s.machine_config_valid);cJSON_AddStringToObject(machine,"source",s.machine_source);if(!p4_message_put(machine,"error",p4_diagnostic_json(s.machine_error)))goto bad;
    cJSON_AddNumberToObject(j,"skipped_alarms",s.skipped_alarms);cJSON_AddNumberToObject(j,"max_alarm_lateness_us",s.max_alarm_lateness_us);
    cJSON_AddNumberToObject(j,"ethernet_rx_drops",s.ethernet_rx_drops);
    if(!p4_message_put(j,"program_override_error",p4_diagnostic_json(s.program_override_error)))goto bad;
    if(!p4_message_put(j,"master",master_json(&s.master)))goto bad;
    cJSON_AddBoolToObject(j,"benchmark_available",s.benchmark_available);cJSON_AddBoolToObject(j,"benchmark_active",s.benchmark_active);
    if(!p4_message_put(j,"benchmark",s.benchmark_available?benchmark_json(&s.benchmark):cJSON_CreateNull()))goto bad;
    cJSON_AddBoolToObject(j,"plan_benchmark_available",s.plan_benchmark_available);
    if(!p4_message_put(j,"plan_benchmark",s.plan_benchmark_available||s.plan_benchmark.message_id||s.plan_benchmark.error.id?plan_benchmark_json(&s.plan_benchmark):cJSON_CreateNull()))goto bad;
    if(!p4_message_put(j,"heap",live_heap_json()))goto bad;
    const esp_partition_t *slot=esp_ota_get_next_update_partition(NULL);cJSON_AddNumberToObject(j,"ota_slot_bytes",slot?slot->size:0);
    add_u64(j,"status_build_us",(uint64_t)(esp_timer_get_time()-began));
    return json_response(req,"200 OK",j);
bad:cJSON_Delete(j);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22001));
}
static esp_err_t command_handler(httpd_req_t *req) {
    if(!authenticated(req)){httpd_resp_set_hdr(req,"WWW-Authenticate","Bearer");return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22012));}
    if(req->content_len||strchr(req->uri,'?'))return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22013));
    P4Command command;
    if(!strcmp(req->uri,"/api/start"))command=P4_START;else if(!strcmp(req->uri,"/api/stop"))command=P4_MASTER_STOP;else if(!strcmp(req->uri,"/api/benchmark"))command=P4_BENCH;else if(!strcmp(req->uri,"/api/recover"))command=P4_RECOVER;else if(!strcmp(req->uri,"/api/shadow"))command=P4_RUN_SHADOW;else return error_response(req,"404 Not Found",pipnc_diagnostic(PIPNC_DIAG_WEB_22014));
    PipNcDiagnostic error={0};if(!p4_runtime_command(command,&error))return error_response(req,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_WEB_22006));
    cJSON *j=cJSON_CreateObject();if(j){cJSON_AddBoolToObject(j,"ok",true);}
    return json_response(req,"202 Accepted",j);
}
/* Only this CPU0 worker performs long HTTP/file operations. The HTTP task
 * stays available for lease renewal/STOP; there is no deferred motion queue. */
static QueueHandle_t web_jobs;
static atomic_bool web_busy;
static cJSON *numbers3(const double *v){cJSON *a=cJSON_CreateArray();for(unsigned i=0;a&&i<3;i++)cJSON_AddItemToArray(a,isfinite(v[i])?cJSON_CreateNumber(v[i]):cJSON_CreateNull());return a;}
static cJSON *counts3(const int64_t *v){cJSON *a=cJSON_CreateArray();for(unsigned i=0;a&&i<3;i++)cJSON_AddItemToArray(a,cJSON_CreateNumber((double)v[i]));return a;}
static cJSON *control_json(const P4ControlSnapshot *s){
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
#define N(f) cJSON_AddNumberToObject(o,#f,s->f)
#define B(f) cJSON_AddBoolToObject(o,#f,s->f)
#define U(f) add_u64(o,#f,s->f)
#define M(f) do{if(!p4_message_put(o,#f,p4_message_json(s->f)))goto bad;}while(0)
    U(epoch);U(request_sequence);U(command_id);U(sample_us);U(deadline_us);N(mode);N(axis);N(fault_axis);N(recovery_phase);
    B(configured);B(fault);B(finished);B(stop_confirmed);B(recovery_active);B(program_attached);M(error);N(homing_phase);M(homing_error);M(recovery_error);
    N(reference_mask);N(enable_mask);N(reference_inputs);U(program_id);B(program_active);B(program_paused);B(program_finished);
    N(program_boundary);N(event_index);U(event_nonce);N(program_source_line);N(program_source_index);N(program_piece_index);
    N(program_elapsed_seconds);N(program_total_seconds);N(program_progress_mm);N(program_piece_progress_mm);M(program_error);N(program_phase);
    B(program_streaming);B(program_total_known);N(program_buffered_seconds);
    U(program_window_generation);U(program_published_generation);U(program_acknowledged_generation);
    U(limits_revision);U(override_revision);U(override_applied_revision);N(override_requested_percent);N(override_percent);B(override_preparing);B(can_override);B(work_enabled);
#undef N
#undef B
#undef U
#undef M
    if(!p4_message_put(o,"raw_count",counts3(s->raw_count)))goto bad;
    if(!p4_message_put(o,"origin_count",counts3(s->origin_count)))goto bad;
    if(!p4_message_put(o,"position_count",counts3(s->position_count)))goto bad;
    if(!p4_message_put(o,"target_count",counts3(s->target_count)))goto bad;
    if(!p4_message_put(o,"planned_velocity",numbers3(s->planned_velocity)))goto bad;
    if(!p4_message_put(o,"output_velocity",numbers3(s->output_velocity)))goto bad;
    if(!p4_message_put(o,"following_error_mm",numbers3(s->following_error_mm)))goto bad;
    cJSON *a=cJSON_AddArrayToObject(o,"control"),*v=cJSON_AddArrayToObject(o,"velocity");for(unsigned i=0;i<3;i++){cJSON_AddItemToArray(a,cJSON_CreateNumber(s->output.control[i]));cJSON_AddItemToArray(v,cJSON_CreateNumber(s->output.velocity[i]));}
    cJSON_AddNumberToObject(o,"aux_mask",s->output.aux_mask);if(!p4_message_put(o,"min_count",counts3(s->work_limits.min_count)))goto bad;
    if(!p4_message_put(o,"max_count",counts3(s->work_limits.max_count)))goto bad;
    cJSON_AddBoolToObject(o,"z_guard",s->work_limits.z_guard);return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *machine_json(const P4MachineSettings *m,bool ini){
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    cJSON_AddBoolToObject(o,"valid",m->status==P4_SETTINGS_VALID);cJSON_AddBoolToObject(o,"motion_config_valid",m->motion_config_valid);
    cJSON_AddNumberToObject(o,"run_current_ma",m->run_current_ma);cJSON_AddNumberToObject(o,"hold_current_ma",m->hold_current_ma);cJSON_AddNumberToObject(o,"supply_voltage_mv",m->supply_voltage_mv);
    cJSON *a=cJSON_AddArrayToObject(o,"axes");for(unsigned i=0;i<3;i++){
        const P4AxisSettings *s=&m->axis[i];cJSON *v=cJSON_CreateObject();cJSON_AddItemToArray(a,v);
#define AX(f) cJSON_AddNumberToObject(v,#f,s->f)
        AX(counts_per_mm);AX(max_speed);AX(acceleration);AX(deceleration);AX(acceleration_cap);AX(deceleration_cap);AX(min_mm);AX(max_mm);AX(home_mm);AX(kv);AX(path_kv);AX(path_deadband);AX(path_tolerance);
#undef AX
    }
    cJSON *p=cJSON_AddArrayToObject(o,"positions");for(unsigned i=0;i<6;i++){cJSON *v=cJSON_CreateObject();cJSON_AddItemToArray(p,v);cJSON_AddBoolToObject(v,"present",m->position[i].present);cJSON_AddItemToObject(v,"requested_mm",numbers3(m->position[i].requested_mm));cJSON_AddItemToObject(v,"count",counts3(m->position[i].count));}
    cJSON *w=cJSON_AddObjectToObject(o,"workspace");cJSON_AddBoolToObject(w,"limits_enabled",m->workspace.limits_enabled);cJSON_AddBoolToObject(w,"z_guard",m->workspace.z_guard);
    cJSON_AddItemToObject(w,"selected",bytes_json(m->workspace.selected,3));cJSON_AddItemToObject(w,"min_slot",bytes_json(m->workspace.min_slot,3));cJSON_AddItemToObject(w,"max_slot",bytes_json(m->workspace.max_slot,3));
    cJSON_AddItemToObject(w,"offset_count",counts3(m->workspace.offset_count));cJSON_AddItemToObject(w,"min_count",counts3(m->workspace.min_count));cJSON_AddItemToObject(w,"max_count",counts3(m->workspace.max_count));
    if(ini){char *text=malloc(P4_SETTINGS_MAX_BYTES+1);PipNcDiagnostic error={0};if(text&&p4_machine_settings_serialize(m,text,P4_SETTINGS_MAX_BYTES+1,&error))cJSON_AddStringToObject(o,"ini",text);free(text);}
    return o;
}
static bool keys(const cJSON *j,const char *allowed){
    if(!cJSON_IsObject(j))return false;
    for(const cJSON *a=j->child;a;a=a->next){if(!a->string)return false;bool found=false;const char *p=allowed;size_t n=strlen(a->string);
        while(*p){const char *e=strchr(p,',');size_t length=e?(size_t)(e-p):strlen(p);if(length==n&&!memcmp(p,a->string,n)){found=true;break;}if(!e)break;p=e+1;}
        if(!found)return false;
        for(const cJSON *b=a->next;b;b=b->next)if(b->string&&!strcmp(a->string,b->string))return false;
    }return true;
}
static const cJSON *field(const cJSON *j,const char *key){return cJSON_GetObjectItemCaseSensitive(j,key);}
static const char *string_field(const cJSON *j,const char *key,size_t max){const cJSON *v=field(j,key);return cJSON_IsString(v)&&v->valuestring&&strlen(v->valuestring)<=max?v->valuestring:NULL;}
static bool number_field(const cJSON *j,const char *key,double lo,double hi,double *out){const cJSON *v=field(j,key);if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<lo||v->valuedouble>hi)return false;*out=v->valuedouble;return true;}
static bool uint_field(const cJSON *j,const char *key,uint64_t max,uint64_t *out){double v;if(!number_field(j,key,0,(double)max,&v)||floor(v)!=v)return false;*out=(uint64_t)v;return true;}
static bool bool_field(const cJSON *j,const char *key,bool *out){const cJSON *v=field(j,key);if(!cJSON_IsBool(v))return false;*out=cJSON_IsTrue(v);return true;}
static bool owner_field(const cJSON *j,const char **token){*token=string_field(j,"token",32);if(!*token||strlen(*token)!=32)return false;for(unsigned i=0;i<32;i++)if(!strchr("0123456789abcdef",(*token)[i]))return false;return true;}
static bool epoch_field(const cJSON *j,P4RuntimeSnapshot *s){uint64_t epoch;p4_runtime_snapshot(s);return uint_field(j,"epoch",UINT64_C(9007199254740991),&epoch)&&epoch==s->controller_epoch&&s->control.epoch==s->controller_epoch;}
static bool read_body(httpd_req_t *req,size_t maximum,char **out,PipNcDiagnostic *error){
    *out=NULL;if(httpd_req_get_hdr_value_len(req,"Transfer-Encoding")||!req->content_len||req->content_len>maximum){pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_22000);return false;}
    char *text=malloc(req->content_len+1);if(!text){pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_22001);return false;}size_t have=0;unsigned timeout=0;int64_t began=esp_timer_get_time();
    while(have<req->content_len){if(esp_timer_get_time()-began>INT64_C(30000000))break;int n=httpd_req_recv(req,text+have,req->content_len-have);
        if(n==HTTPD_SOCK_ERR_TIMEOUT&&++timeout<3)continue;
        if(n<=0||(size_t)n>req->content_len-have)break;
        have+=(size_t)n;timeout=0;}
    if(have!=req->content_len||memchr(text,0,have)){free(text);pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_22002);return false;}
    text[have]=0;*out=text;return true;
}
/* cJSON deliberately accepts a few non-JSON number forms. Validate token
 * grammar separately before its recursive parser, without touching strings. */
static bool json_number_grammar(const char *text){
    const unsigned char *p=(const unsigned char *)text;bool quoted=false,escaped=false;
    while(*p){
        if(quoted){if(escaped)escaped=false;else if(*p=='\\')escaped=true;else if(*p=='"')quoted=false;p++;continue;}
        if(*p=='"'){quoted=true;p++;continue;}
        if(*p!='-'&&(*p<'0'||*p>'9')){p++;continue;}
        if(*p=='-')p++;
        if(*p=='0'){p++;if(*p>='0'&&*p<='9')return false;}
        else if(*p>='1'&&*p<='9'){do{p++;}while(*p>='0'&&*p<='9');}
        else return false;
        if(*p=='.'){p++;if(*p<'0'||*p>'9')return false;do{p++;}while(*p>='0'&&*p<='9');}
        if(*p=='e'||*p=='E'){p++;if(*p=='+'||*p=='-')p++;if(*p<'0'||*p>'9')return false;do{p++;}while(*p>='0'&&*p<='9');}
        if(*p&&*p!=','&&*p!=']'&&*p!='}'&&*p!=' '&&*p!='\t'&&*p!='\r'&&*p!='\n')return false;
    }return !quoted;
}
static cJSON *read_json(httpd_req_t *req,size_t maximum,PipNcDiagnostic *error){
    char *text;if(!read_body(req,maximum,&text,error))return NULL;
    /* cJSON strings are C strings; reject escaped NUL before it can truncate a
     * credential/source. This intentionally also rejects literal \\u0000 text. */
    if(!json_number_grammar(text)){free(text);pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_JSON_NUMBER);return NULL;}
    if(strstr(text,"\\u0000")){free(text);pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_22003);return NULL;}
    unsigned depth=0;bool quoted=false,escaped=false,valid=true;
    for(const unsigned char *p=(const unsigned char *)text;*p;p++){
        if(quoted){if(escaped)escaped=false;else if(*p=='\\')escaped=true;else if(*p=='"')quoted=false;}
        else if(*p=='"')quoted=true;else if(*p=='{'||*p=='['){if(++depth>12){valid=false;break;}}else if(*p=='}'||*p==']'){if(!depth){valid=false;break;}depth--;}
    }
    if(!valid||depth||quoted){free(text);pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_22004);return NULL;}
    const char *end=NULL;cJSON *j=cJSON_ParseWithLengthOpts(text,req->content_len+1,&end,true);free(text);
    if(!cJSON_IsObject(j)){cJSON_Delete(j);pipnc_diagnostic_fail(error,PIPNC_DIAG_WEB_22005);return NULL;}return j;
}
static esp_err_t accepted(httpd_req_t *req){cJSON *j=cJSON_CreateObject();cJSON_AddBoolToObject(j,"ok",true);return json_response(req,"202 Accepted",j);}
static cJSON *commit_response_prepare(void){
    cJSON *out=cJSON_CreateObject();
    if(!out||!p4_message_put(out,"ok",cJSON_CreateTrue())||!p4_message_put(out,"commit",p4_storage_commit_json_prepare())){cJSON_Delete(out);return NULL;}
    return out;
}
static int axis_field(const cJSON *j){const char *a=string_field(j,"axis",1);return a&&strlen(a)==1&&strchr("XYZ",*a)?(int)(strchr("XYZ",*a)-"XYZ"):-1;}
static bool parse_control(const cJSON *j,P4RuntimeSnapshot *s,P4ControlRequest *r){
    const char *mode=string_field(j,"mode",16);P4MachineSettings m;if(!mode||!epoch_field(j,s)||!p4_runtime_machine(&m)||!m.motion_config_valid)return false;
    memset(r,0,sizeof(*r));r->epoch=s->controller_epoch;r->axis=-1;r->acceleration=100.;r->deceleration=100.;
    uint64_t value=0;double d=0;
    if(!strcmp(mode,"home")){r->mode=P4_CONTROL_HOME;return keys(j,"token,sequence,epoch,mode");}
    if(!strcmp(mode,"hold")||!strcmp(mode,"aux")){
        if(!keys(j,"token,sequence,epoch,mode,aux_mask"))return false;
        r->mode=!strcmp(mode,"hold")?P4_CONTROL_HOLD:P4_CONTROL_AUX;
        if(field(j,"aux_mask")&&!uint_field(j,"aux_mask",3,&value))return false;
        r->aux_mask=(uint8_t)value;return true;
    }
    if(!strcmp(mode,"program")){r->mode=P4_CONTROL_PROGRAM;return keys(j,"token,sequence,epoch,mode,id,pause")&&uint_field(j,"id",UINT64_C(9007199254740991),&r->id)&&r->id&&r->id==s->program_id&&bool_field(j,"pause",&r->pause);}
    if(!strcmp(mode,"ack")){r->mode=P4_CONTROL_EVENT_ACK;if(!keys(j,"token,sequence,epoch,mode,id,event_index,event_nonce")||!uint_field(j,"id",UINT64_C(9007199254740991),&r->id)||r->id!=s->program_id||!uint_field(j,"event_index",8191,&value)||!uint_field(j,"event_nonce",UINT64_C(9007199254740991),&r->event_nonce))return false;r->event_index=(unsigned)value;return r->event_nonce!=0&&s->control.program_active&&s->control.program_phase==P4_PHASE_M0&&r->event_index==s->control.event_index&&r->event_nonce==s->control.event_nonce;}
    r->axis=axis_field(j);if(r->axis<0)return false;const P4AxisSettings *a=&m.axis[r->axis];r->acceleration=a->acceleration;r->deceleration=a->deceleration;
    if(field(j,"acceleration")&&(!number_field(j,"acceleration",.000001,a->acceleration_cap,&r->acceleration)))return false;
    if(field(j,"deceleration")&&(!number_field(j,"deceleration",.000001,a->deceleration_cap,&r->deceleration)))return false;
    if(field(j,"aux_mask")&&!uint_field(j,"aux_mask",3,&value))return false;
    r->aux_mask=(uint8_t)value;
    if(!strcmp(mode,"jog")){r->mode=P4_CONTROL_VELOCITY;return keys(j,"token,sequence,epoch,mode,id,axis,velocity_mm_s,acceleration,deceleration,aux_mask")&&(!field(j,"id")||uint_field(j,"id",UINT64_C(9007199254740991),&r->id))&&number_field(j,"velocity_mm_s",-a->max_speed,a->max_speed,&r->velocity_mm_s);}
    if(!strcmp(mode,"absolute")){
        r->mode=P4_CONTROL_ABSOLUTE;if(!keys(j,"token,sequence,epoch,mode,axis,target_count,speed_mm_s,acceleration,deceleration,aux_mask")||!number_field(j,"target_count",-281474976710656.,281474976710656.,&d)||floor(d)!=d||!number_field(j,"speed_mm_s",.1,a->max_speed,&r->speed_mm_s))return false;
        r->target_count=(int64_t)d;return r->target_count>=m.axis[r->axis].min_count&&r->target_count<=m.axis[r->axis].max_count;
    }
    return false;
}
static esp_err_t short_api(httpd_req_t *req){
    if(!authenticated(req))return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22015));
    if(strchr(req->uri,'?'))return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22016));
    PipNcDiagnostic error={0};cJSON *j=read_json(req,2048,&error);if(!j)return error_response(req,"400 Bad Request",error);
    bool ok=false;P4RuntimeSnapshot s;const char *token=NULL;uint64_t seq=0;
    if(!strcmp(req->uri,"/api/owner")){
        const char *name=string_field(j,"name",47);char next[33];
        if(keys(j,"name")&&name&&*name&&p4_runtime_acquire(name,next,&error)){cJSON *out=cJSON_CreateObject();p4_runtime_snapshot(&s);cJSON_AddBoolToObject(out,"ok",true);cJSON_AddStringToObject(out,"token",next);add_u64(out,"epoch",s.controller_epoch);cJSON_Delete(j);return json_response(req,"200 OK",out);}
    }else if(owner_field(j,&token)&&epoch_field(j,&s)){
        if(!strcmp(req->uri,"/api/owner-release")){if(keys(j,"token,epoch")){p4_runtime_release(token);ok=true;}}
        else if(uint_field(j,"sequence",UINT64_C(9007199254740991),&seq)&&seq){
            if(!strcmp(req->uri,"/api/renew")&&keys(j,"token,sequence,epoch"))ok=p4_runtime_control(token,seq,NULL,true,false,&error);
            else if(!strcmp(req->uri,"/api/release")&&keys(j,"token,sequence,epoch"))ok=p4_runtime_control(token,seq,NULL,false,true,&error);
            else if(!strcmp(req->uri,"/api/control")){P4ControlRequest choice;if(parse_control(j,&s,&choice))ok=p4_runtime_control(token,seq,&choice,false,false,&error);}
        }
    }
    cJSON_Delete(j);return ok?accepted(req):error_response(req,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_WEB_22007));
}
static bool query_name(httpd_req_t *req,char out[P4_FILES_NAME_MAX+1]){
    char query[3*P4_FILES_NAME_MAX+16];if(httpd_req_get_url_query_str(req,query,sizeof(query))!=ESP_OK||strncmp(query,"name=",5)||strchr(query,'&'))return false;
    const char *p=query+5;size_t n=0;while(*p&&n<P4_FILES_NAME_MAX){unsigned char ch=(unsigned char)*p++;
        if(ch=='%'){unsigned hi,lo;if(!p[0]||!p[1])return false;char a=*p++,b=*p++;if(a>='0'&&a<='9')hi=(unsigned)(a-'0');else if(a>='a'&&a<='f')hi=(unsigned)(a-'a'+10);else if(a>='A'&&a<='F')hi=(unsigned)(a-'A'+10);else return false;if(b>='0'&&b<='9')lo=(unsigned)(b-'0');else if(b>='a'&&b<='f')lo=(unsigned)(b-'a'+10);else if(b>='A'&&b<='F')lo=(unsigned)(b-'A'+10);else return false;ch=(unsigned char)(16*hi+lo);}
        else if(ch=='+')ch=' ';
        if(!ch)return false;
        out[n++]=(char)ch;
    }out[n]=0;return !*p&&n;
}
static esp_err_t workspace_apply(httpd_req_t *req,const cJSON *j){
    PipNcDiagnostic error={0};P4RuntimeSnapshot s;P4MachineSettings m;const char *token=NULL,*action=string_field(j,"action",16);uint64_t slot=0;
    if(!owner_field(j,&token)||!epoch_field(j,&s)||!action||!p4_runtime_machine(&m)||!m.motion_config_valid)goto bad;
    m.workspace.present=true;m.workspace.present_keys=(UINT32_C(1)<<11)-1;
    if(!strcmp(action,"select")){
        if(!keys(j,"token,epoch,action,slot,axis")||!uint_field(j,"slot",6,&slot))goto bad;
        int axis=axis_field(j);if(field(j,"axis")&&axis<0)goto bad;
        for(unsigned i=0;i<3;i++)if(axis<0||axis==(int)i)m.workspace.selected[i]=(uint8_t)slot;
    }else if(!strcmp(action,"capture")){
        if(!keys(j,"token,epoch,action,slot")||!uint_field(j,"slot",6,&slot)||!slot||s.control.reference_mask!=7||!s.control.sample_us||(uint64_t)esp_timer_get_time()<s.control.sample_us||(uint64_t)esp_timer_get_time()-s.control.sample_us>10000)goto bad;
        P4PositionSettings *p=&m.position[slot-1];p->present=true;p->present_keys=7;
        for(unsigned i=0;i<3;i++){p->count[i]=s.control.position_count[i];p->requested_mm[i]=(double)p->count[i]/m.axis[i].counts_per_mm;}
    }else if(!strcmp(action,"limit")){
        const char *side=string_field(j,"side",3);int axis=axis_field(j);if(!keys(j,"token,epoch,action,slot,axis,side")||!uint_field(j,"slot",6,&slot)||axis<0||!side)goto bad;
        if(!strcmp(side,"min"))m.workspace.min_slot[axis]=(uint8_t)slot;else if(!strcmp(side,"max"))m.workspace.max_slot[axis]=(uint8_t)slot;else goto bad;
    }else if(!strcmp(action,"flags")){
        if(!keys(j,"token,epoch,action,limits_enabled,z_guard")||!bool_field(j,"limits_enabled",&m.workspace.limits_enabled)||!bool_field(j,"z_guard",&m.workspace.z_guard))goto bad;
    }else goto bad;
    if(!p4_machine_settings_rederive(&m,&error)||!p4_runtime_save_workspace(token,&m,&error))goto bad;
    return accepted(req);
bad:return error_response(req,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_WEB_22008));
}
/* The immutable cached document and these labels are copied together under
 * the runtime program lock. Never parse/duplicate its large preview tree here.
 * The async worker retains ownership of req until this function returns. */
static esp_err_t program_response(httpd_req_t *req){
    P4RuntimeSnapshot bound;
    char *document=p4_runtime_program_document_bound(&bound);
    if(!document||document[0]!='{'||!bound.program_id||
       !memchr(bound.program_key,0,sizeof(bound.program_key))||!bound.program_key[0]||
       !memchr(bound.program_name,0,sizeof(bound.program_name))){
        free(document);
        return error_response(req,"409 Conflict",pipnc_diagnostic(PIPNC_DIAG_WEB_22017));
    }
    cJSON *header=cJSON_CreateObject();
    bool valid=header&&cJSON_AddBoolToObject(header,"ok",true)&&
        cJSON_AddStringToObject(header,"name",bound.program_name)&&
        cJSON_AddStringToObject(header,"key",bound.program_key);
    if(valid){
        add_u64(header,"id",bound.program_id);
        valid=cJSON_GetObjectItemCaseSensitive(header,"id")!=NULL;
    }
    cJSON *offset=valid?cJSON_AddArrayToObject(header,"offset_count"):NULL;
    valid=valid&&offset;
    for(unsigned i=0;valid&&i<3;i++){
        cJSON *number=cJSON_CreateNumber((double)bound.program_offset_count[i]);
        if(!number||!cJSON_AddItemToArray(offset,number)){cJSON_Delete(number);valid=false;}
    }
    char *prefix=valid?cJSON_PrintUnformatted(header):NULL;
    cJSON_Delete(header);
    if(!prefix){
        free(document);
        return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22018));
    }
    const size_t length=strlen(prefix);
    if(length<2||prefix[length-1]!='}'){
        cJSON_free(prefix);free(document);
        return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22019));
    }
    response_headers(req);
    esp_err_t result=httpd_resp_set_status(req,"200 OK");
    if(result==ESP_OK)result=httpd_resp_set_type(req,"application/json");
    if(result==ESP_OK)result=httpd_resp_send_chunk(req,prefix,(ssize_t)(length-1));
    if(result==ESP_OK)result=httpd_resp_send_chunk(req,",\"document\":",12);
    const char *part=document;
    while(result==ESP_OK&&*part){
        size_t count=0;while(count<4096&&part[count])count++;
        result=httpd_resp_send_chunk(req,part,(ssize_t)count);part+=count;
    }
    if(result==ESP_OK)result=httpd_resp_send_chunk(req,"}",1);
    if(result==ESP_OK)result=httpd_resp_send_chunk(req,NULL,0);
    cJSON_free(prefix);free(document);
    /* An incomplete chunked body cannot be replaced by a second response. */
    if(result!=ESP_OK)httpd_sess_trigger_close(req->handle,httpd_req_to_sockfd(req));
    return result;
}
static esp_err_t network_api(httpd_req_t *req){
    if(!authenticated(req))
        return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22015));

    PipNcDiagnostic error={0};
    if(req->method==HTTP_GET){
        P4NetworkView view;
        if(!p4_runtime_files_begin(false,&error))return error_response(req,"409 Conflict",error);
        bool available=p4_file_service_network_view(&view);
        p4_runtime_files_end(false);
        if(!available)return error_response(req,"409 Conflict",pipnc_diagnostic(PIPNC_DIAG_STORAGE_NETWORK_UNAVAILABLE));
        cJSON *out=p4_network_json_view(&view);
        if(!out||!cJSON_AddBoolToObject(out,"ok",true)){
            cJSON_Delete(out);
            return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22022));
        }
        return json_response(req,"200 OK",out);
    }

    cJSON *data=read_json(req,2048,&error);
    if(!data)return error_response(req,"400 Bad Request",error);
    P4NetworkEdit edit;
    if(!keys(data,"hostname,mode,ssid,password,revision")||!p4_network_json_edit(data,&edit)){
        cJSON_Delete(data);
        return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22005));
    }
    cJSON *out=commit_response_prepare();
    if(!out){cJSON_Delete(data);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22022));}
    /* Independent persistence. No CORE reservation or live network restart. */
    bool locked=p4_runtime_files_begin(false,&error);
    P4StorageCommit commit={0};
    bool saved=locked&&p4_file_service_save_network(edit.revision,edit.mode,edit.ssid,edit.hostname,edit.password,&commit,&error);
    if(locked)p4_runtime_files_end(false);
    cJSON_Delete(data);
    if(!saved){cJSON_Delete(out);return error_response(req,"409 Conflict",error);}
    p4_storage_commit_json_finish(cJSON_GetObjectItemCaseSensitive(out,"commit"),&commit);
    return json_response(req,"200 OK",out);
}

static void restart_task(void *arg);
static esp_err_t network_restart(httpd_req_t *req){
    if(!authenticated(req))
        return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22015));
    if(req->content_len||httpd_req_get_hdr_value_len(req,"Transfer-Encoding"))
        return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22016));
    PipNcDiagnostic error={0};
    if(!p4_runtime_files_begin(false,&error))return error_response(req,"409 Conflict",error);
    P4NetworkView view;
    bool pending=p4_file_service_network_view(&view)&&view.restart_required;
    p4_runtime_files_end(false);
    if(!pending)return error_response(req,"409 Conflict",pipnc_diagnostic(PIPNC_DIAG_STORAGE_NETWORK_UNAVAILABLE));
    if(!p4_runtime_begin_update(false))
        return error_response(req,"409 Conflict",pipnc_diagnostic(PIPNC_DIAG_WEB_22028));
    TaskHandle_t reboot=NULL;
    if(xTaskCreatePinnedToCore(restart_task,"p4_net_reboot",2048,NULL,3,&reboot,0)!=pdPASS){
        p4_runtime_end_update();
        return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22044));
    }
    esp_err_t result=accepted(req);
    xTaskNotifyGive(reboot);
    return result;
}

static esp_err_t long_api(httpd_req_t *req){
    if(!strcmp(req->uri,"/api/network"))return network_api(req);
    if(req->method==HTTP_POST&&!strcmp(req->uri,"/api/network/restart"))return network_restart(req);
    if(req->method==HTTP_POST&&!strcmp(req->uri,"/api/ui-request"))return p4_ui_rpc(req);
    PipNcDiagnostic error={0};const bool post=req->method==HTTP_POST;const char *path=req->uri;bool ok=false;P4RuntimeSnapshot s;
    if(post&&!authenticated(req))return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22015));
    if(!post){
        if(!strcmp(path,"/api/hosted-tasks"))return json_response(req,"200 OK",hosted_cpu0_json(true));
        if(!strcmp(path,"/api/machine-storage")){
            P4StorageMachineStatus disk;
            if(!p4_runtime_files_begin(false,&error))return error_response(req,"409 Conflict",error);
            bool inspected=p4_storage_machine_status(&disk,&error);p4_runtime_files_end(false);
            if(!inspected)return error_response(req,"409 Conflict",error);
            cJSON *out=cJSON_CreateObject();cJSON_AddBoolToObject(out,"ok",true);
            cJSON_AddBoolToObject(out,"selected_sd",disk.selected_sd);cJSON_AddBoolToObject(out,"recovery_required",disk.recovery_required);
            cJSON_AddBoolToObject(out,"can_keep_current",disk.can_keep_current);cJSON_AddBoolToObject(out,"can_restore_backup",disk.can_restore_backup);
            const P4MachineFileStatus *files[3]={&disk.ini,&disk.tmp,&disk.bak};const char *names[3]={"ini","tmp","bak"};
            for(unsigned i=0;i<3;i++){
                const P4MachineFileStatus *f=files[i];cJSON *v=cJSON_AddObjectToObject(out,names[i]);
                cJSON_AddBoolToObject(v,"exists",f->exists);cJSON_AddBoolToObject(v,"regular",f->regular);cJSON_AddBoolToObject(v,"read_ok",f->read_ok);cJSON_AddBoolToObject(v,"valid",f->valid);
                add_u64(v,"size_bytes",f->size_bytes);cJSON_AddNumberToObject(v,"stat_result",f->stat_result);cJSON_AddNumberToObject(v,"stat_errno",f->stat_errno);cJSON_AddNumberToObject(v,"io_errno",f->io_errno);if(!p4_message_put(v,"error",p4_diagnostic_json(f->error))){cJSON_Delete(out);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22001));}
            }
            return json_response(req,"200 OK",out);
        }
        if(!strcmp(path,"/api/program"))return program_response(req);
        if(!strcmp(path,"/api/machine")){
            P4MachineSettings m;
            if(!p4_runtime_files_begin(false,&error))return error_response(req,"409 Conflict",error);
            (void)p4_file_service_machine_snapshot(&m);
            p4_runtime_files_end(false);
            cJSON *out=machine_json(&m,true);cJSON_AddBoolToObject(out,"ok",true);return json_response(req,"200 OK",out);
        }
        bool read=!strncmp(path,"/api/files/read?",16);char name[P4_FILES_NAME_MAX+1];if(read&&!query_name(req,name))return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22020));
        if(strcmp(path,"/api/files/list")&&strcmp(path,"/api/tools")&&!read)return error_response(req,"404 Not Found",pipnc_diagnostic(PIPNC_DIAG_WEB_22021));
        if(!p4_runtime_files_begin(false,&error))return error_response(req,"409 Conflict",error);
        cJSON *out=NULL;
        if(read){char *text=NULL;size_t length=0;ok=p4_files_gcode_read(name,&text,&length,&error);if(ok){out=cJSON_CreateObject();cJSON_AddStringToObject(out,"name",name);cJSON_AddStringToObject(out,"source",text);}free(text);}
        else if(!strcmp(path,"/api/files/list")){cJSON *list=NULL;ok=p4_files_gcode_list(&list,&error);if(ok){out=cJSON_CreateObject();cJSON_AddItemToObject(out,"files",list);}}
        else ok=p4_files_tools_snapshot(&out,&error);
        p4_runtime_files_end(false);if(!ok)return error_response(req,"409 Conflict",error);cJSON_AddBoolToObject(out,"ok",true);return json_response(req,"200 OK",out);
    }
    if(strchr(path,'?'))return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22016));
    if(!strcmp(path,"/api/machine")){
        char *text=NULL;if(!read_body(req,P4_SETTINGS_MAX_BYTES,&text,&error))return error_response(req,"400 Bad Request",error);
        cJSON *out=commit_response_prepare();if(!out){free(text);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22022));}
        P4StorageCommit commit={0};ok=p4_runtime_save_machine_result(text,req->content_len,&commit,&error);free(text);
        if(!ok){cJSON_Delete(out);return error_response(req,"409 Conflict",error);}
        p4_storage_commit_json_finish(cJSON_GetObjectItemCaseSensitive(out,"commit"),&commit);return json_response(req,"202 Accepted",out);
    }
    size_t maximum=!strcmp(path,"/api/program")||!strcmp(path,"/api/files/write")?P4_FILES_SOURCE_MAX*2+2048:!strcmp(path,"/api/tools")?P4_FILES_TOOLS_MAX*2+2048:2048;
    cJSON *j=read_json(req,maximum,&error);if(!j)return error_response(req,"400 Bad Request",error);
    if(!strcmp(path,"/api/machine-recover")){
        bool restore;ok=keys(j,"restore_backup")&&bool_field(j,"restore_backup",&restore)&&p4_runtime_recover_machine(restore,&error);
        cJSON_Delete(j);return ok?accepted(req):error_response(req,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_WEB_22009));
    }
    if(!strcmp(path,"/api/workspace")){esp_err_t result=workspace_apply(req,j);cJSON_Delete(j);return result;}
    const char *token=NULL;
    if(!strcmp(path,"/api/program")||!strcmp(path,"/api/override")||!strcmp(path,"/api/program-clear")){
        if(owner_field(j,&token)&&epoch_field(j,&s)){
            if(!strcmp(path,"/api/program")){const char *source=string_field(j,"source",P4_FILES_SOURCE_MAX),*name=string_field(j,"name",95);double percent;
                if(keys(j,"token,epoch,name,source,override_percent")&&source&&name&&number_field(j,"override_percent",1,100,&percent))ok=p4_runtime_prepare_program(token,source,name,percent,&error);
            }else if(!strcmp(path,"/api/override")){uint64_t id;double percent;if(keys(j,"token,epoch,id,percent")&&uint_field(j,"id",UINT64_C(9007199254740991),&id)&&number_field(j,"percent",1,100,&percent))ok=p4_runtime_override(token,s.controller_epoch,id,percent,&error);}
            else if(keys(j,"token,epoch"))ok=p4_runtime_clear_program(token,&error);
        }
        cJSON_Delete(j);return ok?accepted(req):error_response(req,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_WEB_22010));
    }
    if(strcmp(path,"/api/files/write")&&strcmp(path,"/api/files/delete")&&strcmp(path,"/api/files/recover")&&strcmp(path,"/api/tools")&&strcmp(path,"/api/tools/recover")){cJSON_Delete(j);return error_response(req,"404 Not Found",pipnc_diagnostic(PIPNC_DIAG_WEB_22023));}
    if(!p4_runtime_files_begin(true,&error)){cJSON_Delete(j);return error_response(req,"409 Conflict",error);}cJSON *out=NULL,*receipt=commit_response_prepare();P4StorageCommit commit={0};
    if(!receipt){p4_runtime_files_end(true);cJSON_Delete(j);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22022));}
    if(!strcmp(path,"/api/files/write")){const char *name=string_field(j,"name",P4_FILES_NAME_MAX),*source=string_field(j,"source",P4_FILES_SOURCE_MAX);if(keys(j,"name,source")&&name&&source)ok=p4_files_gcode_write_result(name,source,strlen(source),&commit,&error);}
    else if(!strcmp(path,"/api/files/delete")){const char *name=string_field(j,"name",P4_FILES_NAME_MAX);if(keys(j,"name")&&name)ok=p4_files_gcode_delete_result(name,&commit,&error);}
    else if(!strcmp(path,"/api/files/recover")){const char *name=string_field(j,"name",P4_FILES_NAME_MAX);bool restore;if(keys(j,"name,restore_backup")&&name&&bool_field(j,"restore_backup",&restore))ok=p4_files_gcode_recover(name,restore,&error);}
    else if(!strcmp(path,"/api/tools")){const char *revision=string_field(j,"revision",64);if(keys(j,"tools,selected_tool,revision")&&revision)ok=p4_files_tools_save(field(j,"tools"),field(j,"selected_tool"),revision,&out,&commit,&error);}
    else if(!strcmp(path,"/api/tools/recover")){bool restore;if(keys(j,"restore_backup")&&bool_field(j,"restore_backup",&restore))ok=p4_files_tools_restore(restore,&error);}
    p4_runtime_files_end(true);cJSON_Delete(j);if(!ok){cJSON_Delete(out);cJSON_Delete(receipt);return error_response(req,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_WEB_22011));}
    if(!strcmp(path,"/api/files/recover")||!strcmp(path,"/api/tools/recover"))cJSON_DeleteItemFromObjectCaseSensitive(receipt,"commit");
    else p4_storage_commit_json_finish(cJSON_GetObjectItemCaseSensitive(receipt,"commit"),&commit);
    if(out){
        cJSON_AddItemToObjectCS(out,"ok",cJSON_DetachItemFromObjectCaseSensitive(receipt,"ok"));
        cJSON_AddItemToObjectCS(out,"commit",cJSON_DetachItemFromObjectCaseSensitive(receipt,"commit"));cJSON_Delete(receipt);return json_response(req,"200 OK",out);
    }
    return json_response(req,"202 Accepted",receipt);
}

static bool hex_digest(const char *text,unsigned char digest[32]) {
    if(strlen(text)!=64)return false;
    for(unsigned i=0;i<32;i++){
        unsigned value=0;
        for(unsigned j=0;j<2;j++){
            unsigned char c=(unsigned char)text[2*i+j];unsigned nibble;
            if(c>='0'&&c<='9')nibble=c-'0';else if(c>='a'&&c<='f')nibble=c-'a'+10;else if(c>='A'&&c<='F')nibble=c-'A'+10;else return false;
            value=value*16+nibble;
        }
        digest[i]=(unsigned char)value;
    }
    return true;
}
static void restart_task(void *arg) {
    (void)arg;ulTaskNotifyTake(pdTRUE,portMAX_DELAY);vTaskDelay(pdMS_TO_TICKS(2000));esp_restart();
}
static esp_err_t update_handler(httpd_req_t *req) {
    if(!authenticated(req)){httpd_resp_set_hdr(req,"WWW-Authenticate","Bearer");return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22012));}
    char sha_header[65];unsigned char expected[32],actual[32];
    if(strchr(req->uri,'?')||httpd_req_get_hdr_value_len(req,"Transfer-Encoding")||
       httpd_req_get_hdr_value_len(req,"X-SHA256")!=64||httpd_req_get_hdr_value_str(req,"X-SHA256",sha_header,sizeof(sha_header))!=ESP_OK||!hex_digest(sha_header,expected))
        return error_response(req,"400 Bad Request",pipnc_diagnostic(PIPNC_DIAG_WEB_22024));
    const esp_partition_t *slot=esp_ota_get_next_update_partition(NULL),*running=esp_ota_get_running_partition();
    if(!slot||!running||slot->type!=ESP_PARTITION_TYPE_APP||slot->subtype<ESP_PARTITION_SUBTYPE_APP_OTA_MIN||
       slot->subtype>=ESP_PARTITION_SUBTYPE_APP_OTA_MAX||slot->address==running->address||!req->content_len||req->content_len>slot->size)
        return error_response(req,"413 Payload Too Large",pipnc_diagnostic(PIPNC_DIAG_WEB_22025));
    if(!p4_runtime_begin_update(true))return error_response(req,"409 Conflict",pipnc_diagnostic(PIPNC_DIAG_WEB_22026));
    esp_ota_handle_t handle=0;bool opened=false;TaskHandle_t reboot=NULL;PipNcDiagnostic reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22030);
    mbedtls_sha256_context sha;mbedtls_sha256_init(&sha);
    int64_t began=esp_timer_get_time();
    if(mbedtls_sha256_starts(&sha,0)!=0){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22035);goto fail;}
    esp_err_t err=esp_ota_begin(slot,req->content_len,&handle);
    if(err!=ESP_OK){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22031);reason.payload=PIPNC_PAYLOAD_IO;reason.fields|=PIPNC_DIAG_HAS_RESULT;reason.data.io.result=err;goto fail;}
    opened=true;size_t received=0;unsigned timeouts=0;unsigned char buffer[4096];
    while(received<req->content_len){
        if(esp_timer_get_time()-began>OTA_DEADLINE_US){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22036);goto fail;}
        size_t left=req->content_len-received,take=left<sizeof(buffer)?left:sizeof(buffer);
        int n=httpd_req_recv(req,(char *)buffer,take);
        if(n==HTTPD_SOCK_ERR_TIMEOUT){if(++timeouts<3)continue;reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22037);goto fail;}
        if(n<=0||(size_t)n>take){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22038);goto fail;}
        timeouts=0;
        if(esp_timer_get_time()-began>OTA_DEADLINE_US){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22039);goto fail;}
        if(esp_ota_write(handle,buffer,(size_t)n)!=ESP_OK||mbedtls_sha256_update(&sha,buffer,(size_t)n)!=0){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22040);goto fail;}
        received+=(size_t)n;
    }
    if(esp_timer_get_time()-began>OTA_DEADLINE_US||mbedtls_sha256_finish(&sha,actual)!=0){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22041);goto fail;}
    unsigned difference=0;for(unsigned i=0;i<32;i++)difference|=expected[i]^actual[i];
    if(difference){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22042);goto fail;}
    esp_app_desc_t app;
    if(esp_ota_get_partition_description(slot,&app)!=ESP_OK||!memchr(app.project_name,0,sizeof(app.project_name))||strcmp(app.project_name,P4_PROJECT)){
        reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22034);goto fail;
    }
    err=esp_ota_end(handle);opened=false; /* handle is consumed even on validation failure */
    if(err!=ESP_OK){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22032);reason.payload=PIPNC_PAYLOAD_IO;reason.fields|=PIPNC_DIAG_HAS_RESULT;reason.data.io.result=err;goto fail;}
    if(esp_timer_get_time()-began>OTA_DEADLINE_US){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22043);goto fail;}
    if(xTaskCreatePinnedToCore(restart_task,"p4_ota_reboot",2048,NULL,3,&reboot,0)!=pdPASS){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22044);goto fail;}
    err=esp_ota_set_boot_partition(slot);
    if(err!=ESP_OK){reason=pipnc_diagnostic(PIPNC_DIAG_WEB_22033);reason.payload=PIPNC_PAYLOAD_IO;reason.fields|=PIPNC_DIAG_HAS_RESULT;reason.data.io.result=err;goto fail;}
    mbedtls_sha256_free(&sha);xTaskNotifyGive(reboot);
    /* Keep UPDATING latched until reboot; never open a master-start window. */
    cJSON *j=cJSON_CreateObject();if(j&&(!cJSON_AddBoolToObject(j,"ok",true)||!p4_message_put(j,"message",p4_diagnostic_json(pipnc_diagnostic(PIPNC_DIAG_WEB_22045))))){cJSON_Delete(j);j=NULL;}
    httpd_resp_set_hdr(req,"Connection","close");return json_response(req,"200 OK",j);
fail:
    if(reboot)vTaskDelete(reboot);
    if(opened)esp_ota_abort(handle);
    mbedtls_sha256_free(&sha);p4_runtime_end_update();return error_response(req,"400 Bad Request",reason);
}
static void web_worker(void *unused){
    (void)unused;httpd_req_t *req;
    for(;;)if(xQueueReceive(web_jobs,&req,portMAX_DELAY)==pdTRUE){
        if(!strcmp(req->uri,"/api/update"))update_handler(req);else long_api(req);
        httpd_req_async_handler_complete(req);atomic_store(&web_busy,false);
    }
}
static esp_err_t async_api(httpd_req_t *req){
    if(req->method==HTTP_POST&&strcmp(req->uri,"/api/ui-request")&&!authenticated(req))return error_response(req,"401 Unauthorized",pipnc_diagnostic(PIPNC_DIAG_WEB_22015));
    if(atomic_exchange(&web_busy,true))return error_response(req,"409 Conflict",pipnc_diagnostic(PIPNC_DIAG_WEB_22027));
    httpd_req_t *copy=NULL;esp_err_t err=httpd_req_async_handler_begin(req,&copy);
    if(err!=ESP_OK){atomic_store(&web_busy,false);return error_response(req,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22028));}
    if(xQueueSend(web_jobs,&copy,0)!=pdTRUE){error_response(copy,"503 Service Unavailable",pipnc_diagnostic(PIPNC_DIAG_WEB_22029));httpd_req_async_handler_complete(copy);atomic_store(&web_busy,false);}
    return ESP_OK;
}
static esp_err_t api_post(httpd_req_t *req){
    if(!strcmp(req->uri,"/api/owner")||!strcmp(req->uri,"/api/control")||!strcmp(req->uri,"/api/renew")||!strcmp(req->uri,"/api/release")||!strcmp(req->uri,"/api/owner-release"))return short_api(req);
    if(!strcmp(req->uri,"/api/start")||!strcmp(req->uri,"/api/stop")||!strcmp(req->uri,"/api/benchmark")||!strcmp(req->uri,"/api/recover")||!strcmp(req->uri,"/api/shadow"))return command_handler(req);
    return async_api(req);
}
static esp_err_t session_open(httpd_handle_t handle,int socket) {
    (void)handle;const int enabled=1;
    /* Status and short acknowledgements must not wait for packet coalescing. */
    return setsockopt(socket,IPPROTO_TCP,TCP_NODELAY,&enabled,sizeof(enabled))==0?ESP_OK:ESP_FAIL;
}
esp_err_t p4_web_start(void) {
    if(server)return ESP_ERR_INVALID_STATE;
    web_jobs=xQueueCreate(1,sizeof(httpd_req_t *));if(!web_jobs)return ESP_ERR_NO_MEM;
    TaskHandle_t worker=NULL;
    if(xTaskCreatePinnedToCore(web_worker,"p4_web_io",32768,NULL,3,&worker,0)!=pdPASS){vQueueDelete(web_jobs);web_jobs=NULL;return ESP_ERR_NO_MEM;}
    httpd_config_t config=HTTPD_DEFAULT_CONFIG();config.core_id=0;config.task_priority=4;config.stack_size=24576;
    /* Four WS clients plus a browser's six asset connections, a bulk request
     * and status must fit without evicting a live controller as an LRU victim. */
    config.max_uri_handlers=8;config.max_open_sockets=12;config.lru_purge_enable=true;config.recv_wait_timeout=1;config.send_wait_timeout=3;config.uri_match_fn=httpd_uri_match_wildcard;
    config.open_fn=session_open;
    esp_err_t err=httpd_start(&server,&config);if(err!=ESP_OK){server=NULL;vTaskDelete(worker);vQueueDelete(web_jobs);web_jobs=NULL;return err;}
    err=p4_ui_assets_start();
    if(err!=ESP_OK){httpd_stop(server);server=NULL;vTaskDelete(worker);vQueueDelete(web_jobs);web_jobs=NULL;return err;}
    const httpd_uri_t routes[]={
        {.uri="/ws*",.method=HTTP_GET,.handler=p4_ui_ws_handler,.is_websocket=true,.ws_pre_handshake_cb=p4_ui_ws_pre_handshake},
        {.uri="/api/status",.method=HTTP_GET,.handler=status_handler},
        {.uri="/api/*",.method=HTTP_GET,.handler=async_api},
        {.uri="/api/*",.method=HTTP_POST,.handler=api_post},
        {.uri="/*",.method=HTTP_GET,.handler=p4_ui_asset_handler}};
    for(unsigned i=0;i<sizeof(routes)/sizeof(routes[0]);i++){
        err=httpd_register_uri_handler(server,&routes[i]);if(err!=ESP_OK){httpd_stop(server);server=NULL;vTaskDelete(worker);vQueueDelete(web_jobs);web_jobs=NULL;return err;}
    }
    err=p4_ui_start(server);
    if(err!=ESP_OK){httpd_stop(server);server=NULL;vTaskDelete(worker);vQueueDelete(web_jobs);web_jobs=NULL;return err;}
    return ESP_OK;
}
