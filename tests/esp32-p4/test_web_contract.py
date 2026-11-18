"""Offline execution of the actual P4 HTTP parser and route dispatch.

Production function bodies are extracted verbatim. The real ESP-IDF cJSON
parser is compiled; HTTP transport and runtime admission are mocked boundaries.
No device, credentials, sockets or hardware operations are used.

python3 tests/esp32-p4/test_web_contract.py -v
python3 tests/esp32-p4/test_web_contract.py --sanitize -v
P4_CJSON_SOURCE may name another local, authoritative cJSON.c checkout.
"""
from pathlib import Path
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
WEB = ROOT / "src/firmware/main/p4_web.c"
SANITIZE = os.environ.get("P4_WEB_SANITIZE") == "1"


def extract(source, name):
    """Copy a complete definition, ignoring braces in C strings/comments."""
    pattern = re.compile(r"(?m)^static [^;\n]*\b" + re.escape(name) + r"\s*\([^;]*?\)\s*\{")
    matches = list(pattern.finditer(source))
    if len(matches) != 1:
        raise ValueError(f"Expected one definition of {name}, found {len(matches)}")
    start, index = matches[0].start(), matches[0].end() - 1
    depth, lexical = 0, "code"
    while index < len(source):
        char, after = source[index], source[index + 1:index + 2]
        if lexical == "code":
            if char == "/" and after in ("/", "*"):
                lexical, index = ("line" if after == "/" else "comment"), index + 1
            elif char in "\"'":
                lexical = char
            elif char == "{":
                depth += 1
            elif char == "}":
                depth -= 1
                if not depth:
                    return source[start:index + 1]
        elif lexical == "line":
            if char == "\n":
                lexical = "code"
        elif lexical == "comment":
            if char == "*" and after == "/":
                lexical, index = "code", index + 1
        elif char == "\\":
            index += 1
        elif char == lexical:
            lexical = "code"
        index += 1
    raise ValueError(f"Unterminated function {name}")


PRELUDE = r'''
#include "p4_runtime.h"
#include "p4_message_json.h"
#include "p4_diagnostic_json.h"
#include "p4_files.h"
#include "p4_ui_diagnostics.h"
#include "p4_hosted_cpu0.h"
#include "cJSON.h"
#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);abort();}}while(0)
#define ESP_OK 0
#define ESP_FAIL -1
#define HTTPD_RESP_USE_STRLEN -1
#define ESP_LOGW(...) ((void)0)
#define HTTP_POST 1
#define HTTP_GET 0
#define HTTPD_SOCK_ERR_TIMEOUT -2
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffU
#define INTERNAL_CAPS 1U
#define PSRAM_CAPS 2U
static unsigned heap_free_calls[2],heap_minimum_calls[2];
static size_t heap_caps_get_free_size(unsigned caps){CHECK(caps==INTERNAL_CAPS||caps==PSRAM_CAPS);unsigned n=caps==PSRAM_CAPS;heap_free_calls[n]++;return n?234567U:123456U;}
static size_t heap_caps_get_minimum_free_size(unsigned caps){CHECK(caps==INTERNAL_CAPS||caps==PSRAM_CAPS);unsigned n=caps==PSRAM_CAPS;heap_minimum_calls[n]++;return n?45678U:12345U;}
/* Any accidental live walk must fail even when its return value is ignored. */
size_t heap_caps_get_largest_free_block(unsigned caps){(void)caps;CHECK(false);return 0;}
void heap_caps_get_info(void *info,unsigned caps){(void)info;(void)caps;CHECK(false);}
typedef int esp_err_t;
typedef void *QueueHandle_t;
typedef struct {
    const char *uri,*body,*auth,*transfer;
    int method;size_t content_len,offset,chunk;
    void *handle;
    bool receive_failure;
} httpd_req_t;
static P4HostedCpu0Snapshot hosted_diagnostics;
void p4_hosted_cpu0_snapshot(P4HostedCpu0Snapshot *out){if(out)*out=hosted_diagnostics;}
static P4UiDiagnostics ui_diagnostics;
void p4_ui_diagnostics(P4UiDiagnostics *out){if(out)*out=ui_diagnostics;}
static P4RuntimeSnapshot snapshot;
static P4MachineSettings machine;
static const char *admin="synthetic-admin-not-a-real-key";
/* This older REST harness exercises the explicit Bearer-token path. Actual
 * browser Basic/Origin behavior lives in test_ui_http.py with the SDK codec. */
static bool p4_ui_basic_authenticated(httpd_req_t *req){(void)req;return false;}
static bool p4_ui_same_origin(httpd_req_t *req){(void)req;return false;}
static unsigned status_code,control_calls,command_calls,acquire_calls,release_calls;
static unsigned async_begin_calls,complete_calls,enqueue_calls,long_calls,update_calls;
static bool async_failure,queue_failure,worker_delivered;
static P4Command last_command;
static P4ControlRequest last_control;
static uint64_t last_sequence;
static bool last_renew,last_release;
static P4RuntimeSnapshot bound_snapshot;
static const char *cached_document;
static char *last_cached_copy;
static bool cached_copy_failure,change_program_on_send,stream_program_request;
static unsigned cached_frees,send_calls,send_failure,stream_end,session_closes,error_calls,header_failure;
static char stream_body[65536];static size_t stream_length;
static int json_allocations,json_live,json_fail_at;
static struct timeval socket_timeout;
static unsigned timeout_gets,timeout_sets,timeout_set_failure,plain_sends;
static bool timeout_get_failure;static int plain_result;
static char plain_body[2048];
static unsigned raw_sends;static int raw_limit,raw_result;static int64_t raw_delay;
static char raw_body[16384];static size_t raw_size;static long waits[512];
static void *web_jobs=(void*)1;
static atomic_bool web_busy;
static httpd_req_t *queued_request;
static jmp_buf worker_exit;
static const char *owner="0123456789abcdef0123456789abcdef";
static int64_t mock_now=1000000;
const char *p4_admin_token(void){return admin;}
void p4_runtime_snapshot(P4RuntimeSnapshot *out){*out=snapshot;}
bool p4_runtime_machine(P4MachineSettings *out){*out=machine;return true;}
bool p4_runtime_acquire(const char *name,char token[33],PipNcDiagnostic *error){CHECK(name&&*name);(void)error;memcpy(token,owner,33);acquire_calls++;return true;}
void p4_runtime_release(const char *token){CHECK(!strcmp(token,owner));release_calls++;}
bool p4_runtime_control(const char *token,uint64_t sequence,const P4ControlRequest *r,bool renew,bool release,PipNcDiagnostic *error){
    CHECK(!strcmp(token,owner));(void)error;control_calls++;last_sequence=sequence;last_renew=renew;last_release=release;if(r)last_control=*r;return true;
}
bool p4_runtime_command(P4Command c,PipNcDiagnostic *error){(void)error;command_calls++;last_command=c;return true;}
static int64_t esp_timer_get_time(void){return mock_now;}
static size_t httpd_req_get_hdr_value_len(httpd_req_t *req,const char *key){
    const char *v=!strcmp(key,"Authorization")?req->auth:!strcmp(key,"Transfer-Encoding")?req->transfer:NULL;return v?strlen(v):0;
}
static int httpd_req_get_hdr_value_str(httpd_req_t *req,const char *key,char *out,size_t size){
    const char *v=!strcmp(key,"Authorization")?req->auth:NULL;if(!v||strlen(v)>=size)return -1;strcpy(out,v);return ESP_OK;
}
static int httpd_req_recv(httpd_req_t *req,char *out,size_t maximum){
    if(req->receive_failure)return -1;
    size_t count=req->content_len-req->offset;if(count>maximum)count=maximum;if(req->chunk&&count>req->chunk)count=req->chunk;
    memcpy(out,req->body+req->offset,count);req->offset+=count;return (int)count;
}
static int httpd_resp_set_hdr(httpd_req_t *req,const char *key,const char *value){CHECK(req&&key&&value);return 0;}
static esp_err_t error_response(httpd_req_t *req,const char *status,PipNcDiagnostic error){CHECK(req&&error.id);error_calls++;status_code=(unsigned)atoi(status);return -1;}
char *p4_runtime_program_document_bound(P4RuntimeSnapshot *out){
    *out=bound_snapshot;if(cached_copy_failure||!cached_document)return NULL;
    size_t n=strlen(cached_document)+1;last_cached_copy=malloc(n);CHECK(last_cached_copy);memcpy(last_cached_copy,cached_document,n);return last_cached_copy;
}
static void observed_free(void *ptr){if(ptr&&ptr==last_cached_copy){cached_frees++;last_cached_copy=NULL;}free(ptr);}
static void *json_allocate(size_t size){json_allocations++;if(json_allocations==json_fail_at)return NULL;void *ptr=malloc(size);if(ptr)json_live++;return ptr;}
static void json_release(void *ptr){if(ptr){json_live--;free(ptr);}}
static int httpd_resp_set_status(httpd_req_t *req,const char *status){CHECK(req);status_code=(unsigned)atoi(status);return header_failure==1?-9:ESP_OK;}
static int httpd_resp_set_type(httpd_req_t *req,const char *type){CHECK(req&&!strcmp(type,"application/json"));return header_failure==2?-9:ESP_OK;}
static int httpd_req_to_sockfd(httpd_req_t *req){CHECK(req);return 7;}
static void httpd_sess_trigger_close(void *handle,int socket){(void)handle;CHECK(socket==7);session_closes++;}
static int mock_getsockopt(int socket,int level,int option,void *out,socklen_t *size){
    CHECK(socket==7&&level==SOL_SOCKET&&option==SO_SNDTIMEO&&*size==sizeof(socket_timeout));timeout_gets++;
    if(timeout_get_failure)return -1;memcpy(out,&socket_timeout,sizeof(socket_timeout));*size=sizeof(socket_timeout);return 0;
}
static int mock_setsockopt(int socket,int level,int option,const void *value,socklen_t size){
    CHECK(socket==7&&level==SOL_SOCKET&&option==SO_SNDTIMEO&&size==sizeof(socket_timeout));timeout_sets++;
    CHECK(timeout_sets<=512);waits[timeout_sets-1]=((const struct timeval*)value)->tv_sec*1000000L+((const struct timeval*)value)->tv_usec;
    if(timeout_sets==timeout_set_failure)return -1;memcpy(&socket_timeout,value,sizeof(socket_timeout));return 0;
}
static int httpd_resp_send(httpd_req_t *req,const char *text,ptrdiff_t length){
    CHECK(req&&text);plain_sends++;size_t n=length<0?strlen(text):(size_t)length;CHECK(n<sizeof(plain_body));memcpy(plain_body,text,n);plain_body[n]=0;
    if(!strcmp(req->uri,"/api/status"))CHECK(socket_timeout.tv_sec==0&&socket_timeout.tv_usec==50000);
    return plain_result;
}
static int httpd_send(httpd_req_t *req,const char *text,size_t length){
    CHECK(req&&text&&length);raw_sends++;CHECK(socket_timeout.tv_sec==0&&socket_timeout.tv_usec>=1000&&socket_timeout.tv_usec<=50000);
    mock_now+=raw_delay;if(raw_result!=1)return raw_result;
    size_t n=raw_limit>0&&(size_t)raw_limit<length?(size_t)raw_limit:length;
    CHECK(raw_size+n<sizeof(raw_body));memcpy(raw_body+raw_size,text,n);raw_size+=n;raw_body[raw_size]=0;return (int)n;
}
static int httpd_resp_send_chunk(httpd_req_t *req,const char *text,ptrdiff_t length){
    CHECK(req);send_calls++;if(change_program_on_send){snapshot.program_id=88;strcpy(snapshot.program_key,"new-key");}
    if(send_calls==send_failure)return -9;
    if(!text){CHECK(length==0);stream_end++;return ESP_OK;}
    CHECK(length>0&&length<=4096&&stream_length+(size_t)length<sizeof(stream_body));
    memcpy(stream_body+stream_length,text,(size_t)length);stream_length+=(size_t)length;stream_body[stream_length]=0;return ESP_OK;
}
static int httpd_req_async_handler_begin(httpd_req_t *req,httpd_req_t **copy){async_begin_calls++;if(async_failure)return -1;*copy=req;return ESP_OK;}
static void httpd_req_async_handler_complete(httpd_req_t *req){CHECK(req==queued_request||queue_failure);CHECK(atomic_load(&web_busy));complete_calls++;}
static int xQueueSend(void *queue,const void *item,unsigned wait){CHECK(queue==web_jobs&&wait==0);enqueue_calls++;if(queue_failure)return 0;queued_request=*(httpd_req_t*const*)item;return pdTRUE;}
static int xQueueReceive(void *queue,void *out,unsigned wait){CHECK(queue==web_jobs&&wait==portMAX_DELAY);if(worker_delivered)longjmp(worker_exit,1);worker_delivered=true;*(httpd_req_t**)out=queued_request;return pdTRUE;}
static esp_err_t program_response(httpd_req_t *req);
static esp_err_t long_api(httpd_req_t *req){CHECK(req==queued_request&&atomic_load(&web_busy));long_calls++;return stream_program_request?program_response(req):ESP_OK;}
static esp_err_t update_handler(httpd_req_t *req){CHECK(req==queued_request&&atomic_load(&web_busy));update_calls++;return ESP_OK;}
#define free observed_free
#define getsockopt mock_getsockopt
#define setsockopt mock_setsockopt
'''

