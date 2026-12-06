"""Actual WS/RPC C bodies with deterministic SDK/module boundary mocks.

No sockets, threads, credentials or hardware. Tests exercise the real dispatch,
JSON grammar/bounds, frame sender, retain/generation/release and Start reply gate.
The native command/query/program implementations have their separate real tests.
python3 tests/esp32-p4/test_ui_transport.py [--sanitize] -v
"""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SANITIZE = '--sanitize' in sys.argv
if SANITIZE:
    sys.argv.remove('--sanitize')


def extract(source, name):
    pattern = (r'(?m)^(?:static[ \t]+)?(?:const[ \t]+)?'
               r'(?:cJSON|char|bool|void|UiClient|esp_err_t|size_t|PipNcDiagnostic)[ \t*]+' +
               re.escape(name) + r'\s*\([^;{}]*?\)\s*\{')
    found = list(re.finditer(pattern, source))
    if len(found) != 1:
        raise RuntimeError(f'Expected one actual function {name}, got {len(found)}')
    start, index, depth, state = found[0].start(), found[0].end()-1, 0, 'code'
    while index < len(source):
        ch, after = source[index], source[index+1:index+2]
        if state == 'code':
            if ch == '/' and after in ('/', '*'):
                state, index = ('line' if after == '/' else 'comment'), index+1
            elif ch in ('"', "'"):
                state = ch
            elif ch == '{':
                depth += 1
            elif ch == '}':
                depth -= 1
                if not depth:
                    return start, source[start:index+1]
        elif state == 'line':
            if ch == '\n':
                state = 'code'
        elif state == 'comment':
            if ch == '*' and after == '/':
                state, index = 'code', index+1
        elif ch == '\\':
            index += 1
        elif ch == state:
            state = 'code'
        index += 1
    raise RuntimeError(f'Unterminated actual function {name}')