CASES = r'''
static char auth[128];static PipNcDiagnostic error;
static void reset(void){
    memset(&snapshot,0,sizeof(snapshot));snapshot.controller_epoch=7;snapshot.control.epoch=7;snapshot.program_id=77;
    memset(&machine,0,sizeof(machine));machine.motion_config_valid=true;
    for(unsigned a=0;a<3;a++){machine.axis[a].counts_per_mm=1280;machine.axis[a].min_count=0;machine.axis[a].max_count=a==2?160000:512000;machine.axis[a].max_speed=a==2?30:100;machine.axis[a].acceleration=20;machine.axis[a].deceleration=20;machine.axis[a].acceleration_cap=a==2?125:250;machine.axis[a].deceleration_cap=a==2?125:250;}
    admin="synthetic-admin-not-a-real-key";snprintf(auth,sizeof(auth),"Bearer %s",admin);
    status_code=control_calls=command_calls=acquire_calls=release_calls=0;
    async_begin_calls=complete_calls=enqueue_calls=long_calls=update_calls=0;async_failure=queue_failure=worker_delivered=false;queued_request=NULL;atomic_store(&web_busy,false);pipnc_diagnostic_clear(&error);
    bound_snapshot=snapshot;strcpy(bound_snapshot.program_name,"Fräsen 🧪 \"name\\\n\x10\x1b.nc");memset(bound_snapshot.program_key,'a',64);bound_snapshot.program_key[64]=0;
    bound_snapshot.program_offset_count[0]=0;bound_snapshot.program_offset_count[1]=-1281;bound_snapshot.program_offset_count[2]=281474976710655LL;
    cached_document=NULL;last_cached_copy=NULL;cached_copy_failure=change_program_on_send=stream_program_request=false;
    cached_frees=send_calls=send_failure=stream_end=session_closes=error_calls=header_failure=0;stream_length=0;stream_body[0]=0;json_allocations=json_live=json_fail_at=0;cJSON_InitHooks(NULL);
    socket_timeout=(struct timeval){.tv_sec=3,.tv_usec=123000};timeout_gets=timeout_sets=timeout_set_failure=plain_sends=0;timeout_get_failure=false;plain_result=ESP_OK;plain_body[0]=0;
    raw_sends=0;raw_limit=0;raw_result=1;raw_delay=0;raw_size=0;raw_body[0]=0;mock_now=1000000;
    memset(heap_free_calls,0,sizeof(heap_free_calls));memset(heap_minimum_calls,0,sizeof(heap_minimum_calls));
}
static httpd_req_t request(const char *uri,const char *body){return (httpd_req_t){.uri=uri,.body=body,.auth=auth,.method=HTTP_POST,.content_len=body?strlen(body):0};}
static cJSON *parse(const char *text){httpd_req_t r=request("/api/control",text);r.chunk=1;return read_json(&r,2048,&error);}
static bool control(const char *text){cJSON *j=parse(text);if(!j)return false;P4RuntimeSnapshot s;P4ControlRequest r;bool valid=parse_control(j,&s,&r);if(valid)last_control=r;cJSON_Delete(j);return valid;}
static void auth_case(void){
    reset();httpd_req_t r=request("/api/stop",NULL);CHECK(authenticated(&r));r.auth=NULL;CHECK(!authenticated(&r));r.auth="Bearer ";CHECK(!authenticated(&r));
    r.auth="Basic synthetic-admin-not-a-real-key";CHECK(!authenticated(&r));r.auth="bearer synthetic-admin-not-a-real-key";CHECK(!authenticated(&r));
    r.auth="Bearer synthetic-admin-not-a-real-keyX";CHECK(!authenticated(&r));r.auth=auth;admin="";CHECK(!authenticated(&r));admin=NULL;CHECK(!authenticated(&r));
}
static void malformed_case(void){
    reset();const char *bad[]={"", "null", "[]", "true", "{", "{}{}", "{} x", "{\"x\":1,}", "{\"x\":01}", "{\"x\":1.}", "{\"x\":-01}", "{\"x\":+1}", "{\"x\":1e}", "{\"x\":.1}", "{\"x\":\"\\u0000\"}", "{\"x\":\"literal \\\\u0000\"}"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){cJSON *j=parse(bad[i]);if(j)fprintf(stderr,"Unexpected JSON acceptance: %s\n",bad[i]);CHECK(j==NULL);}
    PipNcDiagnostic precise={0};httpd_req_t number=request("/api/control","{\"x\":01}");
    CHECK(read_json(&number,2048,&precise)==NULL&&precise.id==PIPNC_DIAG_WEB_JSON_NUMBER);
    precise=(PipNcDiagnostic){0};number=request("/api/control","{\"x\":\"\\u0000\"}");
    CHECK(read_json(&number,2048,&precise)==NULL&&precise.id==PIPNC_DIAG_WEB_22003);
    cJSON *j=parse("{\"x\":-0.125e+2,\"text\":\"0. .2 [ { } ]\"}\n");CHECK(j);cJSON_Delete(j);
    char nested[128];size_t n=0;nested[n++]='{';memcpy(nested+n,"\"x\":",4);n+=4;for(unsigned i=0;i<12;i++)nested[n++]='[';nested[n++]='0';for(unsigned i=0;i<12;i++)nested[n++]=']';nested[n++]='}';nested[n]=0;CHECK(parse(nested)==NULL);
    httpd_req_t r=request("/api/control","{}\0junk");r.content_len=7;CHECK(read_json(&r,2048,&error)==NULL);
    r=request("/api/control","{}");r.transfer="chunked";CHECK(read_json(&r,2048,&error)==NULL&&r.offset==0);
    r=request("/api/control","{}");r.receive_failure=true;CHECK(read_json(&r,2048,&error)==NULL);
    r=request("/api/control","{}");CHECK(read_json(&r,1,&error)==NULL&&r.offset==0);
}
static void fields_case(void){
    reset();const char *token=NULL;cJSON *j=parse("{\"token\":\"0123456789abcdef0123456789abcdef\",\"n\":0,\"b\":false}");CHECK(j&&owner_field(j,&token)&&!strcmp(token,owner));
    uint64_t n=99;bool b=true;CHECK(uint_field(j,"n",9007199254740991ULL,&n)&&n==0);CHECK(bool_field(j,"b",&b)&&!b);CHECK(!uint_field(j,"b",99,&n)&&!bool_field(j,"n",&b));cJSON_Delete(j);
    const char *bad[]={"{\"n\":true}","{\"n\":\"1\"}","{\"n\":null}","{\"n\":-1}","{\"n\":0.5}","{\"n\":9007199254740992}","{\"n\":1e999}"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){j=parse(bad[i]);CHECK(j&&!uint_field(j,"n",9007199254740991ULL,&n));cJSON_Delete(j);}
    j=parse("{\"x\":1,\"x\":2}");CHECK(j&&!keys(j,"x"));cJSON_Delete(j);
    j=parse("{\"x\":1,\"raw_pdo\":2}");CHECK(j&&!keys(j,"x"));cJSON_Delete(j);
}
static void control_case(void){
    reset();CHECK(control("{\"epoch\":7,\"mode\":\"absolute\",\"axis\":\"X\",\"target_count\":0,\"speed_mm_s\":100}"));CHECK(last_control.target_count==0&&last_control.speed_mm_s==100&&last_control.acceleration==20);
    CHECK(control("{\"epoch\":7,\"mode\":\"jog\",\"axis\":\"Z\",\"velocity_mm_s\":-30}"));CHECK(last_control.velocity_mm_s==-30);
    const char *bad[]={"{\"epoch\":6,\"mode\":\"home\"}","{\"epoch\":7,\"mode\":\"raw\"}","{\"epoch\":7,\"mode\":\"home\",\"control\":1}","{\"epoch\":7,\"mode\":\"jog\",\"axis\":\"Z\",\"velocity_mm_s\":30.0001}","{\"epoch\":7,\"mode\":\"jog\",\"axis\":\"X\",\"velocity_mm_s\":1,\"acceleration\":251}","{\"epoch\":7,\"mode\":\"jog\",\"axis\":\"x\",\"velocity_mm_s\":1}","{\"epoch\":7,\"mode\":\"absolute\",\"axis\":\"X\",\"target_count\":-1,\"speed_mm_s\":1}","{\"epoch\":7,\"mode\":\"absolute\",\"axis\":\"X\",\"target_count\":1.5,\"speed_mm_s\":1}","{\"epoch\":7,\"mode\":\"absolute\",\"axis\":\"X\",\"target_count\":512001,\"speed_mm_s\":1}","{\"epoch\":7,\"mode\":\"program\",\"id\":76,\"pause\":false}","{\"epoch\":7,\"mode\":\"program\",\"id\":77,\"pause\":0}","{\"epoch\":7,\"mode\":\"ack\",\"id\":77,\"event_index\":0,\"event_nonce\":0}"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++)CHECK(!control(bad[i]));
    CHECK(control("{\"epoch\":7,\"mode\":\"program\",\"id\":77,\"pause\":false}"));CHECK(last_control.id==77&&!last_control.pause);
    snapshot.control.program_active=true;snapshot.control.program_phase=P4_PHASE_M0;snapshot.control.event_index=8191;snapshot.control.event_nonce=123;
    CHECK(control("{\"epoch\":7,\"mode\":\"ack\",\"id\":77,\"event_index\":8191,\"event_nonce\":123}"));CHECK(last_control.event_index==8191&&last_control.event_nonce==123);
    CHECK(!control("{\"epoch\":7,\"mode\":\"ack\",\"id\":77,\"event_index\":8190,\"event_nonce\":123}"));
    CHECK(!control("{\"epoch\":7,\"mode\":\"ack\",\"id\":77,\"event_index\":8191,\"event_nonce\":124}"));
    snapshot.control.program_phase=P4_PHASE_DWELL;CHECK(!control("{\"epoch\":7,\"mode\":\"ack\",\"id\":77,\"event_index\":8191,\"event_nonce\":123}"));
    snapshot.control.epoch=6;CHECK(!control("{\"epoch\":7,\"mode\":\"home\"}"));
}
static void routes_case(void){
    /* Public GUI assets/WS/RPC do not make the privileged raw APIs public. */
    const char *privileged[]={"/api/start","/api/shadow","/api/recover","/api/benchmark","/api/update","/api/machine","/api/owner"};
    for(unsigned i=0;i<sizeof(privileged)/sizeof(*privileged);i++){
        reset();httpd_req_t denied=request(privileged[i],NULL);denied.auth=NULL;
        CHECK(api_post(&denied)<0&&status_code==401&&!command_calls&&!acquire_calls&&!control_calls&&!async_begin_calls);
    }
    reset();httpd_req_t r=request("/api/stop",NULL);r.auth=NULL;CHECK(api_post(&r)<0&&status_code==401&&!command_calls&&!async_begin_calls);
    r=request("/api/stop",NULL);CHECK(api_post(&r)==0&&status_code==202&&command_calls==1&&last_command==P4_MASTER_STOP&&!async_begin_calls);
    r=request("/api/stop","{}");CHECK(api_post(&r)<0&&status_code==400&&command_calls==1);
    r=request("/api/stop?x=1",NULL);CHECK(command_handler(&r)<0&&status_code==400&&command_calls==1);
    r=request("/api/control","{\"token\":\"0123456789abcdef0123456789abcdef\",\"sequence\":1,\"epoch\":7,\"mode\":\"home\"}");r.auth=NULL;CHECK(api_post(&r)<0&&status_code==401&&!control_calls&&r.offset==0);
    r.auth=auth;CHECK(api_post(&r)==0&&control_calls==1&&last_sequence==1&&last_control.mode==P4_CONTROL_HOME&&!async_begin_calls);
    r=request("/api/renew","{\"token\":\"0123456789abcdef0123456789abcdef\",\"sequence\":2,\"epoch\":7}");CHECK(api_post(&r)==0&&control_calls==2&&last_renew&&!last_release&&!async_begin_calls);
    r=request("/api/release","{\"token\":\"0123456789abcdef0123456789abcdef\",\"sequence\":3,\"epoch\":7}");CHECK(api_post(&r)==0&&control_calls==3&&last_release&&!last_renew);
    r=request("/api/control","{\"token\":\"0123456789abcdef0123456789abcdef\",\"sequence\":4,\"epoch\":7,\"mode\":\"home\",\"mode\":\"jog\"}");CHECK(api_post(&r)<0&&control_calls==3);
    r=request("/api/owner-release","{\"token\":\"0123456789abcdef0123456789abcdef\",\"epoch\":7}");CHECK(api_post(&r)==0&&release_calls==1);
    r=request("/api/owner","{\"name\":\"offline test\"}");CHECK(api_post(&r)==0&&acquire_calls==1&&status_code==200);
}
static void async_case(void){
    reset();httpd_req_t r=request("/api/program","{}");r.auth=NULL;CHECK(async_api(&r)<0&&status_code==401&&!async_begin_calls&&!atomic_load(&web_busy));
    r.auth=auth;async_failure=true;CHECK(async_api(&r)<0&&status_code==503&&!atomic_load(&web_busy)&&async_begin_calls==1&&!complete_calls);
    async_failure=false;queue_failure=true;CHECK(async_api(&r)==ESP_OK&&status_code==503&&complete_calls==1&&!atomic_load(&web_busy));
    reset();r=request("/api/program","{}");CHECK(async_api(&r)==ESP_OK&&atomic_load(&web_busy)&&async_begin_calls==1&&enqueue_calls==1&&!complete_calls);
    httpd_req_t blocked=request("/api/files/list",NULL);blocked.method=HTTP_GET;CHECK(async_api(&blocked)<0&&status_code==409&&async_begin_calls==1);
    /* A full long-job slot does not consume STOP/lease admission. */
    httpd_req_t stop=request("/api/stop",NULL);CHECK(api_post(&stop)==ESP_OK&&command_calls==1&&last_command==P4_MASTER_STOP&&atomic_load(&web_busy));
    if(!setjmp(worker_exit))web_worker(NULL);CHECK(long_calls==1&&!update_calls&&complete_calls==1&&!atomic_load(&web_busy));
    reset();r=request("/api/update","{}");CHECK(async_api(&r)==ESP_OK);if(!setjmp(worker_exit))web_worker(NULL);CHECK(update_calls==1&&!long_calls&&complete_calls==1&&!atomic_load(&web_busy));
}
static char large_document[24000];
static void document_fixture(void){
    size_t n=(size_t)snprintf(large_document,sizeof(large_document),"{\"source\":\"G1 X1\\nM5\\n\",\"preview\":{\"document_key\":\"%s\",\"segments\":[",bound_snapshot.program_key);
    for(unsigned i=0;i<900;i++)n+=(size_t)snprintf(large_document+n,sizeof(large_document)-n,"%s[0,-1,2,3,4,5,0]",i?",":"");
    CHECK(n+4<sizeof(large_document));strcpy(large_document+n,"]}}");cached_document=large_document;
}
static void program_document_case(void){
    reset();document_fixture();change_program_on_send=true;httpd_req_t r=request("/api/program",NULL);r.method=HTTP_GET;
    CHECK(program_response(&r)==ESP_OK&&status_code==200&&send_calls>6&&stream_end==1&&cached_frees==1&&!last_cached_copy&&!session_closes&&!error_calls);
    cJSON *out=cJSON_Parse(stream_body);CHECK(out&&cJSON_IsTrue(field(out,"ok"))&&field(out,"id")->valuedouble==77);
    CHECK(!strcmp(field(out,"name")->valuestring,bound_snapshot.program_name)&&!strcmp(field(out,"key")->valuestring,bound_snapshot.program_key));
    const cJSON *offset=field(out,"offset_count");CHECK(cJSON_GetArraySize(offset)==3);
    for(unsigned a=0;a<3;a++)CHECK(cJSON_GetArrayItem(offset,(int)a)->valuedouble==(double)bound_snapshot.program_offset_count[a]);
    const cJSON *doc=field(out,"document");CHECK(!strcmp(field(doc,"source")->valuestring,"G1 X1\nM5\n"));CHECK(!strcmp(field(field(doc,"preview"),"document_key")->valuestring,bound_snapshot.program_key));
    CHECK(cJSON_GetArraySize(field(field(doc,"preview"),"segments"))==900);cJSON_Delete(out);
    CHECK(!control_calls&&!command_calls&&!acquire_calls&&!release_calls);
}
static void program_cancel_case(void){
    reset();document_fixture();httpd_req_t r=request("/api/program",NULL);CHECK(program_response(&r)==ESP_OK);unsigned count=send_calls;
    for(unsigned failure=1;failure<=count;failure++){
        reset();document_fixture();send_failure=failure;
        CHECK(program_response(&r)==-9&&send_calls==failure&&cached_frees==1&&!last_cached_copy&&session_closes==1&&!error_calls);
        CHECK(stream_end==0); /* No attempt to finish or replace a failed body. */
    }
    for(unsigned failure=1;failure<=2;failure++){
        reset();document_fixture();header_failure=failure;CHECK(program_response(&r)==-9&&!send_calls&&cached_frees==1&&session_closes==1&&!error_calls);
    }
    reset();document_fixture();stream_program_request=true;send_failure=2;r=request("/api/program",NULL);r.method=HTTP_GET;
    CHECK(async_api(&r)==ESP_OK);if(!setjmp(worker_exit))web_worker(NULL);
    CHECK(complete_calls==1&&!atomic_load(&web_busy)&&session_closes==1&&cached_frees==1&&!error_calls&&send_calls==2);
}
static void program_oom_case(void){
    reset();document_fixture();httpd_req_t r=request("/api/program",NULL);cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);
    CHECK(program_response(&r)==ESP_OK&&json_live==0);int allocations=json_allocations;CHECK(allocations>15);cJSON_InitHooks(NULL);
    for(int failure=1;failure<=allocations;failure++){
        reset();document_fixture();json_fail_at=failure;cJSON_InitHooks(&hooks);
        CHECK(program_response(&r)<0&&status_code==503&&!send_calls&&error_calls==1&&cached_frees==1&&!last_cached_copy&&json_live==0&&!session_closes);cJSON_InitHooks(NULL);
    }
    reset();document_fixture();cached_copy_failure=true;CHECK(program_response(&r)<0&&status_code==409&&!send_calls&&error_calls==1&&!cached_frees);
    reset();cached_document="";CHECK(program_response(&r)<0&&status_code==409&&!send_calls&&cached_frees==1);
    reset();document_fixture();bound_snapshot.program_key[0]=0;CHECK(program_response(&r)<0&&status_code==409&&!send_calls&&cached_frees==1);
}
static cJSON *small_response(void){cJSON *j=cJSON_CreateObject();CHECK(j&&cJSON_AddBoolToObject(j,"ok",true));return j;}
static void response_timeout_case(void){
    reset();httpd_req_t r=request("/api/status",NULL);r.method=HTTP_GET;
    CHECK(json_response(&r,"200 OK",small_response())==ESP_OK&&raw_sends==1&&!plain_sends&&timeout_gets==1&&timeout_sets==2);
    CHECK(socket_timeout.tv_sec==3&&socket_timeout.tv_usec==123000&&strstr(raw_body,"\"ok\":true"));
    CHECK(strstr(raw_body,"HTTP/1.1 200 OK\r\n")&&strstr(raw_body,"Content-Type: application/json\r\n")&&strstr(raw_body,"Content-Length: 11\r\n"));
    CHECK(strstr(raw_body,"Cache-Control: no-store\r\n")&&strstr(raw_body,"X-Content-Type-Options: nosniff\r\n")&&strstr(raw_body,"X-Frame-Options: DENY\r\n")&&!strstr(raw_body,"Connection: close"));
    cJSON *parsed=cJSON_Parse(strstr(raw_body,"\r\n\r\n")+4);CHECK(parsed&&cJSON_IsTrue(field(parsed,"ok")));cJSON_Delete(parsed);
    reset();r=request("/api/renew",NULL);CHECK(json_response(&r,"202 Accepted",small_response())==ESP_OK&&plain_sends==1&&!timeout_gets&&!timeout_sets&&socket_timeout.tv_sec==3&&socket_timeout.tv_usec==123000);
    reset();r=request("/api/program",NULL);CHECK(json_response(&r,"200 OK",small_response())==ESP_OK&&!timeout_gets&&!timeout_sets);
}
static void response_failure_case(void){
    for(unsigned failure=0;failure<4;failure++){
        reset();httpd_req_t r=request("/api/status",NULL);cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);
        if(failure==0)timeout_get_failure=true;if(failure==1)timeout_set_failure=1;if(failure==2)raw_result=ESP_FAIL;if(failure==3)timeout_set_failure=2;
        CHECK(json_response(&r,"200 OK",small_response())==ESP_FAIL&&json_live==0);
        CHECK(timeout_gets==1&&raw_sends==(failure>=2?1U:0U)&&!plain_sends);
        CHECK(timeout_sets==(failure==0?0U:2U)&&session_closes==1);
        if(failure!=3)CHECK(socket_timeout.tv_sec==3&&socket_timeout.tv_usec==123000);
        CHECK(!error_calls);cJSON_InitHooks(NULL);
    }
}
static void response_oom_case(void){
    reset();httpd_req_t r=request("/api/status",NULL);cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);cJSON *j=small_response();json_fail_at=json_allocations+1;
    CHECK(json_response(&r,"200 OK",j)==ESP_OK&&json_live==0&&raw_sends==1&&!plain_sends&&status_code==500&&timeout_gets==1&&timeout_sets==2);
    CHECK(socket_timeout.tv_sec==3&&socket_timeout.tv_usec==123000&&strstr(raw_body,"\"ok\":false")&&strstr(raw_body,"HTTP/1.1 500")&&strstr(raw_body,"Connection: close")&&session_closes==1);cJSON_InitHooks(NULL);
}
static void response_deadline_case(void){
    reset();httpd_req_t r=request("/api/status",NULL);raw_limit=3;CHECK(json_response(&r,"200 OK",small_response())==ESP_OK&&raw_sends>20&&timeout_sets==raw_sends+1&&!session_closes);CHECK(strstr(raw_body,"\r\n\r\n{\"ok\":true}"));
    reset();raw_limit=1;raw_delay=40000;CHECK(json_response(&r,"200 OK",small_response())==ESP_FAIL&&raw_sends==3&&waits[0]==50000&&waits[1]==50000&&waits[2]==20000&&socket_timeout.tv_sec==3&&session_closes==1);
    reset();raw_limit=1;raw_delay=99500;CHECK(json_response(&r,"200 OK",small_response())==ESP_FAIL&&raw_sends==1&&timeout_sets==2&&waits[0]==50000&&socket_timeout.tv_sec==3);
    reset();raw_delay=100000;CHECK(json_response(&r,"200 OK",small_response())==ESP_FAIL&&raw_sends==1&&session_closes==1&&socket_timeout.tv_sec==3);
    reset();raw_result=0;CHECK(json_response(&r,"200 OK",small_response())==ESP_FAIL&&raw_sends==1&&session_closes==1);
    reset();raw_result=100000;CHECK(json_response(&r,"200 OK",small_response())==ESP_FAIL&&raw_sends==1&&session_closes==1&&socket_timeout.tv_sec==3);
    reset();cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);json_fail_at=1;CHECK(status_raw_response(&r,"200 OK","{\"ok\":true}")==ESP_OK&&json_live==0&&raw_sends==1&&strstr(raw_body,"HTTP/1.1 500")&&session_closes==1);cJSON_InitHooks(NULL);
}
static void live_heap_case(void){
    reset();cJSON *o=live_heap_json();CHECK(o);
    CHECK(field(o,"internal_free")->valuedouble==123456.&&field(o,"psram_free")->valuedouble==234567.);
    CHECK(field(o,"internal_minimum")->valuedouble==12345.&&field(o,"psram_minimum")->valuedouble==45678.);
    CHECK(cJSON_IsNull(field(o,"internal_largest"))&&cJSON_IsNull(field(o,"psram_largest"))&&cJSON_IsFalse(field(o,"largest_available")));
    for(unsigned i=0;i<2;i++)CHECK(heap_free_calls[i]==1&&heap_minimum_calls[i]==1);
    char *raw=cJSON_PrintUnformatted(o);CHECK(raw&&strstr(raw,"\"internal_largest\":null")&&strstr(raw,"\"largest_available\":false"));cJSON_free(raw);cJSON_Delete(o);
    /* Explicit offline benchmark metadata still projects its cached values. */
    o=heap_json((P4BenchmarkHeap){.internal_free=81,.internal_largest=71,.psram_free=61,.psram_largest=51});CHECK(o);
    CHECK(field(o,"internal_largest")->valuedouble==71.&&field(o,"psram_largest")->valuedouble==51.);cJSON_Delete(o);
    for(unsigned i=0;i<2;i++)CHECK(heap_free_calls[i]==1&&heap_minimum_calls[i]==1);
    reset();cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);json_fail_at=1;
    CHECK(live_heap_json()==NULL&&json_live==0);for(unsigned i=0;i<2;i++)CHECK(!heap_free_calls[i]&&!heap_minimum_calls[i]);cJSON_InitHooks(NULL);
}
static void typed_raw_error_case(void){
    PipNcDiagnostic cause=pipnc_diagnostic(PIPNC_DIAG_WEB_22007);
    pipnc_diagnostic_token(&cause,"sequence");
    reset();httpd_req_t r=request("/api/diagnostic-test",NULL);
    cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);
    CHECK(actual_error_response(&r,"409 Conflict",cause)==ESP_OK);
    CHECK(status_code==409&&session_closes==1&&json_live==0);
    CHECK(strstr(plain_body,"\"message\":{")&&strstr(plain_body,"\"id\":22007")&&strstr(plain_body,"sequence"));
    CHECK(!strstr(plain_body,"\"error\":")&&!strstr(plain_body,"\"ok\":true"));
    int total=json_allocations;CHECK(total>8);cJSON_InitHooks(NULL);
    for(int failure=1;failure<=total;failure++){
        reset();json_fail_at=failure;cJSON_InitHooks(&hooks);r=request("/api/diagnostic-test",NULL);
        CHECK(actual_error_response(&r,"409 Conflict",cause)==ESP_OK);
        CHECK(status_code==500&&session_closes==1&&json_live==0);
        CHECK(strstr(plain_body,"\"ok\":false")&&strstr(plain_body,"\"id\":22001"));
        cJSON_InitHooks(NULL);
    }
}
static void benchmark_descriptor_case(void){
    P4BenchmarkResult b={.version=1,.checks=93101};
    b.error=pipnc_diagnostic(PIPNC_DIAG_BENCH_INTERNAL_MEMORY);
    pipnc_diagnostic_context(&b.error,"allocate");
    b.error.payload=PIPNC_PAYLOAD_ALLOCATION;b.error.fields|=PIPNC_DIAG_HAS_REQUESTED;
    b.error.data.allocation.requested=UINT64_C(9007199254740993);
    P4BenchmarkResult original=b;cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};
    reset();cJSON_InitHooks(&hooks);cJSON *o=benchmark_json(&b);CHECK(o);
    CHECK(field(field(o,"error"),"id")->valueint==PIPNC_DIAG_BENCH_INTERNAL_MEMORY);
    CHECK(!strcmp(field(field(field(o,"error"),"params"),"context")->valuestring,"allocate"));
    CHECK(!strcmp(field(field(field(o,"error"),"params"),"requested")->valuestring,"9007199254740993"));
    int total=json_allocations;CHECK(total>100);cJSON_Delete(o);CHECK(!json_live);cJSON_InitHooks(NULL);
    for(int failure=1;failure<=total;failure++){
        reset();json_fail_at=failure;cJSON_InitHooks(&hooks);o=benchmark_json(&b);
        bool partial=o!=NULL;cJSON_Delete(o);
        if(partial||json_live)fprintf(stderr,"Benchmark JSON OOM %d/%d partial=%d live=%d\n",failure,total,partial,json_live);
        CHECK(!partial&&!json_live&&!memcmp(&b,&original,sizeof(b)));cJSON_InitHooks(NULL);
    }
    /* Existing machine descriptors use the same ownership-safe insertion.
     * Non-diagnostic legacy numeric fields need not be present after OOM, but
     * a returned object must never contain a partial message or leak a node. */
    P4MasterSnapshot m={0};strcpy(m.state_name,"fault");
    m.recovery_error=p4_message(P4_MSG_CONTROL_DRIVE);m.fault_reason=p4_message(P4_MSG_CONTROL_CYCLE_GAP);m.stage_error=p4_message(P4_MSG_CONTROL_GEOMETRY);
    reset();cJSON_InitHooks(&hooks);o=master_json(&m);CHECK(o);total=json_allocations;cJSON_Delete(o);CHECK(!json_live);cJSON_InitHooks(NULL);
    for(int failure=1;failure<=total;failure++){
        reset();json_fail_at=failure;cJSON_InitHooks(&hooks);o=master_json(&m);
        if(o){CHECK(field(field(o,"recovery_error"),"id")->valueint==P4_MSG_CONTROL_DRIVE);CHECK(field(field(o,"fault_reason"),"id")->valueint==P4_MSG_CONTROL_CYCLE_GAP);CHECK(field(field(o,"stage_error"),"id")->valueint==P4_MSG_CONTROL_GEOMETRY);}
        cJSON_Delete(o);CHECK(!json_live);cJSON_InitHooks(NULL);
    }
}
static void plan_benchmark_case(void){
    reset();P4PlanBenchmarkResult plan={.ready=true,.source_bytes=484618,.motion_count=7948,.event_count=6,.window_segments=64,.rolling=true,.total_known=false,
        .stream_bytes=230400,.event_bytes=262256,.buffer_bytes=492656,
        .synthetic_start_count={256000,256000,80000},.planned_seconds=7403.25,
        .successor_checked=true,.successor_required=true,.successor_ready=true,.successor_clock_valid=true,.successor_batches=44,.successor_us=1500000,
        .timing={.compiler_us=12000000,.resolved_us=23456,.lookahead_us=34567,.total_us=12058023,.clock_valid=true}};
    memset(plan.key,'a',64);plan.key[64]=0;P4PlanBenchmarkResult original=plan;
    CHECK(sizeof(plan)<=512);
    cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);
    cJSON *o=plan_benchmark_json(&plan);CHECK(o);
    CHECK(cJSON_IsTrue(field(o,"ready"))&&cJSON_IsTrue(field(o,"synthetic_context"))&&cJSON_IsFalse(field(o,"physical_motion")));
    CHECK(!cJSON_GetObjectItemCaseSensitive(o,"scope")&&!cJSON_GetObjectItemCaseSensitive(o,"successor_scope")&&cJSON_IsNull(field(o,"error"))&&!strcmp(field(o,"document_key")->valuestring,plan.key));
    CHECK(!strcmp(field(o,"source_name")->valuestring,"haase-sphere-burnin-100mm-1mm.nc"));
    CHECK(field(o,"source_bytes")->valuedouble==484618.&&field(o,"motion_count")->valuedouble==7948.&&field(o,"event_count")->valuedouble==6.&&field(o,"window_segments")->valuedouble==64.);
    CHECK(field(o,"stream_bytes")->valuedouble==230400.&&field(o,"event_bytes")->valuedouble==262256.&&field(o,"buffer_bytes")->valuedouble==492656.);
    CHECK(cJSON_IsNull(field(o,"planned_seconds")));CHECK(cJSON_IsTrue(field(o,"rolling"))&&cJSON_IsFalse(field(o,"total_known")));
    CHECK(cJSON_IsTrue(field(o,"successor_checked"))&&cJSON_IsTrue(field(o,"successor_required"))&&cJSON_IsTrue(field(o,"successor_ready"))&&cJSON_IsTrue(field(o,"successor_clock_valid")));
    CHECK(field(o,"successor_batches")->valuedouble==44.&&field(o,"successor_us")->valuedouble==1500000.&&cJSON_IsNull(field(o,"successor_message")));
    cJSON *start=(cJSON*)field(o,"synthetic_start_count"),*timing=(cJSON*)field(o,"timing");
    CHECK(cJSON_IsArray(start)&&cJSON_GetArraySize(start)==3);
    for(unsigned a=0;a<3;a++)CHECK(cJSON_GetArrayItem(start,(int)a)->valuedouble==(double)plan.synthetic_start_count[a]);
    CHECK(cJSON_IsObject(timing)&&cJSON_IsTrue(field(timing,"clock_valid")));
    CHECK(field(timing,"compiler_us")->valuedouble==12000000.&&field(timing,"resolved_us")->valuedouble==23456.&&field(timing,"lookahead_us")->valuedouble==34567.&&field(timing,"total_us")->valuedouble==12058023.);
    int allocations=json_allocations;CHECK(allocations>50);cJSON_Delete(o);CHECK(json_live==0&&!memcmp(&original,&plan,sizeof(plan)));cJSON_InitHooks(NULL);
    /* Fail EACH actual cJSON node/key/value allocation, including the void
     * add_u64 boundary. A partial object is never an acceptable response. */
    for(int failure=1;failure<=allocations;failure++){
        reset();json_fail_at=failure;cJSON_InitHooks(&hooks);o=plan_benchmark_json(&plan);
        bool partial=o!=NULL;cJSON_Delete(o);
        if(partial||json_live)fprintf(stderr,"Plan JSON OOM allocation %d/%d: partial=%d live=%d\n",failure,allocations,partial,json_live);
        CHECK(!partial&&json_live==0&&!memcmp(&original,&plan,sizeof(plan)));cJSON_InitHooks(NULL);
    }
    reset();plan.ready=false;plan.timing.clock_valid=false;plan.error=pipnc_diagnostic(PIPNC_DIAG_PROGRAM_21000);
    o=plan_benchmark_json(&plan);CHECK(o&&cJSON_IsFalse(field(o,"ready"))&&field(field(o,"error"),"id")->valueint==PIPNC_DIAG_PROGRAM_21000);
    CHECK(cJSON_IsFalse(field(field(o,"timing"),"clock_valid")));cJSON_Delete(o);
    reset();plan.ready=true;plan.successor_clock_valid=false;plan.successor_us=UINT64_MAX;plan.successor_ready=false;
    plan.successor_message_id=23007;
    o=plan_benchmark_json(&plan);CHECK(o&&cJSON_IsTrue(field(o,"ready"))&&cJSON_IsFalse(field(o,"successor_ready"))&&cJSON_IsNull(field(o,"successor_us")));
    CHECK(field(field(o,"successor_message"),"id")->valueint==23007);cJSON_Delete(o);
}
static void ui_transport_case(void){
    reset();ui_diagnostics=(P4UiDiagnostics){.build_last_us=321,.build_max_us=999,.format_last_us=42,.format_max_us=67,
        .send_last_us=123,.send_max_us=99999,.frames_sent=UINT32_MAX,.send_failures=2,.failures=3,.client_frees=4,
        .last_error=0,.last_failure_error=-11,.last_reason=P4_UI_REASON_CLIENT_FREE,.last_failure_reason=P4_UI_REASON_SOCKET_DEADLINE,
        .last_failure_sent_bytes=1440,.last_failure_total_bytes=3410,.last_failure_fd=7,.last_failure_kind=P4_UI_MESSAGE_STATE,.last_failure_role=P4_UI_ROLE_OPERATOR,
        .pump_wake_last_us=25000,.pump_wake_max_us=26000,.pump_queue_last_us=123,.pump_queue_max_us=999};
    P4UiDiagnostics original=ui_diagnostics;cJSON *o=ui_transport_json();CHECK(o);
    CHECK(field(o,"build_last_us")->valuedouble==321&&field(o,"format_max_us")->valuedouble==67);
    CHECK(field(o,"frames_sent")->valuedouble==4294967295.&&field(o,"last_failure_error")->valuedouble==-11);
    CHECK(field(o,"last_failure_sent_bytes")->valuedouble==1440&&field(o,"last_failure_total_bytes")->valuedouble==3410&&field(o,"last_failure_fd")->valuedouble==7);
    CHECK(field(o,"last_failure_kind")->valuedouble==P4_UI_MESSAGE_STATE&&field(o,"last_failure_role")->valuedouble==P4_UI_ROLE_OPERATOR);
    CHECK(field(o,"pump_wake_last_us")->valuedouble==25000&&field(o,"pump_wake_max_us")->valuedouble==26000);
    CHECK(field(o,"pump_queue_last_us")->valuedouble==123&&field(o,"pump_queue_max_us")->valuedouble==999);
    CHECK(!strcmp(field(o,"last_reason_name")->valuestring,"client_free")&&!strcmp(field(o,"last_failure_reason_name")->valuestring,"socket_deadline"));
    CHECK(!memcmp(&original,&ui_diagnostics,sizeof(original)));cJSON_Delete(o);
    CHECK(!strcmp(ui_reason_name(UINT32_MAX),"unknown")&&!strcmp(ui_reason_name(999),"unknown"));
    cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);json_allocations=json_live=json_fail_at=0;
    o=ui_transport_json();CHECK(o);int total=json_allocations;cJSON_Delete(o);CHECK(json_live==0);
    for(int fail_at=1;fail_at<=total;fail_at++){
        json_allocations=json_live=0;json_fail_at=fail_at;o=ui_transport_json();CHECK(!o&&json_live==0);
        CHECK(!memcmp(&original,&ui_diagnostics,sizeof(original)));
    }
    json_fail_at=0;cJSON_InitHooks(NULL);
}
static void hosted_cpu0_case(void){
 reset();hosted_diagnostics=(P4HostedCpu0Snapshot){.installed=true,.created=2,.started=1,.record_count=2};
 hosted_diagnostics.tasks[0]=(P4HostedCpu0Task){.name="sdio_read",.priority=23,.stack_bytes=4096,.affinity_core=0,.observed_core=0,.created=true,.started=true};
 hosted_diagnostics.tasks[1]=(P4HostedCpu0Task){.name="rpc_rx",.priority=23,.stack_bytes=3072,.affinity_core=0,.observed_core=-1,.created=true};
 P4HostedCpu0Snapshot original=hosted_diagnostics;
 cJSON *o=hosted_cpu0_json(false);CHECK(o&&cJSON_IsTrue(field(o,"installed"))&&field(o,"started")->valuedouble==1&&!field(o,"tasks"));cJSON_Delete(o);
 o=hosted_cpu0_json(true);CHECK(o);const cJSON *rows=field(o,"tasks");CHECK(cJSON_GetArraySize(rows)==2);
 const cJSON *r=cJSON_GetArrayItem(rows,0);CHECK(!strcmp(field(r,"name")->valuestring,"sdio_read")&&field(r,"priority")->valuedouble==23&&field(r,"stack_bytes")->valuedouble==4096&&field(r,"affinity_core")->valuedouble==0&&field(r,"observed_core")->valuedouble==0);
 r=cJSON_GetArrayItem(rows,1);CHECK(cJSON_IsNull(field(r,"affinity_core"))&&cJSON_IsNull(field(r,"observed_core")));cJSON_Delete(o);CHECK(!memcmp(&original,&hosted_diagnostics,sizeof(original)));
 cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);
 for(unsigned details=0;details<2;details++){
  json_allocations=json_live=json_fail_at=0;o=hosted_cpu0_json(details);CHECK(o);int total=json_allocations;cJSON_Delete(o);CHECK(!json_live);
  for(int failure=1;failure<=total;failure++){json_allocations=json_live=0;json_fail_at=failure;o=hosted_cpu0_json(details);CHECK(!o&&!json_live&&!memcmp(&original,&hosted_diagnostics,sizeof(original)));}
 }
 json_fail_at=0;cJSON_InitHooks(NULL);
 hosted_diagnostics.record_count=UINT32_MAX;o=hosted_cpu0_json(true);CHECK(o&&cJSON_GetArraySize(field(o,"tasks"))==P4_HOSTED_CPU0_TASK_RECORDS);cJSON_Delete(o);
}
static void receive_timing_case(void){
 reset();P4MasterSnapshot master={0};P4MasterReceiveTiming *t=&master.receive_timing;
 *t=(P4MasterReceiveTiming){.cycle=3066,.valid=true,.stage_mask=63,.lrw_send_us=25,.lrw_wait_us=526,.al_send_us=9,.al_wait_us=221,.pre_fault_us=UINT32_MAX,.lrw_send_max_us=111,.lrw_wait_max_us=526,.al_send_max_us=12,.al_wait_max_us=300,.al_wkc=-1};
 P4MasterSnapshot original=master;cJSON *full=master_json(&master);CHECK(full);cJSON *o=cJSON_GetObjectItemCaseSensitive(full,"receive_timing");CHECK(o);
 CHECK(cJSON_GetArraySize(o)==13&&cJSON_IsTrue(field(o,"valid"))&&field(o,"cycle")->valuedouble==3066&&field(o,"stage_mask")->valuedouble==63);
 CHECK(field(o,"lrw_send_us")->valuedouble==25&&field(o,"lrw_wait_us")->valuedouble==526&&field(o,"al_send_us")->valuedouble==9&&field(o,"al_wait_us")->valuedouble==221);
 CHECK(field(o,"pre_fault_us")->valuedouble==4294967295.&&field(o,"lrw_send_max_us")->valuedouble==111&&field(o,"lrw_wait_max_us")->valuedouble==526&&field(o,"al_send_max_us")->valuedouble==12&&field(o,"al_wait_max_us")->valuedouble==300&&field(o,"al_wkc")->valuedouble==-1);
 CHECK(!memcmp(&master,&original,sizeof(master)));cJSON_Delete(full);
 t->valid=false;t->stage_mask=0;t->cycle=UINT64_MAX;o=receive_timing_json(t);CHECK(o&&cJSON_IsFalse(field(o,"valid"))&&field(o,"stage_mask")->valuedouble==0&&!strcmp(field(o,"cycle")->valuestring,"18446744073709551615"));cJSON_Delete(o);
 cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};cJSON_InitHooks(&hooks);json_allocations=json_live=json_fail_at=0;
 o=receive_timing_json(t);CHECK(o);int total=json_allocations;cJSON_Delete(o);CHECK(json_live==0);
 for(int failure=1;failure<=total;failure++){json_allocations=json_live=0;json_fail_at=failure;o=receive_timing_json(t);CHECK(!o&&json_live==0);}
 json_fail_at=0;cJSON_InitHooks(NULL);
}
int main(int argc,char **argv){CHECK(argc==2);if(!strcmp(argv[1],"auth"))auth_case();else if(!strcmp(argv[1],"malformed"))malformed_case();else if(!strcmp(argv[1],"fields"))fields_case();else if(!strcmp(argv[1],"control"))control_case();else if(!strcmp(argv[1],"routes"))routes_case();else if(!strcmp(argv[1],"async"))async_case();else if(!strcmp(argv[1],"program-document"))program_document_case();else if(!strcmp(argv[1],"program-cancel"))program_cancel_case();else if(!strcmp(argv[1],"program-oom"))program_oom_case();else if(!strcmp(argv[1],"response-timeout"))response_timeout_case();else if(!strcmp(argv[1],"response-failure"))response_failure_case();else if(!strcmp(argv[1],"response-oom"))response_oom_case();else if(!strcmp(argv[1],"response-deadline"))response_deadline_case();else if(!strcmp(argv[1],"live-heap"))live_heap_case();else if(!strcmp(argv[1],"raw-diagnostic"))typed_raw_error_case();else if(!strcmp(argv[1],"benchmark-descriptor"))benchmark_descriptor_case();else if(!strcmp(argv[1],"plan-benchmark"))plan_benchmark_case();else if(!strcmp(argv[1],"ui-transport"))ui_transport_case();else if(!strcmp(argv[1],"hosted-cpu0"))hosted_cpu0_case();else if(!strcmp(argv[1],"receive-timing"))receive_timing_case();else CHECK(false);printf("Actual web contract %s: %u checks passed\n",argv[1],checks);return 0;}
'''


class WebContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="pipnc-p4-web-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.directory = Path(cls.temporary.name)
        cjson = Path(os.environ.get("P4_CJSON_SOURCE", ROOT / ".local/esp-idf/components/json/cJSON/cJSON.c"))
        if not cjson.is_file() or not cjson.with_suffix(".h").is_file():
            raise unittest.SkipTest("Local cJSON source unavailable; set P4_CJSON_SOURCE to the ESP-IDF cJSON.c")
        source = WEB.read_text()
        names = ("diagnostic_or", "add_u64", "bytes_json", "receive_timing_json", "master_json", "response_headers", "status_raw_response", "json_response", "timing_json", "heap_json", "benchmark_json", "live_heap_json", "plan_benchmark_json", "ui_reason_name", "ui_transport_json", "hosted_cpu0_json", "authenticated", "keys", "field", "string_field", "number_field", "uint_field", "bool_field", "owner_field", "epoch_field", "read_body", "json_number_grammar", "read_json", "accepted", "axis_field", "parse_control", "short_api", "command_handler", "program_response", "web_worker", "async_api", "api_post")
        harness = cls.directory / "actual_web.c"
        harness.write_text(PRELUDE + "\n" + "\n\n".join(extract(source, name) for name in names) + "\n" + extract(source, "error_response").replace(" error_response(", " actual_error_response(", 1) + "\n" + CASES)
        cls.binary = cls.directory / "web"
        command = shlex.split(os.environ.get("CC", "cc")) + ["-std=c11", "-O1" if SANITIZE else "-O2", "-g", "-Wall", "-Wextra", "-Werror"]
        if SANITIZE:
            command += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        # Apple's SDK marks upstream cJSON's bounded sprintf calls deprecated.
        # Keep that third-party-only accommodation out of the strict build of
        # our extracted production functions.
        dependency = cls.directory / "cjson.o"
        dep_command = command + ["-Wno-deprecated-declarations", "-I", str(cjson.parent), "-c", str(cjson), "-o", str(dependency)]
        result = subprocess.run(dep_command, cwd=cls.directory, text=True, capture_output=True, timeout=60)
        if result.returncode:
            raise AssertionError("Local cJSON dependency failed to compile:\n" + result.stdout + result.stderr)
        command += ["-I", str(cjson.parent), "-I", str(ROOT / "src/firmware/main"), str(harness), str(dependency), "-lm", "-o", str(cls.binary)]
        result = subprocess.run(command, cwd=cls.directory, text=True, capture_output=True, timeout=60)
        if result.returncode:
            raise AssertionError("Actual web C harness failed to compile:\n" + result.stdout + result.stderr)

    def run_case(self, case):
        result = subprocess.run([str(self.binary), case], cwd=self.directory, text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("checks passed", result.stdout)

    def test_missing_wrong_or_partial_admin_key_never_authenticates(self): self.run_case("auth")
    def test_actual_json_parser_rejects_malformed_depth_nul_and_transport(self): self.run_case("malformed")
    def test_strict_types_duplicate_keys_and_safe_integer_fields(self): self.run_case("fields")
    def test_control_geometry_rates_and_program_identity_have_no_raw_pdo_escape(self): self.run_case("control")
    def test_unauthenticated_routes_do_not_reach_runtime_and_stop_is_direct(self): self.run_case("routes")
    def test_async_request_has_one_owner_one_completion_and_never_queues_stop(self): self.run_case("async")
    def test_program_document_streams_bound_identity_and_original_source(self): self.run_case("program-document")
    def test_program_chunk_or_header_failure_closes_without_second_response(self): self.run_case("program-cancel")
    def test_program_cache_and_each_small_header_oom_clean_up_before_streaming(self): self.run_case("program-oom")
    def test_only_status_has_temporary_timeout_then_exact_original_restore(self): self.run_case("response-timeout")
    def test_status_socket_option_and_send_failures_free_payload_and_restore(self): self.run_case("response-failure")
    def test_status_oom_fallback_uses_same_bounded_send_and_restore(self): self.run_case("response-oom")
    def test_raw_status_partial_send_absolute_deadline_and_submillisecond_guard(self): self.run_case("response-deadline")
    def test_live_heap_calls_only_cheap_counters_and_keeps_cached_benchmark_values(self): self.run_case("live-heap")
    def test_raw_error_descriptor_and_every_response_allocation_failure_own_all_nodes(self): self.run_case("raw-diagnostic")
    def test_benchmark_and_master_diagnostic_descriptors_do_not_leak_or_return_partial_messages(self): self.run_case("benchmark-descriptor")
    def test_plan_benchmark_units_scopes_and_every_json_allocation_fail_closed(self): self.run_case("plan-benchmark")
    def test_ui_transport_snapshot_units_reason_and_oom_cleanup(self): self.run_case("ui-transport")
    def test_hosted_cpu0_boot_summary_and_explicit_task_records_are_bounded_and_oom_safe(self): self.run_case("hosted-cpu0")
    def test_master_receive_phases_are_exact_raw_signed_and_allocation_failure_safe(self): self.run_case("receive-timing")

    def test_status_always_uses_live_heap_helper_without_any_heap_walk(self):
        source = WEB.read_text()
        status = extract(source, "status_handler")
        self.assertEqual(status.count("live_heap_json()"), 1)
        for body in (status, extract(source, "live_heap_json")):
            self.assertNotIn("heap_caps_get_largest_free_block", body)
            self.assertNotIn("heap_caps_get_info", body)






if __name__ == "__main__":
    if "--sanitize" in sys.argv:
        sys.argv.remove("--sanitize")
        SANITIZE = True
    unittest.main()