PRELUDE = r'''
#include "p4_ui_diagnostics.h"
#include "p4_ui_connections.h"
#include "p4_ui_commands.h"
#include "p4_message_json.h"
#include "p4_diagnostic_json.h"
#include "p4_storage_commit_json.h"
#include "p4_ui_queries.h"
#include "p4_ui_program.h"
#include "p4_hmi.h"
const uint8_t *p4_assets_version(void){static const uint8_t version[]={0,3,59};return version;}
#include "@ROOT@/src/backend/json.h"
#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#define LWIP_IPV6 1
#include <sys/time.h>
static unsigned checks,lock_depth;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);abort();}}while(0)
static unsigned log_calls;static char last_log[512];
static void mock_log(const char *tag,const char *format,...) __attribute__((format(printf,2,3)));
static void mock_log(const char *tag,const char *format,...){CHECK(!strcmp(tag,"PipNC-UI"));va_list args;va_start(args,format);vsnprintf(last_log,sizeof(last_log),format,args);va_end(args);CHECK(!strstr(last_log,"synthetic-owner"));log_calls++;}
#define ESP_LOGW(tag,...) mock_log(tag,__VA_ARGS__)
typedef int esp_err_t;
typedef void *httpd_handle_t;
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) do{(void)(p);CHECK(!lock_depth);lock_depth++;}while(0)
#define portEXIT_CRITICAL(p) do{(void)(p);CHECK(lock_depth==1);lock_depth--;}while(0)
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM -2
#define ESP_ERR_HTTPD_RESULT_TRUNC -3
#define HTTP_GET 0
#define HTTP_POST 1
#define HTTPD_WS_CLIENT_HTTP 1
#define HTTPD_WS_CLIENT_WEBSOCKET 2
#define HTTPD_WS_TYPE_TEXT 1
#define HTTPD_WS_TYPE_BINARY 2
#define HTTPD_403_FORBIDDEN 403
#define HTTPD_500_INTERNAL_SERVER_ERROR 500
#define HTTPD_SOCK_ERR_TIMEOUT -9
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_SPIRAM 2
#define MALLOC_CAP_8BIT 4
#define CONFIG_HTTPD_WS_SUPPORT 1
#define CONFIG_HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT 1
#define pdMS_TO_TICKS(ms) (ms)
static unsigned task_priority=4,delays;
static unsigned uxTaskPriorityGet(void *task){(void)task;return task_priority;}
static jmp_buf pump_exit;
static unsigned pump_loops,pump_iterations,pump_queue_calls,pump_queue_mode,pump_wake_count;
static bool pump_probe_wake;
static int64_t pump_sleep_us=25000,pump_queue_delay_us,pump_wakes[8],pump_queue_stamps[8],pump_callback_starts[8];
static void (*deferred_pump)(void *);static void *deferred_pump_arg;
static void vTaskDelay(unsigned ticks);
static esp_err_t httpd_queue_work(httpd_handle_t server,void (*work)(void *),void *arg);
static void pump_work(void *);
typedef struct {int type;bool final;size_t len;uint8_t *payload;} httpd_ws_frame_t;
typedef struct httpd_req {
 const char *uri,*input,*query,*agent;int method,socket,fd_kind;size_t content_len;
 size_t input_offset,input_chunk;unsigned recv_calls,timeout_calls,oversize_calls;
 bool origin_ok,basic_ok,fragment;httpd_handle_t handle;void *sess_ctx;void(*free_ctx)(void*);
 char status[64],type[64],body[32768];size_t body_size;unsigned chunks,fail_chunk;
    size_t binary_len;
} httpd_req_t;
static int64_t clock_us=1000000,clock_step=1;
static unsigned heap_calls,heap_fail_count,ws_close_calls,ws_send_calls,command_calls;
static unsigned query_calls,program_calls,reply_calls,program_closed_calls,command_closed_calls;
static unsigned rpc_delay_calls,rpc_chunk_calls;static int64_t rpc_chunk_delay_us,rpc_chunk_times[32];
static size_t rpc_chunk_sizes[32];static void (*rpc_delay_hook)(void);
static int last_closed_fd;static httpd_handle_t last_close_handle;
static unsigned recv_frame_calls;static bool reply_delivered,command_ok=true,query_reject;
static bool disconnect_in_query,change_generation_in_query,fail_ws_send,fail_print,fail_ack_heap;
static unsigned receive_update;static uint64_t copied_client_sequence;
static char reply_owner[33];static unsigned char wire[2U*524288U+4096U+16U];static size_t wire_size;
static unsigned bounded_calls,grow_calls,state_sent_calls,state_build_calls,native_control_calls;
static bool mock_owned;
static unsigned peer_calls,agent_calls,owned_calls;
static bool peer_known,connections_supplied;
static struct sockaddr_storage peer_address;
static void (*owned_hook)(void);
static P4UiConnections supplied_connections;
static uint64_t built_cycles,built_view;
static uint64_t state_sent_view;
static bool mutate_generation_in_send;
static void send_hook(void);
static size_t send_limit;static int64_t send_delay_us;
static unsigned socket_option_calls,select_calls,retry_send_at,retry_send_count,select_interrupts,select_timeouts;
static int retry_errno=EAGAIN,select_error;
static int64_t select_delay_us,retry_send_delay_us;
static bool invalid_send_count,zero_send;
static P4RuntimeSnapshot snapshot;
static void client_free(void *);
static void receive_hook(void);
static int64_t esp_timer_get_time(void){int64_t now=clock_us;clock_us+=clock_step;if(pump_probe_wake){CHECK(pump_wake_count<8);pump_wakes[pump_wake_count++]=now;pump_probe_wake=false;}return now;}
static void vTaskDelay(unsigned ticks){
 CHECK(!lock_depth);if(ticks==1){delays++;return;}
 if(ticks==32){rpc_delay_calls++;clock_us+=32000;if(rpc_delay_hook)rpc_delay_hook();return;}
 CHECK(ticks==25&&pump_iterations);clock_us+=pump_sleep_us;
 if(++pump_loops==pump_iterations)longjmp(pump_exit,1);
 pump_probe_wake=true;
}
static void esp_fill_random(void *out,size_t size){for(size_t i=0;i<size;i++)((unsigned char*)out)[i]=(unsigned char)i;}
static void *heap_caps_malloc(size_t size,unsigned caps){(void)caps;heap_calls++;if(heap_fail_count){heap_fail_count--;return NULL;}return malloc(size);}
static void heap_caps_free(void *p){free(p);}
static bool p4_ui_same_origin(httpd_req_t *r){return r->origin_ok;}
static bool p4_ui_observer_uri(const char *uri){const char *q=uri?strchr(uri,'?'):NULL;return q&&!strcmp(q,"?observe=1");}
static esp_err_t httpd_resp_set_status(httpd_req_t *r,const char *v){CHECK(strlen(v)<sizeof(r->status));strcpy(r->status,v);return ESP_OK;}
static esp_err_t httpd_resp_set_type(httpd_req_t *r,const char *v){CHECK(strlen(v)<sizeof(r->type));strcpy(r->type,v);return ESP_OK;}
static esp_err_t httpd_resp_set_hdr(httpd_req_t *r,const char *n,const char *v){(void)r;(void)n;(void)v;return ESP_OK;}
#define HTTPD_RESP_USE_STRLEN (-1)
static esp_err_t httpd_resp_send(httpd_req_t *r,const char *text,ssize_t length){size_t n=length<0?strlen(text):(size_t)length;CHECK(n<sizeof(r->body));memcpy(r->body,text,n);r->body[n]=0;r->body_size=n;return ESP_OK;}
static esp_err_t httpd_resp_send_chunk(httpd_req_t *r,const char *p,ssize_t n){CHECK(!lock_depth&&rpc_chunk_calls<32);rpc_chunk_times[rpc_chunk_calls]=clock_us;rpc_chunk_sizes[rpc_chunk_calls++]=(size_t)n;clock_us+=rpc_chunk_delay_us;r->chunks++;if(r->chunks==r->fail_chunk)return ESP_FAIL;CHECK(n>=0&&n<=4096);CHECK((size_t)n<sizeof(r->body)-r->body_size);if(n){memcpy(r->body+r->body_size,p,(size_t)n);r->body_size+=(size_t)n;r->body[r->body_size]=0;}return ESP_OK;}
static int httpd_req_get_hdr_value_str(httpd_req_t *r,const char *name,char *out,size_t size){if(!strcmp(name,"User-Agent")){agent_calls++;if(!r->agent)return ESP_FAIL;snprintf(out,size,"%s",r->agent);return strlen(r->agent)>=size?ESP_ERR_HTTPD_RESULT_TRUNC:ESP_OK;}CHECK(!strcmp(name,"X-PipNC-Session"));if(!r->query||strlen(r->query)>=size)return ESP_FAIL;strcpy(out,r->query);return ESP_OK;}
static int mock_getpeername(int fd,struct sockaddr *out,socklen_t *size){(void)fd;CHECK(!lock_depth);peer_calls++;if(!peer_known){errno=ENOTCONN;return -1;}CHECK(*size>=sizeof(peer_address));memcpy(out,&peer_address,sizeof(peer_address));*size=sizeof(peer_address);return 0;}
#define getpeername mock_getpeername
bool p4_runtime_owned(const char *token){CHECK(!lock_depth);owned_calls++;if(owned_hook)owned_hook();return mock_owned&&!strcmp(token,"synthetic-owner");}
static int httpd_req_recv(httpd_req_t *r,char *out,size_t size){r->recv_calls++;if(receive_update)receive_hook();if(r->timeout_calls){r->timeout_calls--;return HTTPD_SOCK_ERR_TIMEOUT;}if(r->oversize_calls){r->oversize_calls--;return (int)size+1;}size_t len=r->binary_len?r->binary_len:strlen(r->input);if(r->input_offset>=len)return 0;size_t n=len-r->input_offset;if(n>size)n=size;if(r->input_chunk&&n>r->input_chunk)n=r->input_chunk;memcpy(out,r->input+r->input_offset,n);r->input_offset+=n;return (int)n;}
static int httpd_req_to_sockfd(httpd_req_t *r){return r->socket;}
static int httpd_ws_get_fd_info(httpd_handle_t h,int fd){(void)h;(void)fd;return snapshot.master.state;}
static esp_err_t httpd_ws_recv_frame(httpd_req_t *r,httpd_ws_frame_t *frame,size_t capacity){recv_frame_calls++;frame->type=r->binary_len?HTTPD_WS_TYPE_BINARY:HTTPD_WS_TYPE_TEXT;frame->final=!r->fragment;frame->len=r->binary_len?r->binary_len:strlen(r->input);if(!capacity)return ESP_OK;CHECK(capacity>=frame->len);memcpy(frame->payload,r->input,frame->len);return ESP_OK;}
int mock_getsockopt(int fd,int level,int option,void *out,socklen_t *length){(void)fd;(void)level;(void)option;(void)out;(void)length;socket_option_calls++;errno=EINVAL;return -1;}
int mock_setsockopt(int fd,int level,int option,const void *value,socklen_t length){(void)fd;(void)level;(void)option;(void)value;(void)length;socket_option_calls++;errno=EINVAL;return -1;}
#define getsockopt mock_getsockopt
#define setsockopt mock_setsockopt
static int mock_select(int nfds,fd_set *reads,fd_set *writes,fd_set *errors,struct timeval *wait){
 CHECK(nfds==8&&!reads&&writes&&!errors&&FD_ISSET(7,writes)&&wait&&wait->tv_sec==0&&wait->tv_usec>0&&wait->tv_usec<=10000);
 select_calls++;clock_us+=select_delay_us;
 if(select_error){errno=select_error;return -1;}
 if(select_interrupts){select_interrupts--;errno=EINTR;return -1;}
 if(select_timeouts){select_timeouts--;clock_us+=wait->tv_usec;FD_ZERO(writes);return 0;}
 return 1;
}
#define select mock_select
static int httpd_socket_send(httpd_handle_t server,int fd,const char *p,size_t n,int flags){
 (void)server;(void)fd;CHECK(flags==MSG_DONTWAIT);ws_send_calls++;if(mutate_generation_in_send)send_hook();
 if(fail_ws_send){errno=EPIPE;return -1;}
 if(ws_send_calls>=retry_send_at&&retry_send_count){retry_send_count--;errno=retry_errno;clock_us+=retry_send_delay_us;return HTTPD_SOCK_ERR_TIMEOUT;}
 if(invalid_send_count)return (int)n+1;if(zero_send)return 0;
 if(send_limit&&n>send_limit)n=send_limit;CHECK(n<=sizeof(wire)-wire_size);memcpy(wire+wire_size,p,n);wire_size+=n;clock_us+=send_delay_us;return (int)n;
}
static esp_err_t httpd_sess_trigger_close(httpd_handle_t h,int socket){CHECK(!lock_depth);last_close_handle=h;last_closed_fd=socket;ws_close_calls++;return ESP_OK;}
static esp_err_t httpd_sess_update_lru_counter(httpd_handle_t h,int socket){(void)h;(void)socket;return ESP_OK;}
/* Codec parity is tested against the actual writer by test_program.c. This
 * transport boundary keeps independent serialization-failure injection. */
static void *printed_pointer;static unsigned printed_frees;
char *native_program_json_print_precise(const cJSON *value){grow_calls++;printed_pointer=fail_print?NULL:cJSON_PrintUnformatted(value);return printed_pointer;}
static void tracked_cjson_free(void *pointer){if(pointer&&pointer==printed_pointer){printed_frees++;printed_pointer=NULL;}cJSON_free(pointer);}
bool native_program_json_write_precise(const cJSON *value,char *buffer,size_t capacity,size_t *written){
 bounded_calls++;if(written)*written=0;if(buffer&&capacity)buffer[0]=0;
 if(fail_print||!buffer||!capacity)return false;char *text=cJSON_PrintUnformatted(value);if(!text)return false;
 size_t size=strlen(text);bool ok=size<capacity;if(ok){memcpy(buffer,text,size+1);if(written)*written=size;}cJSON_free(text);return ok;
}
#define cJSON_free tracked_cjson_free
void p4_runtime_snapshot(P4RuntimeSnapshot *out){*out=snapshot;}
bool p4_runtime_machine(P4MachineSettings *out){memset(out,0,sizeof(*out));return true;}
void p4_ui_commands_state_sent(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t view_id){CHECK(s&&r&&lock_depth==1);state_sent_calls++;state_sent_view=view_id;}
void p4_ui_commands_tick(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now){(void)s;(void)r;(void)now;CHECK(lock_depth==1);}
bool p4_ui_commands_owned(const P4UiSession *s){return mock_owned&&s->owner_token[0]&&!s->observer;}
void p4_ui_commands_grant(P4UiSession *s,const uint8_t bytes[16],uint64_t now,char out[33]){(void)s;(void)bytes;(void)now;CHECK(lock_depth==1);memset(out,'b',32);out[32]=0;}
void p4_ui_program_tick(P4UiSubmitFn submit,uint64_t now){(void)now;CHECK(submit&&!lock_depth);}
bool p4_ui_program_project(cJSON *program,const P4UiSession *session){CHECK(program&&session&&!lock_depth);return true;}
static unsigned module_payload_size;
static bool fail_state_build;
cJSON *p4_ui_state(const P4RuntimeSnapshot *r,const P4MachineSettings *m,const P4UiSession *s,uint64_t seq,uint64_t now,const char *ticket){(void)m;(void)now;(void)ticket;CHECK(!lock_depth);clock_us+=37;state_build_calls++;built_cycles=r->master.cycles;built_view=s->view_id;if(fail_state_build)return NULL;char text[256];snprintf(text,sizeof(text),"{\"type\":\"state\",\"seq\":%llu,\"controller\":{\"epoch\":\"p4-%016llx\"},\"program\":{}}",(unsigned long long)seq,(unsigned long long)r->controller_epoch);return cJSON_Parse(text);}
cJSON *p4_ui_state_with_connections(const P4RuntimeSnapshot *r,const P4MachineSettings *m,const P4UiSession *s,uint64_t seq,uint64_t now,const char *ticket,const P4UiConnections *connections){connections_supplied=connections!=NULL;if(connections)supplied_connections=*connections;return p4_ui_state(r,m,s,seq,now,ticket);}
cJSON *p4_ui_hmi_state(const P4RuntimeSnapshot *r,const P4MachineSettings *m,const P4UiSession *s,uint64_t seq,uint64_t now,const char *ticket,const P4UiConnections *connections,P4HmiStatus *status){
    memset(status,0,sizeof(*status));return p4_ui_state_with_connections(r,m,s,seq,now,ticket,connections);
}
bool p4_runtime_control(const char *token,uint64_t seq,const P4ControlRequest *request,bool renew,bool release,PipNcDiagnostic *error){(void)token;(void)seq;(void)request;(void)renew;(void)release;(void)error;native_control_calls++;CHECK(lock_depth==1);return true;}
void p4_ui_commands_init(P4UiSession *s,bool auth,bool observe,uint64_t epoch){CHECK(lock_depth==1);memset(s,0,sizeof(*s));s->authenticated=auth;s->observer=observe;s->epoch=epoch;}
void p4_ui_commands_epoch(uint64_t epoch,char out[33]){snprintf(out,33,"p4-%016"PRIx64,epoch);}
bool p4_ui_commands_bulk(const cJSON *j){const cJSON *v=cJSON_GetObjectItemCaseSensitive(j,"action");return cJSON_IsString(v)&&!strcmp(v->valuestring,"slot_store");}
bool p4_ui_commands_handle(P4UiSession *s,const cJSON *j,uint64_t now,PipNcDiagnostic *error){(void)now;command_calls++;CHECK(s);const cJSON *type=cJSON_GetObjectItemCaseSensitive(j,"type");if(command_ok&&cJSON_IsString(type)&&!strcmp(type->valuestring,"ready"))s->ready=true;copied_client_sequence=s->client_sequence;if(fail_ack_heap)fail_print=true;if(!command_ok&&error)pipnc_diagnostic_fail(error,PIPNC_DIAG_UI_TRANSPORT_22214);return command_ok;}
bool p4_ui_commands_handle_result(P4UiSession *s,const cJSON *j,uint64_t now,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);bool ok=p4_ui_commands_handle(s,j,now,error);if(ok&&commit)commit->committed=true;return ok;
}

void p4_ui_commands_close(P4UiSession *s){CHECK(lock_depth==1);command_closed_calls++;s->ready=false;s->owner_token[0]=0;}
void p4_ui_program_closed(const char *owner){CHECK(!lock_depth);CHECK(owner);program_closed_calls++;}
void p4_ui_program_reply(const char *owner,bool delivered){CHECK(!lock_depth);reply_calls++;reply_delivered=delivered;snprintf(reply_owner,sizeof(reply_owner),"%s",owner);}
bool p4_ui_query_handles(const char *action){return !strcmp(action,"settings_read")||!strcmp(action,"settings_save");}
bool p4_ui_program_handles(const char *action){return !strcmp(action,"program_start")||!strcmp(action,"program_read");}
@GLOBALS@
static esp_err_t httpd_queue_work(httpd_handle_t server,void (*work)(void *),void *arg){
 CHECK(!lock_depth&&server==ui_server&&work==pump_work&&!arg&&atomic_load(&pump_pending));
 CHECK(pump_queue_calls<8);const unsigned index=pump_queue_calls++;pump_queue_stamps[index]=pump_queued_us;
 clock_us+=pump_queue_delay_us;
 if(pump_queue_mode==2)return ESP_FAIL;
 if(pump_queue_mode==1){CHECK(!deferred_pump);deferred_pump=work;deferred_pump_arg=arg;return ESP_OK;}
 pump_callback_starts[index]=clock_us;work(arg);return ESP_OK;
}
static void send_hook(void){clients[0].generation++;mutate_generation_in_send=false;}
static void receive_hook(void){if(receive_update==1)clients[0].session.client_sequence=9;else if(receive_update==2)clients[0].session.epoch++;receive_update=0;}
static cJSON *module_reply(const P4UiSession *s,PipNcDiagnostic *error){
 CHECK(!lock_depth);CHECK(s);if(disconnect_in_query)client_free(&clients[0]);if(change_generation_in_query)clients[0].generation++;
 if(query_reject){pipnc_diagnostic_fail(error,PIPNC_DIAG_UI_TRANSPORT_22214);return NULL;}cJSON *o=cJSON_CreateObject();CHECK(o&&cJSON_AddBoolToObject(o,"accepted",true));
 if(module_payload_size){char *value=malloc(module_payload_size+1);CHECK(value);memset(value,'x',module_payload_size);value[module_payload_size]=0;CHECK(cJSON_AddStringToObject(o,"payload",value));free(value);}return o;
}
cJSON *p4_ui_query(const P4UiSession *s,const char *action,const cJSON *data,PipNcDiagnostic *error){(void)action;CHECK(cJSON_IsObject(data));query_calls++;return module_reply(s,error);}
cJSON *p4_ui_program_request(const P4UiSession *s,const char *action,const cJSON *data,P4UiSubmitFn submit,PipNcDiagnostic *error){(void)action;CHECK(cJSON_IsObject(data));CHECK(submit);program_calls++;return module_reply(s,error);}
static bool copy_request_session(UiClient *,unsigned,P4UiSession *,const cJSON *,PipNcDiagnostic *);
@FUNCTIONS@
'''

TESTS = r'''
static UiClient storage[UI_CLIENTS];
static unsigned char scratch[UI_SEND_BYTES+UI_SEND_HEADER];
static void setup(void){memset(storage,0,sizeof(storage));clients=storage;ws_scratch=scratch;ui_server=(void*)1;snapshot.controller_epoch=23;snapshot.master.state=HTTPD_WS_CLIENT_WEBSOCKET;}
static httpd_req_t request(const char *body){httpd_req_t r={0};r.method=HTTP_POST;r.handle=ui_server;r.uri="/api/ui-request";r.socket=7;r.origin_ok=true;r.input=body;r.content_len=(int)strlen(body);return r;}
static void connect_client(bool observer){httpd_req_t r=request("");r.method=HTTP_GET;r.uri=observer?"/ws?observe=1":"/ws";CHECK(p4_ui_ws_handler(&r)==ESP_OK);CHECK(r.sess_ctx==&clients[0]&&r.free_ctx==client_free);CHECK(clients[0].active&&clients[0].references==1);CHECK(!clients[0].session.ready&&!clients[0].session.owner_token[0]);clients[0].session.ready=true;if(!observer)strcpy(clients[0].session.owner_token,"synthetic-owner");}
static bool ack(UiClient *client,uint64_t seq,uint64_t epoch){char text[256];snprintf(text,sizeof(text),"{\"type\":\"state_ack\",\"seq\":%llu,\"controller_epoch\":\"p4-%016llx\"}",(unsigned long long)seq,(unsigned long long)epoch);cJSON *message=cJSON_Parse(text);CHECK(message);bool ok=accept_state_ack(client,message);cJSON_Delete(message);return ok;}
static const char *read_json="{\"type\":\"request\",\"id\":\"r1\",\"action\":\"settings_read\",\"controller_epoch\":\"p4-0000000000000017\",\"data\":{}}";
static const char *start_json="{\"type\":\"request\",\"id\":\"r2\",\"action\":\"program_start\",\"controller_epoch\":\"p4-0000000000000017\",\"data\":{}}";
static void test_session(void){
 setup();snapshot.master.state=HTTPD_WS_CLIENT_HTTP;httpd_req_t r=request("");r.method=HTTP_GET;r.uri="/ws";CHECK(p4_ui_ws_handler(&r)==ESP_FAIL);CHECK(!clients[0].active&&!r.sess_ctx);snapshot.master.state=HTTPD_WS_CLIENT_WEBSOCKET;
 connect_client(false);CHECK(clients[0].session.authenticated&&!clients[0].session.observer);unsigned gen=clients[0].generation;client_free(&clients[0]);CHECK(!clients[0].active&&!clients[0].references);CHECK(command_closed_calls==1&&program_closed_calls==1);connect_client(true);CHECK(clients[0].generation>gen&&clients[0].session.observer&&!clients[0].session.authenticated);
}
static void test_barrier(void){
 setup();connect_client(false);httpd_req_t r=request("{\"type\":\"request\",\"id\":\"barrier\",\"action\":\"state_barrier\",\"controller_epoch\":\"p4-0000000000000017\"}");r.sess_ctx=&clients[0];CHECK(p4_ui_ws_handler(&r)==ESP_OK);CHECK(wire_size>2&&wire[0]==0x81);cJSON *j=cJSON_Parse((char*)wire+2);CHECK(j);CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"ok")));CHECK(!strcmp(cJSON_GetObjectItemCaseSensitive(j,"id")->valuestring,"barrier"));cJSON_Delete(j);
 CHECK(!query_calls&&!program_calls&&!command_calls&&!heap_calls);
}
static void test_rpc_guards(void){
 setup();connect_client(false);httpd_req_t r=request(read_json);r.query=clients[0].query_token;r.origin_ok=false;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(!strcmp(r.status,"403 Forbidden")&&!query_calls&&clients[0].references==1);
 r=request(read_json);r.query="wrong";CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(!strcmp(r.status,"403 Forbidden")&&!query_calls);
 r=request(read_json);CHECK(!r.basic_ok);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(query_calls==1&&!*r.status&&clients[0].references==1);
 r=request(read_json);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(query_calls==2&&clients[0].references==1);cJSON *j=cJSON_Parse(r.body);CHECK(j&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"ok")));cJSON_Delete(j);
}
static void test_observer_rpc(void){setup();connect_client(true);httpd_req_t r=request(read_json);r.query=clients[0].query_token;r.basic_ok=false;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(query_calls==1&&clients[0].references==1);CHECK(!command_calls&&!program_calls);}
static void test_start_reply(void){setup();connect_client(false);httpd_req_t r=request(start_json);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(program_calls==1&&reply_calls==1&&reply_delivered&&!strcmp(reply_owner,"synthetic-owner"));CHECK(clients[0].references==1);}
static void test_lost_reply(void){setup();connect_client(false);httpd_req_t r=request(start_json);r.query=clients[0].query_token;r.fail_chunk=1;CHECK(p4_ui_rpc(&r)==ESP_FAIL);CHECK(program_calls==1&&reply_calls==1&&!reply_delivered);CHECK(clients[0].references==1);}
static void test_lost_reply_serialization(void){setup();connect_client(false);fail_print=true;httpd_req_t r=request(start_json);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_FAIL);CHECK(program_calls==1&&reply_calls==1&&!reply_delivered);CHECK(clients[0].references==1);}
static void test_lost_reply_terminator(void){setup();connect_client(false);httpd_req_t r=request(start_json);r.query=clients[0].query_token;r.fail_chunk=2;CHECK(p4_ui_rpc(&r)==ESP_FAIL);CHECK(program_calls==1&&reply_calls==1&&!reply_delivered);CHECK(clients[0].references==1);}
static void test_close_during_rpc(void){setup();connect_client(false);disconnect_in_query=true;httpd_req_t r=request(start_json);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(reply_calls==1&&!reply_delivered);CHECK(!clients[0].active&&!clients[0].references);CHECK(command_closed_calls==1&&program_closed_calls==1);CHECK(!strncmp(r.status,"409",3));}
static void test_generation(void){setup();connect_client(false);change_generation_in_query=true;httpd_req_t r=request(start_json);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(reply_calls==1&&!reply_delivered);CHECK(clients[0].references==1);CHECK(!strncmp(r.status,"409",3));}
static void test_receive(void){
 setup();connect_client(false);httpd_req_t r=request(read_json);r.query=clients[0].query_token;r.input_chunk=3;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(query_calls==1&&r.recv_calls>1&&clients[0].references==1);
 r=request(read_json);r.query=clients[0].query_token;r.oversize_calls=1;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(query_calls==1&&clients[0].references==1&&!strncmp(r.status,"409",3));
 r=request(read_json);r.query=clients[0].query_token;r.timeout_calls=3;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(query_calls==1&&r.recv_calls==3&&clients[0].references==1);
}
static void test_json_bounds(void){
 const char *bad[]={"{\"x\":1,\"x\":2}","{\"n\":01}","{\"n\":1.}","{\"n\":1e}","{\"x\":\"\\u0000\"}"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){cJSON *j=parse_message(bad[i],strlen(bad[i]));CHECK(!j);}
 char huge[8192];size_t used=0;huge[used++]='{';for(unsigned i=0;i<129;i++)used+=(size_t)snprintf(huge+used,sizeof(huge)-used,"%s\"k%u\":0",i?",":"",i);huge[used++]='}';huge[used]=0;CHECK(!parse_message(huge,used));
 const char *valid="{\"x\":0}";cJSON *j=parse_message(valid,strlen(valid));CHECK(j&&delays==0);cJSON_Delete(j);task_priority=3;j=parse_message(valid,strlen(valid));CHECK(j&&delays>0);cJSON_Delete(j);
}
static void test_bulk_id_reservation(void){setup();connect_client(false);clients[0].session.client_sequence=3;const char *bulk="{\"type\":\"command\",\"id\":5,\"action\":\"slot_store\"}";httpd_req_t r=request(bulk);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(command_calls==1&&copied_client_sequence==3&&clients[0].session.client_sequence==5&&clients[0].references==1);r=request(bulk);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(command_calls==1&&clients[0].session.client_sequence==5&&!strncmp(r.status,"409",3));}
static void test_newer_ws_id_during_upload(void){setup();connect_client(false);clients[0].session.client_sequence=3;receive_update=1;httpd_req_t r=request("{\"type\":\"command\",\"id\":7,\"action\":\"slot_store\"}");r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(!command_calls&&clients[0].session.client_sequence==9&&!strncmp(r.status,"409",3));}
static void test_epoch_during_upload(void){setup();connect_client(false);receive_update=2;httpd_req_t r=request(read_json);r.query=clients[0].query_token;CHECK(p4_ui_rpc(&r)==ESP_OK);CHECK(!query_calls&&clients[0].references==1);cJSON *j=cJSON_Parse(r.body);CHECK(j&&cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j,"ok")));cJSON_Delete(j);}
static void test_fragment(void){setup();connect_client(false);httpd_req_t r=request("{\"type\":\"command\",\"id\":1,\"action\":\"home\"}");r.sess_ctx=&clients[0];r.fragment=true;CHECK(p4_ui_ws_handler(&r)==ESP_FAIL);CHECK(!command_calls&&recv_frame_calls==1);}
static void test_ws_ack_oom(void){setup();connect_client(false);fail_ack_heap=true;httpd_req_t r=request("{\"type\":\"command\",\"id\":1,\"action\":\"home\"}");r.sess_ctx=&clients[0];esp_err_t result=p4_ui_ws_handler(&r);CHECK(command_calls==1);CHECK(result==ESP_FAIL||ws_close_calls==1);CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SERIALIZE&&ui_diagnostics.failures==1);}
static void test_ws_closed_socket(void){setup();connect_client(false);snapshot.master.state=HTTPD_WS_CLIENT_HTTP;CHECK(!send_ws_text(&clients[0],"{}",2,P4_UI_MESSAGE_UNKNOWN));CHECK(ws_send_calls==0&&wire_size==0);CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_WRONG_FD&&ui_diagnostics.failures==1&&!ui_diagnostics.send_failures);}
static void test_partial_send_deadline(void){setup();connect_client(false);char payload[8089];memset(payload,'x',sizeof(payload));send_limit=7196;send_delay_us=100000;CHECK(!send_ws_text(&clients[0],payload,sizeof(payload),P4_UI_MESSAGE_STATE));CHECK(ws_send_calls==1&&wire_size==7196&&ws_close_calls==1);CHECK(!socket_option_calls);CHECK(log_calls==1&&strstr(last_log,"WS send closed")&&strstr(last_log,"7196/8093 bytes"));CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_DEADLINE&&ui_diagnostics.send_failures==1);CHECK(ui_diagnostics.last_failure_sent_bytes==7196&&ui_diagnostics.last_failure_total_bytes==8093&&ui_diagnostics.last_failure_kind==P4_UI_MESSAGE_STATE&&ui_diagnostics.last_failure_role==P4_UI_ROLE_OPERATOR&&ui_diagnostics.last_failure_fd==7);}
static void test_complete_send_after_deadline(void){
 setup();connect_client(false);char payload[8089];memset(payload,'x',sizeof(payload));send_delay_us=100000;
 CHECK(send_ws_text(&clients[0],payload,sizeof(payload),P4_UI_MESSAGE_STATE));
 CHECK(ws_send_calls==1&&wire_size==8093&&!ws_close_calls&&!socket_option_calls&&!log_calls);
 CHECK(ui_diagnostics.frames_sent==1&&ui_diagnostics.send_last_us>=100000&&ui_diagnostics.send_failures==0);
 setup();connect_client(false);send_delay_us=100000;
 CHECK(!send_ws_text(&clients[0],payload,sizeof(payload),P4_UI_MESSAGE_ACK));
 CHECK(ws_close_calls==1&&ui_diagnostics.last_failure_kind==P4_UI_MESSAGE_ACK);
}
static void test_state_backpressure_skips_only_unsent_snapshot(void){
 setup();connect_client(false);retry_send_count=1;pump_work(NULL);
 CHECK(ws_send_calls==1&&!wire_size&&!select_calls&&!ws_close_calls&&!clients[0].send_failed);
 CHECK(state_build_calls==1&&!state_sent_calls&&!clients[0].pending_state_sequence);
 CHECK(ui_diagnostics.states_skipped==1&&!ui_diagnostics.send_failures&&!ui_diagnostics.failures);
 const uint64_t retry=clients[0].retry_state_after_us;
 clock_us=(int64_t)retry-1000;pump_work(NULL);CHECK(state_build_calls==1);
 clock_us=(int64_t)retry;pump_work(NULL);
 CHECK(state_build_calls==2&&state_sent_calls==1&&clients[0].pending_state_sequence==2);
 CHECK(!ws_close_calls&&ui_diagnostics.frames_sent==1);
}
static void test_ws_send_failure(void){setup();connect_client(false);fail_ws_send=true;httpd_req_t r=request("{\"type\":\"command\",\"id\":1,\"action\":\"home\"}");r.sess_ctx=&clients[0];CHECK(p4_ui_ws_handler(&r)==ESP_FAIL);CHECK(command_calls==1&&ws_close_calls==1);}
static void test_scratch_fresh_values(void){
 setup();connect_client(false);unsigned before=heap_calls;
 cJSON *message=cJSON_Parse("{\"seq\":1,\"controller\":{\"epoch\":\"old\",\"request_token\":\"client-one\"},\"can_control\":true}");CHECK(message);
 CHECK(send_ws(&clients[0],message));CHECK(bounded_calls==1&&!grow_calls&&heap_calls==before);
 CHECK(wire[0]==0x81&&wire[1]<126&&strstr((char*)wire+2,"client-one"));
 wire_size=0;memset(wire,0,sizeof(wire));clients[1]=(UiClient){.active=true,.socket=8,.generation=9};
 message=cJSON_Parse("{\"seq\":2,\"controller\":{\"epoch\":\"new\",\"request_token\":\"client-two\"},\"can_control\":false}");CHECK(message);
 CHECK(send_ws(&clients[1],message));CHECK(bounded_calls==2&&!grow_calls&&heap_calls==before);
 CHECK(strstr((char*)wire+2,"client-two")&&!strstr((char*)wire+2,"client-one")&&strstr((char*)wire+2,"false"));
 wire_size=0;message=cJSON_Parse("{\"seq\":3}");CHECK(message);CHECK(send_ws(&clients[1],message));
 CHECK(wire_size==11&&wire[1]==9&&!memcmp(wire+2,"{\"seq\":3}",9)&&bounded_calls==3&&!grow_calls&&heap_calls==before);
}
static void test_header_boundaries(void){
 setup();connect_client(false);const size_t sizes[]={0,1,125,126,65535,65536,UI_RPC_MAX};
 for(unsigned i=0;i<sizeof(sizes)/sizeof(*sizes);i++){
  size_t n=sizes[i],h=n<126?2:n<=65535?4:10;char *payload=malloc(n+1);CHECK(payload);memset(payload,'q',n);payload[n]=0;
  wire_size=0;CHECK(send_ws_text(&clients[0],payload,n,P4_UI_MESSAGE_UNKNOWN));CHECK(wire_size==n+h&&wire[0]==0x81);
  if(h==2)CHECK(wire[1]==n);
  else if(h==4)CHECK(wire[1]==126&&((size_t)wire[2]<<8|wire[3])==n);
  else{uint64_t length=0;for(unsigned j=0;j<8;j++)length=length<<8|wire[2+j];CHECK(wire[1]==127&&length==n);}
  CHECK(!memcmp(wire+h,payload,n));free(payload);
 }
 unsigned before=ws_send_calls;CHECK(!send_ws_text(&clients[0],"",UI_RPC_MAX+1,P4_UI_MESSAGE_UNKNOWN)&&ws_send_calls==before);
}
static void test_large_reply_fallback(void){
 setup();connect_client(false);send_limit=16384;char *value=malloc(70001);CHECK(value);memset(value,'a',70000);value[70000]=0;
 cJSON *message=cJSON_CreateObject();CHECK(message&&cJSON_AddStringToObject(message,"source",value));char *expected=cJSON_PrintUnformatted(message);CHECK(expected);
 CHECK(send_ws(&clients[0],message));CHECK(bounded_calls==1&&grow_calls==1&&heap_calls==1&&wire[1]==127&&ws_send_calls==5);
 CHECK(wire_size==strlen(expected)+10&&!memcmp(wire+10,expected,strlen(expected)));cJSON_free(expected);free(value);
}
static void test_partial_scratch_never_replayed(void){
 setup();connect_client(false);send_limit=12;send_delay_us=100000;
 cJSON *message=cJSON_Parse("{\"seq\":1,\"state\":\"partial\"}");CHECK(message);CHECK(!send_ws(&clients[0],message));
 CHECK(clients[0].send_failed&&ws_close_calls==1&&wire_size==12);
 unsigned sends=ws_send_calls;size_t old_size=wire_size;send_limit=0;send_delay_us=0;
 message=cJSON_Parse("{\"seq\":2}");CHECK(message);CHECK(!send_ws(&clients[0],message));CHECK(ws_send_calls==sends&&wire_size==old_size);
 CHECK(!send_ws_text(&clients[0],"{}",2,P4_UI_MESSAGE_UNKNOWN)&&ws_send_calls==sends);
 /* The synchronous send returned; another healthy connection may reuse the
  * scratch, while the broken connection remains irrevocably write-closed. */
 clients[1]=(UiClient){.active=true,.socket=8,.generation=3};wire_size=0;memset(wire,0,sizeof(wire));
 message=cJSON_Parse("{\"seq\":7,\"state\":\"fresh\"}");CHECK(message);CHECK(send_ws(&clients[1],message));
 CHECK(strstr((char*)wire+2,"fresh")&&!strstr((char*)wire+2,"partial")&&clients[0].send_failed);
}
static void test_stale_and_fallback_oom(void){
 setup();connect_client(false);clients[0].active=false;cJSON *message=cJSON_CreateObject();CHECK(message);CHECK(!send_ws(&clients[0],message)&&!bounded_calls&&!grow_calls&&!ws_send_calls);
 clients[0].active=true;char *value=malloc(UI_SEND_BYTES+100);CHECK(value);memset(value,'x',UI_SEND_BYTES+99);value[UI_SEND_BYTES+99]=0;
 message=cJSON_CreateString(value);CHECK(message);heap_fail_count=2;CHECK(!send_ws(&clients[0],message));CHECK(clients[0].send_failed&&ws_close_calls==1&&!ws_send_calls);CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_OOM&&ui_diagnostics.failures==1);free(value);
}
static void test_nonblocking_partial_recovery(void){
 setup();connect_client(false);send_limit=5;retry_send_at=2;retry_send_count=1;
 const char *json="{\"seq\":1,\"state\":\"partial-then-ready\"}";cJSON *message=cJSON_Parse(json);CHECK(message);
 CHECK(send_ws(&clients[0],message)&&select_calls==1&&ws_send_calls>3&&!ws_close_calls&&!socket_option_calls);
 CHECK(wire_size==strlen(json)+2&&wire[1]==strlen(json)&&!memcmp(wire+2,json,strlen(json))&&ui_diagnostics.frames_sent==1&&!ui_diagnostics.failures);
}
static void test_nonblocking_no_socket_options(void){
 setup();connect_client(false);CHECK(send_ws(&clients[0],cJSON_CreateObject()));CHECK(!socket_option_calls&&!select_calls&&ws_send_calls==1);
}
static void test_nonblocking_retry_errors(void){
 setup();connect_client(false);const int errors[]={EAGAIN,EWOULDBLOCK,EINTR};
 for(unsigned i=0;i<sizeof(errors)/sizeof(*errors);i++){
  wire_size=0;unsigned before=select_calls;retry_send_at=ws_send_calls+1;retry_send_count=2;retry_errno=errors[i];select_interrupts=1;
  CHECK(send_ws(&clients[0],cJSON_CreateObject()));CHECK(select_calls==before+2&&wire_size==4&&!memcmp(wire,"\x81\x02{}",4)&&!socket_option_calls&&!ws_close_calls);
 }
 CHECK(ui_diagnostics.frames_sent==3&&!ui_diagnostics.failures);
}
static void test_nonblocking_select_timeout(void){
 setup();connect_client(false);retry_send_count=1000;select_timeouts=1000;int64_t began=clock_us;
 CHECK(!send_ws(&clients[0],cJSON_CreateObject()));CHECK(select_calls>1&&ws_send_calls>1&&ws_close_calls==1&&!wire_size&&!socket_option_calls);
 CHECK(clock_us-began>=100000&&clock_us-began<102000&&ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_DEADLINE&&clients[0].send_failed);
}
static void test_nonblocking_select_fatal(void){
 setup();connect_client(false);retry_send_count=1;select_error=EBADF;
 CHECK(!send_ws(&clients[0],cJSON_CreateObject()));CHECK(select_calls==1&&ws_send_calls==1&&ws_close_calls==1&&!wire_size&&!socket_option_calls);
 CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_SEND&&ui_diagnostics.last_failure_error==EBADF);
}
static void test_nonblocking_select_late(void){
 setup();connect_client(false);retry_send_count=1;select_delay_us=100000;
 CHECK(!send_ws(&clients[0],cJSON_CreateObject()));CHECK(select_calls==1&&ws_send_calls==1&&ws_close_calls==1&&!wire_size&&!socket_option_calls);
 CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_DEADLINE&&ui_diagnostics.send_last_us>=100000);
}
static void test_nonblocking_invalid_return(void){
 setup();connect_client(false);invalid_send_count=true;
 CHECK(!send_ws(&clients[0],cJSON_CreateObject()));CHECK(ws_send_calls==1&&!select_calls&&!wire_size&&ws_close_calls==1&&!socket_option_calls);
 CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_SEND&&ui_diagnostics.last_failure_error==EIO);
}
static void test_nonblocking_zero_return(void){
 setup();connect_client(false);zero_send=true;
 CHECK(!send_ws(&clients[0],cJSON_CreateObject()));CHECK(ws_send_calls==1&&!select_calls&&!wire_size&&ws_close_calls==1&&!socket_option_calls);
 CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_SEND&&ui_diagnostics.last_failure_error==0);
}
static void test_nonblocking_retry_late(void){
 setup();connect_client(false);retry_send_count=1;retry_send_delay_us=100000;
 CHECK(!send_ws(&clients[0],cJSON_CreateObject()));CHECK(ws_send_calls==1&&!select_calls&&!wire_size&&ws_close_calls==1&&!socket_option_calls);
 CHECK(ui_diagnostics.last_failure_reason==P4_UI_REASON_SOCKET_DEADLINE&&ui_diagnostics.send_last_us>=100000);
}

/* Execute the actual infinite producer loop for bounded, clocked SDK wakes.
 * The boundary mocks observe callback entry and queued timestamps; they do not
 * calculate or copy the production instrumentation. */
static void run_pump(unsigned iterations){
 pump_iterations=iterations;pump_loops=0;pump_probe_wake=true;
 if(!setjmp(pump_exit))pump_task(NULL);
 CHECK(pump_loops==iterations&&!lock_depth);
}

static cJSON *rpc_payload(size_t bytes){
 char *value=malloc(bytes+1);CHECK(value);memset(value,'x',bytes);value[bytes]=0;
 if(bytes>4090)memcpy(value+4080,"\xc3\xa4\xf0\x9f\x98\x80\\\"\n",9);
 cJSON *message=cJSON_CreateObject();CHECK(message&&cJSON_AddStringToObject(message,"source",value));free(value);return message;
}
static void test_rpc_pacing_bytes(void){
 setup();const size_t sizes[]={0,4083,4084,9000};
 for(unsigned i=0;i<sizeof(sizes)/sizeof(*sizes);i++){
  cJSON *message=rpc_payload(sizes[i]);char *expected=cJSON_PrintUnformatted(message);CHECK(expected);
  const size_t length=strlen(expected),chunks=(length+4095)/4096;
  if(sizes[i]>4090)CHECK((unsigned char)expected[4095]==0x98&&(unsigned char)expected[4096]==0x80);
  httpd_req_t r=request("");unsigned delays_before=rpc_delay_calls,freed=printed_frees,before=rpc_chunk_calls;
  CHECK(send_rpc(&r,message)==ESP_OK&&r.chunks==chunks+1&&r.body_size==length&&!strcmp(r.body,expected));
  CHECK(rpc_delay_calls-delays_before==chunks-1&&printed_frees==freed+1&&!printed_pointer&&!ws_close_calls);
  for(size_t n=0;n<chunks;n++){
   CHECK(rpc_chunk_sizes[before+n]==(n+1<chunks?4096:length-n*4096));
   if(n)CHECK(rpc_chunk_times[before+n]-rpc_chunk_times[before+n-1]>=32000);
  }
  CHECK(!rpc_chunk_sizes[before+chunks]);cJSON_free(expected);
 }
 CHECK(!ws_send_calls&&!reply_calls&&!native_control_calls);
}
static void test_rpc_pacing_no_catchup(void){
 setup();rpc_chunk_delay_us=45000;httpd_req_t r=request("");
 CHECK(send_rpc(&r,rpc_payload(9000))==ESP_OK&&r.chunks==4&&rpc_delay_calls==2);
 CHECK(rpc_chunk_times[1]-rpc_chunk_times[0]==77000&&rpc_chunk_times[2]-rpc_chunk_times[1]==77000);
 CHECK(rpc_chunk_times[3]-rpc_chunk_times[2]==45000&&printed_frees==1&&!printed_pointer&&!ws_close_calls);
}
static void test_rpc_pacing_failure(void){
 setup();for(unsigned fail=1;fail<=4;fail++){
  httpd_req_t r=request("");r.socket=90+(int)fail;r.handle=(void*)2;r.fail_chunk=fail;
  const unsigned delays_before=rpc_delay_calls,freed=printed_frees,closes=ws_close_calls;
  cJSON *message=rpc_payload(9000);char *expected=cJSON_PrintUnformatted(message);CHECK(expected);const size_t length=strlen(expected);
  CHECK(send_rpc(&r,message)==ESP_FAIL&&r.chunks==fail);
  const unsigned pauses=fail<=3?fail-1:2;
  CHECK(rpc_delay_calls-delays_before==pauses&&printed_frees==freed+1&&!printed_pointer);
  CHECK(ws_close_calls==closes+1&&last_closed_fd==r.socket&&last_close_handle==r.handle);
  CHECK(!*r.status&&r.body_size==(fail<=3?(fail-1)*4096:length));
  CHECK(!memcmp(r.body,expected,r.body_size));cJSON_free(expected);
 }
 CHECK(!ws_send_calls&&!reply_calls&&!native_control_calls);
}
static void stale_during_rpc_pause(void){clients[0].generation++;rpc_delay_hook=NULL;}
static void close_during_rpc_pause(void){client_free(&clients[0]);rpc_delay_hook=NULL;}
static void test_rpc_pacing_start_gate(void){
 setup();connect_client(false);module_payload_size=9000;httpd_req_t r=request(start_json);r.query=clients[0].query_token;
 CHECK(p4_ui_rpc(&r)==ESP_OK&&reply_calls==1&&reply_delivered&&rpc_delay_calls==2&&!ws_close_calls);
 CHECK(clients[0].references==1&&printed_frees==1&&!printed_pointer);
 r=request(start_json);r.query=clients[0].query_token;r.fail_chunk=2;
 CHECK(p4_ui_rpc(&r)==ESP_FAIL&&reply_calls==2&&!reply_delivered&&rpc_delay_calls==3&&ws_close_calls==1);
 CHECK(clients[0].references==1&&printed_frees==2&&!printed_pointer);
 r=request(start_json);r.query=clients[0].query_token;rpc_delay_hook=stale_during_rpc_pause;
 CHECK(p4_ui_rpc(&r)==ESP_OK&&reply_calls==3&&!reply_delivered&&rpc_delay_calls==5);
 CHECK(clients[0].references==1&&printed_frees==3&&!printed_pointer);
 r=request(start_json);r.query=clients[0].query_token;rpc_delay_hook=close_during_rpc_pause;
 CHECK(p4_ui_rpc(&r)==ESP_OK&&reply_calls==4&&!reply_delivered&&rpc_delay_calls==7);
 CHECK(!clients[0].active&&!clients[0].references&&printed_frees==4&&!printed_pointer);
}

static void test_pump_dispatch_timing(void){
 setup();pump_queue_delay_us=40;run_pump(1);
 CHECK(pump_wake_count==1&&pump_queue_calls==1);
 CHECK(!ui_diagnostics.pump_wake_last_us&&!ui_diagnostics.pump_wake_max_us);
 CHECK(ui_diagnostics.pump_queue_last_us==(uint32_t)(pump_callback_starts[0]-pump_queue_stamps[0]));
 CHECK(ui_diagnostics.pump_queue_max_us==ui_diagnostics.pump_queue_last_us&&pump_queued_us==-1&&!atomic_load(&pump_pending));
 run_pump(3);CHECK(pump_wake_count==4&&pump_queue_calls==4);
 const uint32_t last=(uint32_t)(pump_wakes[3]-pump_wakes[2]);
 const uint32_t first=(uint32_t)(pump_wakes[2]-pump_wakes[1]);
 CHECK(ui_diagnostics.pump_wake_last_us==last&&ui_diagnostics.pump_wake_max_us==(last>first?last:first));
 CHECK(ui_diagnostics.pump_queue_last_us==(uint32_t)(pump_callback_starts[3]-pump_queue_stamps[3]));
 CHECK(!state_build_calls&&!native_control_calls&&!ws_send_calls&&!command_calls);
}
static void test_pump_pending_timestamp(void){
 setup();pump_queue_mode=1;run_pump(3);
 CHECK(pump_queue_calls==1&&atomic_load(&pump_pending)&&deferred_pump==pump_work);
 CHECK(pump_queued_us==pump_queue_stamps[0]&&!ui_diagnostics.pump_queue_last_us);
 CHECK(ui_diagnostics.pump_wake_last_us==(uint32_t)(pump_wakes[2]-pump_wakes[1]));
 clock_us+=91;const int64_t callback=clock_us;deferred_pump(deferred_pump_arg);deferred_pump=NULL;
 CHECK(ui_diagnostics.pump_queue_last_us==(uint32_t)(callback-pump_queue_stamps[0]));
 CHECK(ui_diagnostics.pump_queue_max_us==ui_diagnostics.pump_queue_last_us&&pump_queued_us==-1&&!atomic_load(&pump_pending));
 const uint32_t measured=ui_diagnostics.pump_queue_last_us;clock_us+=50;pump_work(NULL);
 CHECK(ui_diagnostics.pump_queue_last_us==measured&&ui_diagnostics.pump_queue_max_us==measured);
}
static void test_pump_queue_rejection(void){
 setup();pump_queue_mode=2;run_pump(3);
 CHECK(pump_queue_calls==3&&!atomic_load(&pump_pending)&&pump_queued_us==-1);
 CHECK(pump_queue_stamps[0]<pump_queue_stamps[1]&&pump_queue_stamps[1]<pump_queue_stamps[2]);
 CHECK(!ui_diagnostics.pump_queue_last_us&&!ui_diagnostics.pump_queue_max_us&&!state_build_calls);
 CHECK(ui_diagnostics.pump_wake_last_us==(uint32_t)(pump_wakes[2]-pump_wakes[1]));
}
static void test_pump_timing_saturation(void){
 setup();pump_queue_delay_us=(int64_t)UINT32_MAX+20;pump_sleep_us=(int64_t)UINT32_MAX+40;run_pump(2);
 CHECK(pump_queue_calls==2&&ui_diagnostics.pump_wake_last_us==UINT32_MAX&&ui_diagnostics.pump_wake_max_us==UINT32_MAX);
 CHECK(ui_diagnostics.pump_queue_last_us==UINT32_MAX&&ui_diagnostics.pump_queue_max_us==UINT32_MAX);
 CHECK(pump_queued_us==-1&&!atomic_load(&pump_pending));
}

static void test_diagnostic_timing(void){
 setup();connect_client(true);CHECK(sizeof(P4UiDiagnostics)==96);p4_ui_diagnostics(NULL);
 pump_work(NULL);P4UiDiagnostics d;p4_ui_diagnostics(&d);
 CHECK(d.build_last_us==38&&d.build_max_us==38&&d.format_last_us==1&&d.format_max_us==1);
 CHECK(d.send_last_us>0&&d.send_max_us==d.send_last_us&&d.frames_sent==1&&!d.send_failures&&!d.failures);
 CHECK(d.last_reason==P4_UI_REASON_NONE&&!atomic_load(&pump_pending));
 CHECK(ack(&clients[0],clients[0].pending_state_sequence,23));fail_state_build=true;clock_us+=100001;pump_work(NULL);p4_ui_diagnostics(&d);
 CHECK(d.last_failure_reason==P4_UI_REASON_OOM&&d.failures==1&&d.frames_sent==1&&ws_close_calls==1&&d.build_last_us==38);
 diagnostic_time(&ui_diagnostics.build_last_us,&ui_diagnostics.build_max_us,clock_us+1);p4_ui_diagnostics(&d);CHECK(d.build_last_us==0&&d.build_max_us==38);
 clock_us=(int64_t)UINT32_MAX+100;diagnostic_time(&ui_diagnostics.build_last_us,&ui_diagnostics.build_max_us,1);p4_ui_diagnostics(&d);CHECK(d.build_last_us==UINT32_MAX&&d.build_max_us==UINT32_MAX);
}
static void test_state_marker_delivery(void){
 setup();connect_client(true);clients[0].session.view=P4_UI_VIEW_PAR;clients[0].session.view_id=19;
 pump_work(NULL);CHECK(state_sent_calls==1&&state_sent_view==19);CHECK(ack(&clients[0],clients[0].pending_state_sequence,23));
 clock_us+=100001;fail_ws_send=true;pump_work(NULL);CHECK(state_sent_calls==1);
 fail_ws_send=false;clients[0].send_failed=false;clock_us+=100001;fail_print=true;pump_work(NULL);CHECK(state_sent_calls==1);
 fail_print=false;clients[0].send_failed=false;clock_us+=100001;mutate_generation_in_send=true;pump_work(NULL);CHECK(state_sent_calls==1);
}
static void test_view_dispatch(void){
 setup();connect_client(true);httpd_req_t r=request("{\"type\":\"view\",\"page\":\"core\",\"view_id\":1,\"controller_epoch\":\"p4-0000000000000017\"}");r.sess_ctx=&clients[0];
 CHECK(p4_ui_ws_handler(&r)==ESP_OK&&command_calls==1&&!ws_send_calls&&!query_calls&&!program_calls);
}
static void test_diagnostic_failure_survives_free(void){
 setup();connect_client(false);fail_ws_send=true;CHECK(!send_ws(&clients[0],cJSON_CreateObject()));P4UiDiagnostics d;p4_ui_diagnostics(&d);
 CHECK(d.last_reason==P4_UI_REASON_SOCKET_SEND&&d.last_failure_reason==P4_UI_REASON_SOCKET_SEND&&d.last_error==EPIPE&&d.last_failure_error==EPIPE);
 CHECK(d.failures==1&&d.send_failures==1&&!d.frames_sent&&!d.client_frees&&d.send_last_us>0&&d.format_last_us>0);
 client_free(&clients[0]);p4_ui_diagnostics(&d);CHECK(d.last_reason==P4_UI_REASON_CLIENT_FREE&&d.last_error==0&&d.client_frees==1);
 CHECK(d.last_failure_reason==P4_UI_REASON_SOCKET_SEND&&d.last_failure_error==EPIPE&&d.failures==1&&d.send_failures==1);
 diagnostic(P4_UI_REASON_OOM,17,true);p4_ui_diagnostics(&d);CHECK(d.last_failure_reason==P4_UI_REASON_OOM&&d.last_failure_error==17&&d.failures==2);
 ui_diagnostics.failures=UINT32_MAX;diagnostic(P4_UI_REASON_SERIALIZE,0,true);p4_ui_diagnostics(&d);CHECK(d.failures==UINT32_MAX&&d.last_failure_reason==P4_UI_REASON_SERIALIZE);
}
static void test_state_credit_latest_only(void){
 setup();connect_client(true);clients[0].session.ready=false;snapshot.master.cycles=1;pump_work(NULL);
 CHECK(clients[0].pending_state_sequence==1&&clients[0].pending_state_epoch==23&&state_build_calls==1&&ws_send_calls==1);
 for(unsigned i=0;i<20;i++){clock_us+=100001;snapshot.master.cycles++;pump_work(NULL);}
 CHECK(state_build_calls==1&&ws_send_calls==1&&clients[0].sequence==1);
 CHECK(ack(&clients[0],1,23));snapshot.master.cycles=999;clients[0].session.view_id=33;pump_work(NULL);
 CHECK(state_build_calls==2&&built_cycles==999&&built_view==33&&clients[0].pending_state_sequence==2);
 CHECK(ack(&clients[0],1,23)&&clients[0].pending_state_sequence==2);
 CHECK(!ack(&clients[0],3,23)&&!ack(&clients[0],2,24)&&clients[0].pending_state_sequence==2);
 CHECK(ack(&clients[0],2,23)&&!clients[0].pending_state_sequence&&!command_calls&&!native_control_calls);
}
static void test_state_credit_epoch_socket_and_types(void){
 setup();connect_client(true);pump_work(NULL);snapshot.controller_epoch=24;clock_us+=100001;pump_work(NULL);CHECK(state_build_calls==1);
 CHECK(ack(&clients[0],1,23));pump_work(NULL);CHECK(state_build_calls==2&&clients[0].pending_state_sequence==2&&clients[0].pending_state_epoch==24);
 const char *bad[]={"{\"type\":\"state_ack\",\"seq\":true,\"controller_epoch\":\"p4-0000000000000018\"}","{\"type\":\"state_ack\",\"seq\":0,\"controller_epoch\":\"p4-0000000000000018\"}","{\"type\":\"state_ack\",\"seq\":2.5,\"controller_epoch\":\"p4-0000000000000018\"}","{\"type\":\"state_ack\",\"seq\":9007199254740992,\"controller_epoch\":\"p4-0000000000000018\"}","{\"type\":\"state_ack\",\"seq\":2,\"controller_epoch\":\"p4-0000000000000018\",\"owner\":true}"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){cJSON *message=cJSON_Parse(bad[i]);CHECK(message&&!accept_state_ack(&clients[0],message)&&clients[0].pending_state_sequence==2);cJSON_Delete(message);}
 httpd_req_t r=request("{\"type\":\"state_ack\",\"seq\":2,\"controller_epoch\":\"p4-0000000000000018\"}");r.sess_ctx=&clients[0];r.socket=8;CHECK(p4_ui_ws_handler(&r)==ESP_FAIL&&clients[0].pending_state_sequence==2);
 r.socket=7;unsigned before=ws_send_calls;CHECK(p4_ui_ws_handler(&r)==ESP_OK&&!clients[0].pending_state_sequence&&ws_send_calls==before&&!command_calls&&!native_control_calls&&!query_calls&&!program_calls);
 unsigned generation=clients[0].generation;client_free(&clients[0]);connect_client(true);CHECK(clients[0].generation>generation&&!clients[0].pending_state_sequence&&!clients[0].acked_state_sequence);CHECK(!ack(&clients[0],2,24));
}
static void test_state_credit_reload_once(void){
 setup();connect_client(false);clients[0].session.ready=false;pump_work(NULL);CHECK(clients[0].pending_state_sequence==1);
 clients[0].session.ui_version_mismatch=true;clock_us+=100001;pump_work(NULL);CHECK(state_build_calls==2&&clients[0].pending_state_sequence==2&&clients[0].reload_state_sent);
 for(unsigned i=0;i<10;i++){clock_us+=100001;pump_work(NULL);}CHECK(state_build_calls==2&&ws_send_calls==2);
}
static void test_state_credit_reply_and_fairness(void){
 setup();mock_owned=true;connect_client(false);send_delay_us=60000;pump_work(NULL);CHECK(clients[0].pending_state_sequence==1&&clients[0].last_sent_us>1000000);
 CHECK(ack(&clients[0],1,23));send_delay_us=0;clock_us+=1000;pump_work(NULL);CHECK(state_build_calls==1);
 clock_us+=50001;pump_work(NULL);CHECK(state_build_calls==2&&clients[0].pending_state_sequence==2);
 clients[1]=(UiClient){.active=true,.socket=8,.generation=9,.session={.observer=true,.epoch=23}};
 clock_us+=100001;pump_work(NULL);CHECK(state_build_calls==3&&clients[1].pending_state_sequence==1&&clients[0].pending_state_sequence==2);
 httpd_req_t r=request("{\"type\":\"request\",\"id\":\"barrier\",\"action\":\"state_barrier\",\"controller_epoch\":\"p4-0000000000000017\"}");r.sess_ctx=&clients[0];unsigned before=ws_send_calls;
 CHECK(p4_ui_ws_handler(&r)==ESP_OK&&ws_send_calls==before+1&&clients[0].pending_state_sequence==2);
 for(unsigned i=0;i<2;i++){CHECK(ack(&clients[0],clients[0].pending_state_sequence,23));clock_us+=50001;pump_work(NULL);}CHECK(clients[0].sequence==4&&!command_calls&&!native_control_calls);
}
static void test_active_connection_snapshot(void){
 setup();p4_ui_connections_snapshot(NULL);P4UiConnections hosts;p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==0);
 peer_known=true;struct sockaddr_in *v4=(struct sockaddr_in*)&peer_address;v4->sin_family=AF_INET;CHECK(inet_pton(AF_INET,"192.0.2.45",&v4->sin_addr)==1);
 httpd_req_t r=request("");r.method=HTTP_GET;r.uri="/ws";r.agent="Browser \"quoted\" <script>";CHECK(p4_ui_ws_handler(&r)==ESP_OK);CHECK(peer_calls==1&&agent_calls==1);uint32_t id=clients[0].public_id;unsigned generation=clients[0].generation;
 clients[0].session.ready=true;strcpy(clients[0].session.owner_token,"synthetic-owner");clients[0].session.view=P4_UI_VIEW_CORE;clients[0].session.last_heartbeat_us=900000;clients[0].requested_ui_version=9;clients[0].pending_state_sequence=11;clients[0].pending_state_epoch=23;clients[0].last_sent_us=950000;mock_owned=true;
 p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==1&&hosts.entries[0].id==id&&hosts.entries[0].generation==generation&&hosts.entries[0].owns_control&&!hosts.entries[0].observer&&hosts.entries[0].ready&&hosts.entries[0].requested_ui_version==9);
 CHECK(!strcmp(hosts.entries[0].ip,"192.0.2.45")&&!strcmp(hosts.entries[0].user_agent,r.agent)&&!strcmp(hosts.entries[0].view,"core")&&hosts.entries[0].heartbeat_us==900000&&hosts.entries[0].pending_sequence==11&&hosts.entries[0].pending_since_us==950000);
 clock_us=1000000;CHECK(ack(&clients[0],11,23));uint64_t acked=clients[0].acked_state_us;clock_us+=100;CHECK(ack(&clients[0],11,23)&&clients[0].acked_state_us==acked);
 p4_ui_connections_snapshot(&hosts);CHECK(!hosts.entries[0].pending_sequence&&!hosts.entries[0].pending_since_us&&hosts.entries[0].ack_sequence==11&&hosts.entries[0].ack_us==acked&&peer_calls==1&&agent_calls==1);
 mock_owned=false;p4_ui_connections_snapshot(&hosts);CHECK(!hosts.entries[0].owns_control);
 unsigned calls=owned_calls;clients[0].session.observer=true;mock_owned=true;p4_ui_connections_snapshot(&hosts);CHECK(!hosts.entries[0].owns_control&&hosts.entries[0].observer&&owned_calls==calls);
 clients[0].references++;client_free(&clients[0]);p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==0&&clients[0].references==1);release_request(&clients[0]);
 connect_client(true);CHECK(clients[0].public_id>id&&clients[0].generation>generation&&!clients[0].acked_state_us);
 CHECK(!native_control_calls&&!command_calls&&!query_calls&&!program_calls);
}
static void test_connection_metadata_bounds_and_version(void){
 setup();peer_known=true;struct sockaddr_in6 *v6=(struct sockaddr_in6*)&peer_address;v6->sin6_family=AF_INET6;CHECK(inet_pton(AF_INET6,"2001:db8::7",&v6->sin6_addr)==1);
 char agent[300];memset(agent,'x',sizeof(agent));agent[0]='\n';agent[119]=(char)0xff;agent[sizeof(agent)-1]=0;
 httpd_req_t r=request("");r.method=HTTP_GET;r.uri="/ws?observe=1";r.agent=agent;CHECK(p4_ui_ws_handler(&r)==ESP_OK);P4UiConnections hosts;p4_ui_connections_snapshot(&hosts);
 CHECK(hosts.count==1&&!strcmp(hosts.entries[0].ip,"2001:db8::7")&&strlen(hosts.entries[0].user_agent)==120&&hosts.entries[0].user_agent[0]=='?'&&hosts.entries[0].user_agent[119]=='?');
 r=request("{\"type\":\"ready\",\"ui_version\":8,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000017\"}");r.sess_ctx=&clients[0];CHECK(p4_ui_ws_handler(&r)==ESP_OK&&clients[0].requested_ui_version==8);
 r=request("{\"type\":\"ready\",\"ui_version\":true}");r.sess_ctx=&clients[0];CHECK(p4_ui_ws_handler(&r)==ESP_OK&&clients[0].requested_ui_version==8);
 peer_known=false;client_free(&clients[0]);connect_client(true);p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==1&&!hosts.entries[0].ip[0]&&!hosts.entries[0].user_agent[0]&&!hosts.entries[0].requested_ui_version);
 unsigned before=owned_calls;clients[0].session.view=P4_UI_VIEW_NONE;pump_work(NULL);CHECK(!connections_supplied&&owned_calls==before);CHECK(ack(&clients[0],clients[0].pending_state_sequence,23));clock_us+=100001;clients[0].session.view=P4_UI_VIEW_CORE;pump_work(NULL);CHECK(connections_supplied&&supplied_connections.count==1);
}
static void invalidate_connection_probe(void){clients[0].active=false;owned_hook=NULL;}
static void replace_connection_probe(void){clients[0].public_id++;clients[0].generation++;owned_hook=NULL;}
static void test_connection_probe_lifetime(void){
 setup();connect_client(false);mock_owned=true;owned_hook=invalidate_connection_probe;P4UiConnections hosts;p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==0);
 clients[0].active=true;owned_hook=replace_connection_probe;p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==0);p4_ui_connections_snapshot(&hosts);CHECK(hosts.count==1&&hosts.entries[0].id==clients[0].public_id);
}
static void test_send_failure_context(void){
 const char *types[]={"other","state","ack","error","result"};
 for(unsigned observer=0;observer<2;observer++)for(unsigned kind=0;kind<5;kind++){
  setup();wire_size=0;fail_ws_send=true;connect_client(observer!=0);cJSON *message=cJSON_CreateObject();CHECK(message&&cJSON_AddStringToObject(message,"type",types[kind]));
  CHECK(!send_ws(&clients[0],message));P4UiDiagnostics d;p4_ui_diagnostics(&d);
  CHECK(d.last_failure_sent_bytes==0&&d.last_failure_total_bytes==strlen(types[kind])+13&&d.last_failure_fd==7&&d.last_failure_kind==(P4UiMessageKind)kind&&d.last_failure_role==(observer?P4_UI_ROLE_OBSERVER:P4_UI_ROLE_OPERATOR));
  client_free(&clients[0]);CHECK(ui_diagnostics.last_failure_sent_bytes==d.last_failure_sent_bytes&&ui_diagnostics.last_failure_total_bytes==d.last_failure_total_bytes&&ui_diagnostics.last_failure_kind==d.last_failure_kind&&ui_diagnostics.last_failure_role==d.last_failure_role&&ui_diagnostics.last_failure_fd==d.last_failure_fd);
  fail_ws_send=false;connect_client(observer!=0);CHECK(send_ws(&clients[0],cJSON_CreateObject()));CHECK(ui_diagnostics.last_failure_kind==d.last_failure_kind&&ui_diagnostics.last_failure_total_bytes==d.last_failure_total_bytes);
 }
 diagnostic_send_failure(P4_UI_REASON_SOCKET_SEND,EPIPE,&clients[0],P4_UI_MESSAGE_STATE,SIZE_MAX,SIZE_MAX);
 CHECK(ui_diagnostics.last_failure_sent_bytes==UINT32_MAX&&ui_diagnostics.last_failure_total_bytes==UINT32_MAX);
 diagnostic(P4_UI_REASON_INPUT_FRAME,ESP_FAIL,true);CHECK(ui_diagnostics.last_failure_sent_bytes==0&&ui_diagnostics.last_failure_total_bytes==0&&ui_diagnostics.last_failure_fd==-1&&ui_diagnostics.last_failure_kind==P4_UI_MESSAGE_UNKNOWN&&ui_diagnostics.last_failure_role==P4_UI_ROLE_UNKNOWN);
}
static void test_diagnostic_input_reject(void){
 setup();connect_client(true);httpd_req_t r=request("{bad");r.sess_ctx=&clients[0];CHECK(p4_ui_ws_handler(&r)==ESP_FAIL);P4UiDiagnostics d;p4_ui_diagnostics(&d);
 CHECK(d.last_failure_reason==P4_UI_REASON_INPUT_FRAME&&d.failures==1&&!d.frames_sent&&!d.send_failures&&!command_calls);
 r=request("{}");r.sess_ctx=&clients[0];r.fragment=true;CHECK(p4_ui_ws_handler(&r)==ESP_FAIL);p4_ui_diagnostics(&d);CHECK(d.failures==2&&d.last_failure_reason==P4_UI_REASON_INPUT_FRAME);
 r=request("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null}");r.sess_ctx=&clients[0];
 heap_fail_count=1;CHECK(p4_ui_ws_handler(&r)==ESP_OK);p4_ui_diagnostics(&d);
 CHECK(d.failures==2&&command_calls==1&&!heap_calls&&heap_fail_count==1&&!ws_send_calls);
}
static void test_short_program_rpc(void){
 setup();connect_client(false);mock_owned=true;
 const char *actions[]={"program_pause","program_resume","program_abort","program_override"};
 for(unsigned i=0;i<4;i++){
  char body[256];snprintf(body,sizeof(body),"{\"type\":\"request\",\"id\":\"short-%u\",\"action\":\"%s\",\"controller_epoch\":\"p4-0000000000000017\",\"data\":{}}",i,actions[i]);
  httpd_req_t r=request(body);r.sess_ctx=&clients[0];wire_size=0;CHECK(p4_ui_ws_handler(&r)==ESP_OK);CHECK(program_calls==i+1&&!query_calls&&!command_calls);
  size_t h=(wire[1]&127U)==126U?4U:2U;cJSON *out=cJSON_Parse((char*)wire+h);CHECK(out&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(out,"ok")));CHECK(!strcmp(cJSON_GetObjectItemCaseSensitive(out,"type")->valuestring,"result"));cJSON_Delete(out);
 }
 unsigned calls=program_calls;const char *denied[]={"program_start","program_compile","program_read"};
 for(unsigned i=0;i<3;i++){
  char body[256];snprintf(body,sizeof(body),"{\"type\":\"request\",\"id\":\"wrong-%u\",\"action\":\"%s\",\"controller_epoch\":\"p4-0000000000000017\",\"data\":{}}",i,denied[i]);
  httpd_req_t r=request(body);r.sess_ctx=&clients[0];wire_size=0;CHECK(p4_ui_ws_handler(&r)==ESP_OK);CHECK(program_calls==calls&&!query_calls&&!command_calls);
 }
 clients[0].session.ready=false;httpd_req_t r=request("{\"type\":\"request\",\"id\":\"locked\",\"action\":\"program_resume\",\"controller_epoch\":\"p4-0000000000000017\",\"data\":{}}");r.sess_ctx=&clients[0];CHECK(p4_ui_ws_handler(&r)==ESP_OK&&program_calls==calls);
 clients[0].session.ready=true;clients[0].session.observer=true;CHECK(p4_ui_ws_handler(&r)==ESP_OK&&program_calls==calls);
 clients[0].session.observer=false;mock_owned=false;CHECK(p4_ui_ws_handler(&r)==ESP_OK&&program_calls==calls);
}
static size_t commit_allocs,commit_fail_at,commit_live;
static void *commit_alloc(size_t n){commit_allocs++;if(commit_fail_at&&commit_allocs==commit_fail_at)return NULL;void *p=malloc(n);if(p)commit_live++;return p;}
static void commit_free(void *p){if(p){CHECK(commit_live>0);commit_live--;free(p);}}
static void test_pos_commit(void){
 cJSON *message=cJSON_Parse("{\"type\":\"command\",\"id\":53}");CHECK(message);
 cJSON_Hooks hooks={commit_alloc,commit_free};cJSON_InitHooks(&hooks);
 cJSON *ack=prepare_commit_ack(message);CHECK(ack);size_t total=commit_allocs;
 P4StorageCommit result={0};p4_storage_commit_cleanup(&result,true,5);
 size_t before=commit_allocs;complete_commit_ack(ack,&result);CHECK(commit_allocs==before);
 cJSON *commit=cJSON_GetObjectItemCaseSensitive(ack,"commit");CHECK(commit&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(commit,"committed"))&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(commit,"cleanup_required")));
 cJSON *detail=cJSON_GetObjectItemCaseSensitive(commit,"message");CHECK(cJSON_GetObjectItemCaseSensitive(detail,"id")->valueint==P4_MSG_STORAGE_CLEANUP_REQUIRED);
 CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(detail,"params"),"actual")->valueint==5);
 CHECK(cJSON_GetObjectItemCaseSensitive(ack,"id")->valueint==53);cJSON_Delete(ack);CHECK(!commit_live);
 for(size_t fail=1;fail<=total;fail++){
  commit_allocs=0;commit_fail_at=fail;ack=prepare_commit_ack(message);CHECK(!ack&&!commit_live);
 }
 commit_allocs=commit_fail_at=0;ack=prepare_commit_ack(message);CHECK(ack);result=(P4StorageCommit){.committed=true};before=commit_allocs;
 complete_commit_ack(ack,&result);CHECK(commit_allocs==before);commit=cJSON_GetObjectItemCaseSensitive(ack,"commit");CHECK(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(commit,"message")));CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(commit,"cleanup_required")));
 cJSON_Delete(ack);CHECK(!commit_live);cJSON_InitHooks(NULL);cJSON_Delete(message);
}

static void check_oom_response(httpd_req_t *r){
 CHECK(!strcmp(r->status,"500 Internal Server Error")&&r->body_size);
 cJSON *j=cJSON_Parse(r->body);CHECK(j&&cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j,"ok")));
 cJSON *d=cJSON_GetObjectItemCaseSensitive(j,"message");CHECK(d&&cJSON_GetObjectItemCaseSensitive(d,"id")->valueint==PIPNC_DIAG_UI_TRANSPORT_22208);
 cJSON_Delete(j);
}
static void test_rpc_oom_response(void){
 setup();connect_client(false);heap_fail_count=1;httpd_req_t r=request(read_json);r.query=clients[0].query_token;
 CHECK(p4_ui_rpc(&r)==ESP_FAIL);CHECK(!query_calls&&!program_calls&&!command_calls&&clients[0].references==1);check_oom_response(&r);
 cJSON_Hooks hooks={commit_alloc,commit_free};commit_allocs=commit_fail_at=commit_live=0;cJSON_InitHooks(&hooks);
 r=request(read_json);CHECK(rpc_status_error(&r,"403 Forbidden",pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22221))==ESP_OK);
 size_t total=commit_allocs;CHECK(total>5&&!commit_live);cJSON_InitHooks(NULL);
 for(size_t failure=1;failure<=total;failure++){
  commit_allocs=commit_live=0;commit_fail_at=failure;cJSON_InitHooks(&hooks);r=request(read_json);
  CHECK(rpc_status_error(&r,"403 Forbidden",pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22221))==ESP_FAIL);
  CHECK(!commit_live);cJSON_InitHooks(NULL);check_oom_response(&r);
 }
}
static httpd_req_t binary_request(const char *text,uint8_t buffer[256]){
 cJSON *json=cJSON_Parse(text);CHECK(json);size_t n=p4_hmi_encode(buffer,256,json,NULL);cJSON_Delete(json);CHECK(n);
 httpd_req_t r=request((const char*)buffer);r.binary_len=n;r.content_len=n;r.sess_ctx=&clients[0];return r;
}
static void test_hmi_version_gate(void){
 setup();
 httpd_req_t opening=request("");opening.method=HTTP_GET;opening.uri="/ws?hmi=1";
 CHECK(p4_ui_ws_handler(&opening)==ESP_OK&&clients[0].hmi&&!clients[0].session.ready);
 pump_work(NULL);CHECK(wire_size==15&&wire[0]==0x82&&wire[2]==0&&wire[3]==3&&wire[4]==59&&wire[5]==P4_HMI_HELLO);
 CHECK(!state_build_calls&&!command_calls);
 uint8_t buffer[256];
 httpd_req_t r=binary_request("{\"type\":\"command\",\"id\":1,\"action\":\"stop\"}",buffer);
 CHECK(p4_ui_ws_handler(&r)==ESP_OK&&!command_calls);
 r=binary_request(read_json,buffer);r.query=clients[0].query_token;
 CHECK(p4_ui_rpc(&r)==ESP_OK&&!query_calls);
 r=binary_request("{\"type\":\"ready\",\"ui_version\":12}",buffer);buffer[2]++;
 wire_size=0;CHECK(p4_ui_ws_handler(&r)==ESP_OK&&!command_calls&&!clients[0].session.ready);
 CHECK(wire_size==15&&wire[14]==1&&clients[0].session.ui_version_mismatch);
 r=binary_request("{\"type\":\"ready\",\"ui_version\":12}",buffer);
 CHECK(p4_ui_ws_handler(&r)==ESP_OK&&command_calls==1&&clients[0].session.ready);
 clients[0].session.ui_version_mismatch=false;
 clock_us+=100001;wire_size=0;pump_work(NULL);
 CHECK(state_build_calls==1&&wire[0]==0x82&&wire[7]==P4_HMI_STATE);
 r=binary_request("{\"type\":\"command\",\"id\":1,\"action\":\"stop\"}",buffer);
 CHECK(p4_ui_ws_handler(&r)==ESP_OK&&command_calls==2);
 r=binary_request(read_json,buffer);r.query=clients[0].query_token;
 CHECK(p4_ui_rpc(&r)==ESP_OK&&query_calls==1&&r.body_size>4);
 cJSON *reply=p4_hmi_decode((const uint8_t*)r.body,r.body_size);
 CHECK(reply&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(reply,"ok")));cJSON_Delete(reply);
 r=binary_request(read_json,buffer);r.query=clients[0].query_token;buffer[2]++;
 CHECK(p4_ui_rpc(&r)==ESP_OK&&query_calls==1);

 const uint8_t sample[80]={0,3,59,P4_HMI_TOUCH,23,0,0,0,0,0,0,0,3,0,0,0,
    0,0,0,0,1,0,0,0,0,0,0,0,0,0,0x29,0x40};
 cJSON *delta=p4_hmi_decode(sample,sizeof(sample));
 CHECK(delta&&same(string(delta,"action"),"touch_delta")&&same(string(delta,"controller_epoch"),"p4-0000000000000017"));
 CHECK(field(delta,"id")->valueint==3&&field(delta,"sequence")->valueint==1&&field(delta,"age_ms")->valuedouble==12.5);
 CHECK(!p4_hmi_decode(sample,sizeof(sample)-1));cJSON_Delete(delta);
 delta=p4_hmi_decode(sample,72);
 CHECK(delta&&!field(delta,"displacement_mm")&&field(delta,"age_ms")->valuedouble==12.5);
 cJSON_Delete(delta);CHECK(!p4_hmi_decode(sample,71));
 uint8_t xy[80];memcpy(xy,sample,sizeof(xy));xy[3]=P4_HMI_TOUCH_XY;
 delta=p4_hmi_decode(xy,sizeof(xy));
 CHECK(delta&&field(delta,"velocity_x_mm_s")&&field(delta,"velocity_y_mm_s")&&!field(delta,"velocity_mm_s"));
 cJSON_Delete(delta);CHECK(!p4_hmi_decode(xy,72));
}
int main(int argc,char **argv){CHECK(argc==2);const char *names[]={"hmi_version_gate","rpc_oom_response","short_program_rpc","pos_commit","session","barrier","rpc_guards","observer_rpc","start_reply","lost_reply","close_during_rpc","generation","receive","json_bounds","ws_send_failure","lost_reply_serialization","lost_reply_terminator","bulk_id_reservation","newer_ws_id_during_upload","epoch_during_upload","fragment","ws_ack_oom","ws_closed_socket","partial_send_deadline","complete_send_after_deadline","state_backpressure_skips_only_unsent_snapshot","scratch_fresh_values","header_boundaries","large_reply_fallback","partial_scratch_never_replayed","stale_and_fallback_oom","nonblocking_partial_recovery","nonblocking_no_socket_options","nonblocking_retry_errors","nonblocking_select_timeout","nonblocking_select_fatal","nonblocking_select_late","nonblocking_invalid_return","nonblocking_zero_return","nonblocking_retry_late","rpc_pacing_bytes","rpc_pacing_no_catchup","rpc_pacing_failure","rpc_pacing_start_gate","pump_dispatch_timing","pump_pending_timestamp","pump_queue_rejection","pump_timing_saturation","diagnostic_timing","diagnostic_failure_survives_free","diagnostic_input_reject","state_marker_delivery","view_dispatch","send_failure_context","state_credit_latest_only","state_credit_epoch_socket_and_types","state_credit_reload_once","state_credit_reply_and_fairness","active_connection_snapshot","connection_metadata_bounds_and_version","connection_probe_lifetime"};void(*tests[])(void)={test_hmi_version_gate,test_rpc_oom_response,test_short_program_rpc,test_pos_commit,test_session,test_barrier,test_rpc_guards,test_observer_rpc,test_start_reply,test_lost_reply,test_close_during_rpc,test_generation,test_receive,test_json_bounds,test_ws_send_failure,test_lost_reply_serialization,test_lost_reply_terminator,test_bulk_id_reservation,test_newer_ws_id_during_upload,test_epoch_during_upload,test_fragment,test_ws_ack_oom,test_ws_closed_socket,test_partial_send_deadline,test_complete_send_after_deadline,test_state_backpressure_skips_only_unsent_snapshot,test_scratch_fresh_values,test_header_boundaries,test_large_reply_fallback,test_partial_scratch_never_replayed,test_stale_and_fallback_oom,test_nonblocking_partial_recovery,test_nonblocking_no_socket_options,test_nonblocking_retry_errors,test_nonblocking_select_timeout,test_nonblocking_select_fatal,test_nonblocking_select_late,test_nonblocking_invalid_return,test_nonblocking_zero_return,test_nonblocking_retry_late,test_rpc_pacing_bytes,test_rpc_pacing_no_catchup,test_rpc_pacing_failure,test_rpc_pacing_start_gate,test_pump_dispatch_timing,test_pump_pending_timestamp,test_pump_queue_rejection,test_pump_timing_saturation,test_diagnostic_timing,test_diagnostic_failure_survives_free,test_diagnostic_input_reject,test_state_marker_delivery,test_view_dispatch,test_send_failure_context,test_state_credit_latest_only,test_state_credit_epoch_socket_and_types,test_state_credit_reload_once,test_state_credit_reply_and_fairness,test_active_connection_snapshot,test_connection_metadata_bounds_and_version,test_connection_probe_lifetime};for(unsigned i=0;i<sizeof(tests)/sizeof(*tests);i++)if(!strcmp(argv[1],names[i])){tests[i]();CHECK(!lock_depth&&!socket_option_calls);printf("%s: %u actual-transport checks PASS\n",names[i],checks);return 0;}return 2;}
'''


class UiTransport(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix='p4-ui-transport-')
        directory = Path(cls.temporary.name)
        source = (ROOT / 'src/firmware/main/p4_ui.c').read_text()
        names = ('field', 'string', 'same', 'random_token', 'valid_token', 'equal_token',
                 'accept_state_ack', 'hello_needed', 'state_eligible', 'unique_json', 'json_number_grammar', 'parse_message', 'diagnostic_or', 'reply', 'prepare_commit_ack', 'complete_commit_ack', 'short_program_request',
                 'capture_connection', 'p4_ui_connections_snapshot', 'p4_ui_diagnostics', 'diagnostic_locked', 'diagnostic', 'diagnostic_send_failure', 'diagnostic_duration', 'diagnostic_time', 'ws_header', 'send_ws_packet', 'send_ws_text', 'send_ws_image', 'send_ws', 'send_hmi_hello', 'client_free', 'submit_native', 'pump_work', 'pump_task',
                 'hmi_uri', 'p4_ui_ws_handler', 'retain_request', 'client_current', 'copy_request_session', 'release_request',
                 'send_rpc_image', 'send_rpc', 'rpc_status_error', 'p4_ui_rpc')
        functions = '\n'.join(body for _, body in sorted(extract(source, name) for name in names))
        globals_ = source[source.index('#define UI_CLIENTS'):source.index('static void capture_connection')]
        code = PRELUDE.replace('@ROOT@', str(ROOT)).replace('@GLOBALS@', globals_).replace('@FUNCTIONS@', functions) + TESTS
        fixture = directory / 'transport.c'
        fixture.write_text(code)
        cjson = ROOT / '.local/esp-idf/components/json/cJSON'
        flags = ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror']
        if SANITIZE:
            flags += ['-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
        cc = os.environ.get('CC', 'cc')
        vendor = directory / 'cjson.o'
        subprocess.run([cc, *flags, '-Wno-deprecated-declarations', '-I'+str(cjson),
                        '-c', str(cjson/'cJSON.c'), '-o', str(vendor)], check=True, capture_output=True)
        cls.executable = directory / 'transport'
        result = subprocess.run([cc, *flags, '-I'+str(ROOT/'src/firmware/main'),
                                 '-I'+str(ROOT/'src/firmware/main/compat'),
                                 '-I'+str(cjson), str(fixture), str(ROOT/'src/firmware/main/p4_hmi.c'), str(vendor), '-lm', '-o', str(cls.executable)],
                                text=True, capture_output=True)
        if result.returncode:
            raise RuntimeError('Actual UI transport host compile failed:\n'+result.stdout+result.stderr)
        cls.checks = 0

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()
        print(f'GUI WS/RPC: {cls.checks} actual-transport checks')

    def test_rpc_oom_response_is_completed_without_side_effects(self): self.case("rpc_oom_response")

    def test_small_program_requests_use_ws_without_source_or_bulk_work(self): self.case("short_program_rpc")

    def test_pos_commit_receipt_reserved_before_write(self): self.case("pos_commit")

    def test_publisher_priority_contract(self):
        # A runnable bulk responder must not prevent the state producer from
        # queuing work for its HTTPD consumer. Check the actual cross-file task
        # declarations, rather than duplicating a desired priority constant.
        ui = (ROOT / 'src/firmware/main/p4_ui.c').read_text()
        web = (ROOT / 'src/firmware/main/p4_web.c').read_text()
        producer = re.search(r'xTaskCreatePinnedToCore\(pump_task,"p4_ui_pump",\d+,NULL,(\d+),NULL,(\d+)\)', ui)
        bulk = re.search(r'xTaskCreatePinnedToCore\(web_worker,"p4_web_io",\d+,NULL,(\d+),&worker,(\d+)\)', web)
        consumer = re.search(r'config.core_id=(\d+);config.task_priority=(\d+);', web)
        self.assertIsNotNone(producer)
        self.assertIsNotNone(bulk)
        self.assertIsNotNone(consumer)
        self.assertGreater(int(producer[1]), int(bulk[1]))
        self.assertGreaterEqual(int(producer[1]), int(consumer[2]))
        self.assertEqual((producer[2], bulk[2], consumer[1]), ('0', '0', '0'))

    def case(self, name):
        result = subprocess.run([str(self.executable), name], text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        type(self).checks += int(re.search(r': (\d+) actual-transport checks PASS', result.stdout)[1])


for _name in ('hmi_version_gate', 'session', 'barrier', 'rpc_guards', 'observer_rpc', 'start_reply', 'lost_reply',
              'close_during_rpc', 'generation', 'receive', 'json_bounds', 'ws_send_failure',
              'lost_reply_serialization', 'lost_reply_terminator', 'bulk_id_reservation',
              'newer_ws_id_during_upload', 'epoch_during_upload', 'fragment', 'ws_ack_oom', 'ws_closed_socket',
              'partial_send_deadline', 'complete_send_after_deadline', 'state_backpressure_skips_only_unsent_snapshot', 'scratch_fresh_values', 'header_boundaries', 'large_reply_fallback', 'partial_scratch_never_replayed', 'stale_and_fallback_oom', 'nonblocking_partial_recovery', 'nonblocking_no_socket_options', 'nonblocking_retry_errors', 'nonblocking_select_timeout', 'nonblocking_select_fatal', 'nonblocking_select_late', 'nonblocking_invalid_return', 'nonblocking_zero_return', 'nonblocking_retry_late', 'rpc_pacing_bytes', 'rpc_pacing_no_catchup', 'rpc_pacing_failure', 'rpc_pacing_start_gate', 'pump_dispatch_timing', 'pump_pending_timestamp', 'pump_queue_rejection', 'pump_timing_saturation', 'diagnostic_timing', 'diagnostic_failure_survives_free', 'diagnostic_input_reject', 'state_marker_delivery', 'view_dispatch', 'send_failure_context', 'state_credit_latest_only', 'state_credit_epoch_socket_and_types', 'state_credit_reload_once', 'state_credit_reply_and_fairness', 'active_connection_snapshot', 'connection_metadata_bounds_and_version', 'connection_probe_lifetime'):
    setattr(UiTransport, 'test_'+_name, lambda self, name=_name: self.case(name))

if __name__ == '__main__':
    unittest.main()
