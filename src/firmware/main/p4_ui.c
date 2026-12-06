#include "p4_ui.h"
#include "p4_message_json.h"
#include "p4_diagnostic_json.h"
#include "p4_storage_commit_json.h"
#include "p4_ui_http.h"
#include "p4_ui_commands.h"
#include "p4_ui_queries.h"
#include "p4_ui_state.h"
#include "p4_hmi.h"
#include "p4_ui_program.h"
#include "../../backend/programs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <inttypes.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_CLIENTS P4_UI_CONNECTION_LIMIT
#define UI_FRAME_MAX 8192U
#define UI_RPC_MAX (2U*524288U+4096U)
#define UI_SEND_BYTES 16384U
#define UI_SEND_HEADER 10U
_Static_assert(UI_FRAME_MAX + 1U <= UI_SEND_BYTES + UI_SEND_HEADER,"WebSocket receive frame must fit the shared buffer");
#if !defined(CONFIG_HTTPD_WS_SUPPORT) || !defined(CONFIG_HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT)
#error "The original UI requires WebSocket support and same-origin pre-handshake checks"
#endif
typedef struct {
    P4UiSession session;
    char query_token[33];
    uint64_t sequence,last_sent_us,retry_state_after_us;
    uint64_t pending_state_sequence,pending_state_epoch,acked_state_sequence,acked_state_epoch;
    uint64_t acked_state_us,hello_epoch;
    uint32_t public_id,requested_ui_version;
    char ip[P4_UI_CONNECTION_IP_BYTES],user_agent[P4_UI_CONNECTION_AGENT_BYTES];
    unsigned generation,references;
    int socket;
    bool active,send_failed,reload_state_sent,hmi,hello_sent;
} UiClient;
static UiClient *clients;
static httpd_handle_t ui_server;
static portMUX_TYPE ui_lock=portMUX_INITIALIZER_UNLOCKED;
/* The HTTPD worker owns this buffer. cJSON copies the input before the same
 * worker formats a reply. Bulk HTTP RPCs use their own buffers. */
static unsigned char *ws_scratch;
static P4UiDiagnostics ui_diagnostics={.last_failure_fd=-1};
static atomic_bool pump_pending;
/* Published before queue_work: its callback may run before that call returns.
 * Only the false-to-true pending transition may replace this timestamp. */
static int64_t pump_queued_us=-1;
static unsigned next_client;
static uint32_t connection_serial;

static void capture_connection(httpd_req_t *r,UiClient *client){
    char ip[P4_UI_CONNECTION_IP_BYTES]={0},agent[P4_UI_CONNECTION_AGENT_BYTES]={0};
    const uint32_t id=client->public_id;const unsigned generation=client->generation;
    struct sockaddr_storage peer;socklen_t size=sizeof(peer);
    if(getpeername(client->socket,(struct sockaddr*)&peer,&size)==0){
        if(peer.ss_family==AF_INET){const struct sockaddr_in *v4=(const struct sockaddr_in*)&peer;
            (void)inet_ntop(AF_INET,&v4->sin_addr,ip,sizeof(ip));}
#if LWIP_IPV6
        else if(peer.ss_family==AF_INET6){const struct sockaddr_in6 *v6=(const struct sockaddr_in6*)&peer;
            (void)inet_ntop(AF_INET6,&v6->sin6_addr,ip,sizeof(ip));}
#endif
    }
    const esp_err_t result=httpd_req_get_hdr_value_str(r,"User-Agent",agent,sizeof(agent));
    if(result!=ESP_OK&&result!=ESP_ERR_HTTPD_RESULT_TRUNC)agent[0]=0;
    agent[sizeof(agent)-1]=0;
    for(size_t i=0;agent[i];i++)if((unsigned char)agent[i]<32U||(unsigned char)agent[i]>126U)agent[i]='?';
    portENTER_CRITICAL(&ui_lock);
    if(client->active&&client->public_id==id&&client->generation==generation){memcpy(client->ip,ip,sizeof(ip));memcpy(client->user_agent,agent,sizeof(agent));}
    portEXIT_CRITICAL(&ui_lock);
}
void p4_ui_connections_snapshot(P4UiConnections *out){
    if(!out)return;
    typedef struct {unsigned slot;uint32_t id,generation;bool allowed;char token[33];} Probe;
    Probe probes[UI_CLIENTS];memset(probes,0,sizeof(probes));memset(out,0,sizeof(*out));
    portENTER_CRITICAL(&ui_lock);
    if(clients)for(unsigned i=0;i<UI_CLIENTS;i++)if(clients[i].active){
        UiClient *c=&clients[i];const unsigned n=out->count++;P4UiConnection *entry=&out->entries[n];
        entry->id=c->public_id;entry->generation=c->generation;entry->requested_ui_version=c->requested_ui_version;
        memcpy(entry->ip,c->ip,sizeof(entry->ip));memcpy(entry->user_agent,c->user_agent,sizeof(entry->user_agent));
        const char *view=p4_ui_view_name(c->session.view);memcpy(entry->view,view,strlen(view)+1);
        entry->observer=c->session.observer;entry->ready=c->session.ready;entry->ui_version_mismatch=c->session.ui_version_mismatch;
        entry->heartbeat_us=c->session.last_heartbeat_us;entry->pending_sequence=c->pending_state_sequence;entry->pending_since_us=c->pending_state_sequence?c->last_sent_us:0;
        entry->ack_sequence=c->acked_state_sequence;entry->ack_us=c->acked_state_us;
        probes[n]=(Probe){.slot=i,.id=c->public_id,.generation=c->generation,.allowed=c->session.authenticated&&!c->session.observer&&c->session.ready&&!c->session.ui_version_mismatch&&c->session.owner_token[0]};
        memcpy(probes[n].token,c->session.owner_token,sizeof(probes[n].token));
    }
    portEXIT_CRITICAL(&ui_lock);
    bool owned[UI_CLIENTS]={false};for(unsigned n=0;n<out->count;n++)if(probes[n].allowed)owned[n]=p4_runtime_owned(probes[n].token);
    portENTER_CRITICAL(&ui_lock);
    unsigned keep=0;
    for(unsigned n=0;n<out->count;n++){
        const Probe *probe=&probes[n];const UiClient *c=&clients[probe->slot];
        if(!c->active||c->public_id!=probe->id||c->generation!=probe->generation)continue;
        out->entries[n].owns_control=owned[n]&&c->session.authenticated&&!c->session.observer&&c->session.ready&&!c->session.ui_version_mismatch&&!memcmp(c->session.owner_token,probe->token,sizeof(probe->token));
        if(keep!=n)out->entries[keep]=out->entries[n];
        keep++;
    }
    out->count=keep;portEXIT_CRITICAL(&ui_lock);
}

void p4_ui_diagnostics(P4UiDiagnostics *out){
    if(out){portENTER_CRITICAL(&ui_lock);*out=ui_diagnostics;portEXIT_CRITICAL(&ui_lock);}
}
static void diagnostic_locked(P4UiDiagnosticReason reason,int error,bool failed){
    ui_diagnostics.last_reason=reason;ui_diagnostics.last_error=error;
    if(failed){
        if(ui_diagnostics.failures<UINT32_MAX)ui_diagnostics.failures++;
        ui_diagnostics.last_failure_reason=reason;ui_diagnostics.last_failure_error=error;
        ui_diagnostics.last_failure_sent_bytes=ui_diagnostics.last_failure_total_bytes=0;
        ui_diagnostics.last_failure_fd=-1;ui_diagnostics.last_failure_kind=P4_UI_MESSAGE_UNKNOWN;ui_diagnostics.last_failure_role=P4_UI_ROLE_UNKNOWN;
    }else if(reason==P4_UI_REASON_CLIENT_FREE&&ui_diagnostics.client_frees<UINT32_MAX)ui_diagnostics.client_frees++;
}
static void diagnostic(P4UiDiagnosticReason reason,int error,bool failed){
    portENTER_CRITICAL(&ui_lock);diagnostic_locked(reason,error,failed);
    portEXIT_CRITICAL(&ui_lock);
}
static void diagnostic_send_failure(P4UiDiagnosticReason reason,int error,const UiClient *client,P4UiMessageKind kind,size_t sent,size_t total){
    portENTER_CRITICAL(&ui_lock);diagnostic_locked(reason,error,true);
    ui_diagnostics.last_failure_sent_bytes=sent>UINT32_MAX?UINT32_MAX:(uint32_t)sent;
    ui_diagnostics.last_failure_total_bytes=total>UINT32_MAX?UINT32_MAX:(uint32_t)total;
    ui_diagnostics.last_failure_fd=client->socket;ui_diagnostics.last_failure_kind=kind;
    ui_diagnostics.last_failure_role=client->session.observer?P4_UI_ROLE_OBSERVER:P4_UI_ROLE_OPERATOR;
    portEXIT_CRITICAL(&ui_lock);
}
static void diagnostic_duration(uint32_t *last,uint32_t *maximum,int64_t elapsed){
    uint32_t us=elapsed<0?0:(uint64_t)elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
    portENTER_CRITICAL(&ui_lock);*last=us;if(us>*maximum)*maximum=us;portEXIT_CRITICAL(&ui_lock);
}
static void diagnostic_time(uint32_t *last,uint32_t *maximum,int64_t began){
    diagnostic_duration(last,maximum,esp_timer_get_time()-began);
}
static const cJSON *field(const cJSON *j,const char *key){return cJSON_GetObjectItemCaseSensitive(j,key);}
static const char *string(const cJSON *j,const char *key){const cJSON *v=field(j,key);return cJSON_IsString(v)?v->valuestring:"";}
static bool same(const char *a,const char *b){return a&&b&&!strcmp(a,b);}
/* Display credit only, never a command, lease renewal or native epoch claim.
 * Match the epoch of the transmitted frame: a runtime epoch may have changed
 * while that frame was in flight. Each socket generation starts with no credit
 * history. Repeated identical acknowledgements are harmless. */
static bool accept_state_ack(UiClient *client,const cJSON *message){
    if(!client||!client->active||!cJSON_IsObject(message)||!same(string(message,"type"),"state_ack"))return false;
    const cJSON *seq=field(message,"seq");
    if(cJSON_GetArraySize(message)!=3||!cJSON_IsNumber(seq)||!isfinite(seq->valuedouble)||
       seq->valuedouble<1.||seq->valuedouble>9007199254740991.||floor(seq->valuedouble)!=seq->valuedouble)return false;
    for(const cJSON *item=message->child;item;item=item->next)
        if(!same(item->string,"type")&&!same(item->string,"seq")&&!same(item->string,"controller_epoch"))return false;
    const uint64_t value=(uint64_t)seq->valuedouble;char epoch[33];bool accepted=false;
    const uint64_t now=(uint64_t)esp_timer_get_time();
    portENTER_CRITICAL(&ui_lock);
    if(value==client->pending_state_sequence){
        p4_ui_commands_epoch(client->pending_state_epoch,epoch);
        if(same(string(message,"controller_epoch"),epoch)){
            client->acked_state_sequence=value;client->acked_state_epoch=client->pending_state_epoch;
            client->acked_state_us=now;client->pending_state_sequence=0;accepted=true;
        }
    }else if(value==client->acked_state_sequence){
        p4_ui_commands_epoch(client->acked_state_epoch,epoch);
        accepted=same(string(message,"controller_epoch"),epoch);
    }
    portEXIT_CRITICAL(&ui_lock);return accepted;
}
static bool hello_needed(const UiClient *client){
    return client->hmi&&!client->session.ready&&(!client->hello_sent||client->hello_epoch!=client->session.epoch||
        (client->session.ui_version_mismatch&&!client->reload_state_sent));
}
static bool state_eligible(const UiClient *client,uint64_t now,uint64_t interval){
    return client->active&&!client->send_failed&&now>=client->retry_state_after_us&&now-client->last_sent_us>=interval&&
        (client->hmi&&!client->session.ready?hello_needed(client):
         !client->pending_state_sequence||(client->session.ui_version_mismatch&&!client->reload_state_sent));
}
static void random_token(char out[33]){uint8_t value[16];esp_fill_random(value,sizeof(value));for(unsigned i=0;i<16;i++)snprintf(out+2*i,3,"%02x",value[i]);}
static bool valid_token(const char *s){if(!s||strlen(s)!=32)return false;for(unsigned i=0;i<32;i++)if(!strchr("0123456789abcdef",s[i]))return false;return true;}
static bool equal_token(const char *a,const char *b){unsigned difference=0;for(unsigned i=0;i<32;i++)difference|=(unsigned char)a[i]^(unsigned char)b[i];return difference==0;}

static bool unique_json(const cJSON *j,unsigned depth,unsigned *budget){
    if(depth>12||!*budget)return false;
    --*budget;
    unsigned siblings=0;
    for(const cJSON *a=j->child;a;a=a->next){
        if(++siblings>(cJSON_IsObject(j)?128U:4096U))return false;
        if(a->string&&strlen(a->string)>96)return false;
    }
    if(j->child&&uxTaskPriorityGet(NULL)<4)vTaskDelay(pdMS_TO_TICKS(1));
    for(const cJSON *a=j->child;a;a=a->next){
        if(cJSON_IsObject(j))for(const cJSON *b=j->child;b!=a;b=b->next)if(a->string&&b->string&&!strcmp(a->string,b->string))return false;
        if(!unique_json(a,depth+1,budget))return false;
    }return true;
}
/* Match the strict JSON grammar used by the existing private API. cJSON alone
 * accepts e.g. leading zeroes and incomplete fractional numbers. */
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
static cJSON *parse_message(const char *text,size_t size){
    if(!text||!size||memchr(text,0,size)||strstr(text,"\\u0000")||!json_number_grammar(text))return NULL;
    unsigned depth=0;bool quoted=false,escaped=false;
    for(size_t i=0;i<size;i++){
        unsigned char ch=(unsigned char)text[i];
        if(quoted){if(escaped)escaped=false;else if(ch=='\\')escaped=true;else if(ch=='"')quoted=false;}
        else if(ch=='"')quoted=true;else if(ch=='{'||ch=='['){if(++depth>12)return NULL;}else if(ch=='}'||ch==']'){if(!depth)return NULL;depth--;}
    }
    if(depth||quoted)return NULL;
    const char *end=NULL;cJSON *j=cJSON_ParseWithLengthOpts(text,size+1,&end,true);
    unsigned budget=8192;
    if(!cJSON_IsObject(j)||!unique_json(j,0,&budget)){cJSON_Delete(j);return NULL;}return j;
}
static PipNcDiagnostic diagnostic_or(PipNcDiagnostic value,uint32_t fallback){return value.id?value:pipnc_diagnostic(fallback);}
static cJSON *reply(const cJSON *message,cJSON *data,PipNcDiagnostic error){
    bool request=same(string(message,"type"),"request");cJSON *out=cJSON_CreateObject();
    cJSON *id=cJSON_Duplicate(field(message,"id"),true);
    bool ok=out&&id&&cJSON_AddStringToObject(out,"type",request?"result":error.id?"error":"ack")&&cJSON_AddItemToObject(out,"id",id);
    if(!ok){cJSON_Delete(out);cJSON_Delete(id);cJSON_Delete(data);return NULL;}
    if(request){
        ok=cJSON_AddBoolToObject(out,"ok",!error.id)!=NULL;
        if(error.id){cJSON *cause=p4_diagnostic_json(error);ok=ok&&cause&&cJSON_AddItemToObject(out,"message",cause);if(!ok)cJSON_Delete(cause);}
        else if(data){ok=ok&&cJSON_AddItemToObject(out,"data",data);if(ok)data=NULL;}
        else ok=ok&&cJSON_AddNullToObject(out,"data");
    }else if(error.id){cJSON *cause=p4_diagnostic_json(error);ok=cause&&cJSON_AddItemToObject(out,"message",cause);if(!ok)cJSON_Delete(cause);}
    else {
        ok=cJSON_AddNumberToObject(out,"handling_ms",0)!=NULL;
        cJSON *commit=data?cJSON_DetachItemFromObjectCaseSensitive(data,"commit"):NULL;
        if(commit&&!cJSON_AddItemToObjectCS(out,"commit",commit)){cJSON_Delete(commit);ok=false;}
    }
    cJSON_Delete(data);if(!ok){cJSON_Delete(out);return NULL;}return out;
}
/* Reserve the entire successful POS ACK before touching persistence. Filling
 * its known boolean/numeric slots after commit performs no allocation. */
static cJSON *prepare_commit_ack(const cJSON *message){
    cJSON *data=cJSON_CreateObject(),*commit=p4_storage_commit_json_prepare();
    if(!data||!commit){cJSON_Delete(data);cJSON_Delete(commit);return NULL;}
    if(!cJSON_AddItemToObjectCS(data,"commit",commit)){cJSON_Delete(data);cJSON_Delete(commit);return NULL;}
    return reply(message,data,pipnc_diagnostic(PIPNC_DIAG_NONE));
}
static void complete_commit_ack(cJSON *ack,const P4StorageCommit *result){
    p4_storage_commit_json_finish(cJSON_GetObjectItemCaseSensitive(ack,"commit"),result);
}
static size_t ws_header(unsigned char *packet,size_t size){
    size_t header=size<126?2:size<=65535?4:10;
    if(!packet)return header;
    packet[0]=0x81;
    if(header==2)packet[1]=(unsigned char)size;
    else if(header==4){packet[1]=126;packet[2]=(unsigned char)(size>>8);packet[3]=(unsigned char)size;}
    else{packet[1]=127;for(unsigned i=0;i<8;i++)packet[2+i]=(unsigned char)((uint64_t)size>>(56-8*i));}
    return header;
}
static bool send_ws_packet(UiClient *client,const unsigned char *packet,size_t total,P4UiMessageKind kind){
    if(!client||!client->active||client->send_failed||!packet)return false;
    /* The SDK may have answered CLOSE while an older state work item was
     * pending. No application frame may follow that closing handshake. */
    if(httpd_ws_get_fd_info(ui_server,client->socket)!=HTTPD_WS_CLIENT_WEBSOCKET){
        client->send_failed=true;
        diagnostic_send_failure(P4_UI_REASON_WRONG_FD,0,client,kind,0,total);
        httpd_sess_trigger_close(ui_server,client->socket);return false;
    }
    bool ok=false,skipped=false;
    const uint64_t began=(uint64_t)esp_timer_get_time(),until=began+100000;
    size_t sent=0,observed=0;int last_error=0;
    const int socket=client->socket;P4UiDiagnosticReason reason=P4_UI_REASON_SOCKET_SEND;
    while(sent<total){
        uint64_t now=(uint64_t)esp_timer_get_time();
        if(now>=until||until-now<1000){reason=P4_UI_REASON_SOCKET_DEADLINE;break;}
        /* Per-call nonblocking leaves receive mode and socket options alone.
         * Plain HTTPD forwards flags unchanged to lwIP. Its TCPIP-task dispatch
         * can still be delayed, so every completed call is deadline-checked. */
        int count=httpd_socket_send(ui_server,socket,(const char*)packet+sent,total-sent,MSG_DONTWAIT);
        if(count>0){
            if((size_t)count>total-sent){last_error=EIO;break;}
            observed=sent+(size_t)count;
            if((uint64_t)esp_timer_get_time()>=until&&
               !(kind==P4_UI_MESSAGE_STATE&&observed==total)){reason=P4_UI_REASON_SOCKET_DEADLINE;break;}
            sent=observed;continue;
        }
        last_error=count<0?errno:0;
        if(count==0||(last_error!=EAGAIN&&last_error!=EWOULDBLOCK&&last_error!=EINTR))break;
        now=(uint64_t)esp_timer_get_time();
        if(kind==P4_UI_MESSAGE_STATE&&observed==0&&(last_error==EAGAIN||last_error==EWOULDBLOCK)){
            /* A snapshot which never entered TCP can be replaced. Leave the
             * worker available for input and build a fresh snapshot later. */
            client->retry_state_after_us=now+50000;
            skipped=true;break;
        }
        if(now>=until||until-now<1000){reason=P4_UI_REASON_SOCKET_DEADLINE;break;}
        if(socket<0||socket>=FD_SETSIZE){last_error=EBADF;break;}
        fd_set writable;FD_ZERO(&writable);FD_SET(socket,&writable);
        uint64_t remaining=until-now;
        struct timeval wait={.tv_sec=0,.tv_usec=(long)(remaining>10000?10000:remaining)};
        int ready=select(socket+1,NULL,&writable,NULL,&wait);
        if(ready<0){last_error=errno;if(last_error!=EINTR)break;}
        /* lwIP/FreeRTOS rounds select waits to milliseconds/ticks; this check
         * never treats a late ready/timeout return as an extended deadline. */
        if((uint64_t)esp_timer_get_time()>=until){reason=P4_UI_REASON_SOCKET_DEADLINE;break;}
    }
    ok=sent==total;
    diagnostic_time(&ui_diagnostics.send_last_us,&ui_diagnostics.send_max_us,(int64_t)began);
    portENTER_CRITICAL(&ui_lock);
    if(ok){if(ui_diagnostics.frames_sent<UINT32_MAX)ui_diagnostics.frames_sent++;}
    else if(skipped){if(ui_diagnostics.states_skipped<UINT32_MAX)ui_diagnostics.states_skipped++;}
    else if(ui_diagnostics.send_failures<UINT32_MAX)ui_diagnostics.send_failures++;
    portEXIT_CRITICAL(&ui_lock);
    if(skipped)return false;
    if(ok)httpd_sess_update_lru_counter(ui_server,socket);
    else{
        client->send_failed=true; /* No later frame after an incomplete write. */
        diagnostic_send_failure(reason,last_error,client,kind,observed,total);
        ESP_LOGW("PipNC-UI","WS send closed: %zu/%zu bytes, %"PRIu64" us, errno %d",observed,total,(uint64_t)esp_timer_get_time()-began,last_error);
        httpd_sess_trigger_close(ui_server,socket);
    }
    return ok;
}
static bool send_ws_text(UiClient *client,const char *text,size_t size,P4UiMessageKind kind){
    if(!client||!client->active||client->send_failed||size>UI_RPC_MAX||(!text&&size))return false;
    size_t header=ws_header(NULL,size);
    unsigned char *packet=heap_caps_malloc(size+header,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    if(!packet)packet=heap_caps_malloc(size+header,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!packet){client->send_failed=true;diagnostic(P4_UI_REASON_OOM,0,true);ESP_LOGW("PipNC-UI","WS packet allocation failed: %zu bytes",size+header);httpd_sess_trigger_close(ui_server,client->socket);return false;}
    ws_header(packet,size);if(size)memcpy(packet+header,text,size);
    bool result=send_ws_packet(client,packet,size+header,kind);heap_caps_free(packet);return result;
}
static bool send_ws_image(UiClient *client,cJSON *message,const P4HmiStatus *status){
    if(!client||!client->active||client->send_failed){cJSON_Delete(message);return false;}
    if(!message){client->send_failed=true;diagnostic(P4_UI_REASON_SERIALIZE,0,true);httpd_sess_trigger_close(ui_server,client->socket);return false;}
    const char *type=string(message,"type");
    const P4UiMessageKind kind=same(type,"state")?P4_UI_MESSAGE_STATE:same(type,"ack")?P4_UI_MESSAGE_ACK:
        same(type,"error")?P4_UI_MESSAGE_ERROR:same(type,"result")?P4_UI_MESSAGE_RESULT:P4_UI_MESSAGE_UNKNOWN;
    int64_t began=esp_timer_get_time();
    size_t size=0;char *payload=(char*)ws_scratch+UI_SEND_HEADER;
    bool formatted=client->hmi?(size=p4_hmi_encode((uint8_t*)payload,UI_SEND_BYTES,message,status))!=0:
        native_program_json_write_precise(message,payload,UI_SEND_BYTES,&size);
    if(formatted){
        diagnostic_time(&ui_diagnostics.format_last_us,&ui_diagnostics.format_max_us,began);
        cJSON_Delete(message);
        size_t header=ws_header(NULL,size);unsigned char *packet=ws_scratch+UI_SEND_HEADER-header;
        ws_header(packet,size);if(client->hmi)packet[0]=0x82;
        return send_ws_packet(client,packet,size+header,kind);
    }
    if(client->hmi){
        size=p4_hmi_encode(NULL,UI_RPC_MAX,message,status);
        const size_t h=ws_header(NULL,size);
        uint8_t *packet=size?heap_caps_malloc(h+size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT):NULL;
        const bool ok=packet&&p4_hmi_encode(packet+h,size,message,status)==size;
        cJSON_Delete(message);
        diagnostic_time(&ui_diagnostics.format_last_us,&ui_diagnostics.format_max_us,began);
        if(ok){ws_header(packet,size);packet[0]=0x82;}
        const bool sent=ok&&send_ws_packet(client,packet,size+h,kind);
        heap_caps_free(packet);
        if(!ok){client->send_failed=true;diagnostic(P4_UI_REASON_SERIALIZE,0,true);httpd_sess_trigger_close(ui_server,client->socket);}
        return sent;
    }
    /* Preserve UI_RPC_MAX and the same precise formatter for rare replies
     * larger than the scratch capacity; never send the failed partial buffer. */
    char *raw=native_program_json_print_precise(message);
    diagnostic_time(&ui_diagnostics.format_last_us,&ui_diagnostics.format_max_us,began);
    cJSON_Delete(message);if(!raw){client->send_failed=true;diagnostic(P4_UI_REASON_SERIALIZE,0,true);ESP_LOGW("PipNC-UI","WS state/reply serialization failed");httpd_sess_trigger_close(ui_server,client->socket);return false;}
    bool result=send_ws_text(client,raw,strlen(raw),kind);cJSON_free(raw);return result;
}
static bool send_ws(UiClient *client,cJSON *message){return send_ws_image(client,message,NULL);}
static bool send_hmi_hello(UiClient *client,uint64_t now){
    uint8_t packet[15];
    ws_header(packet,13);packet[0]=0x82;
    p4_hmi_header(packet+2,P4_HMI_HELLO);
    p4_hmi_put(packet+6,client->session.epoch,8);
    packet[14]=client->session.ui_version_mismatch;
    if(!send_ws_packet(client,packet,sizeof(packet),P4_UI_MESSAGE_UNKNOWN))return false;
    portENTER_CRITICAL(&ui_lock);
    client->hello_sent=true;client->hello_epoch=client->session.epoch;client->last_sent_us=now;
    client->pending_state_sequence=0;client->reload_state_sent=client->session.ui_version_mismatch;
    portEXIT_CRITICAL(&ui_lock);
    return true;
}
static void client_free(void *context){
    UiClient *client=context;if(!client)return;
    diagnostic(P4_UI_REASON_CLIENT_FREE,0,false);
    char owner[33];memcpy(owner,client->session.owner_token,sizeof(owner));
    portENTER_CRITICAL(&ui_lock);client->active=false;if(client->references)client->references--;portEXIT_CRITICAL(&ui_lock);
    p4_ui_program_closed(owner);
    portENTER_CRITICAL(&ui_lock);p4_ui_commands_close(&client->session);portEXIT_CRITICAL(&ui_lock);
}
static bool submit_native(const char *token,uint64_t epoch,const P4ControlRequest *request,PipNcDiagnostic *error){
    bool result=false;portENTER_CRITICAL(&ui_lock);
    for(unsigned i=0;i<UI_CLIENTS;i++)if(clients[i].active&&clients[i].session.epoch==epoch&&same(clients[i].session.owner_token,token)){
        if(p4_ui_manual_busy(&clients[i].session))
            pipnc_diagnostic_fail(error,PIPNC_DIAG_UI_TRANSPORT_22200);
        else result=p4_runtime_control(token,++clients[i].session.broker_sequence,request,false,false,error);
        break;
    }
    portEXIT_CRITICAL(&ui_lock);
    if(!result&&error&&!error->id)pipnc_diagnostic_fail(error,PIPNC_DIAG_UI_TRANSPORT_22201);
    return result;
}
static void pump_work(void *unused){
    const int64_t started=esp_timer_get_time();
    portENTER_CRITICAL(&ui_lock);const int64_t queued=pump_queued_us;pump_queued_us=-1;portEXIT_CRITICAL(&ui_lock);
    if(queued>=0)diagnostic_duration(&ui_diagnostics.pump_queue_last_us,&ui_diagnostics.pump_queue_max_us,started-queued);
    (void)unused;P4RuntimeSnapshot snapshot;P4MachineSettings machine;
    p4_runtime_snapshot(&snapshot);bool have_machine=p4_runtime_machine(&machine);uint64_t now=(uint64_t)esp_timer_get_time();
    for(unsigned i=0;i<UI_CLIENTS;i++)if(clients[i].active){
        portENTER_CRITICAL(&ui_lock);p4_ui_commands_tick(&clients[i].session,&snapshot,now);portEXIT_CRITICAL(&ui_lock);
    }
    p4_ui_program_tick(submit_native,now);
    UiClient *selected=NULL;
    for(unsigned i=0;i<UI_CLIENTS;i++)if(state_eligible(&clients[i],now,50000)&&p4_ui_commands_owned(&clients[i].session)){selected=&clients[i];break;}
    if(!selected)for(unsigned n=0;n<UI_CLIENTS;n++){
        unsigned i=(next_client+n)%UI_CLIENTS;
        if(state_eligible(&clients[i],now,100000)){selected=&clients[i];next_client=(i+1)%UI_CLIENTS;break;}
    }
    if(selected&&hello_needed(selected)){
        send_hmi_hello(selected,now);
    }else if(selected&&have_machine){
        unsigned generation=selected->generation;uint64_t view_id=selected->session.view_id;
        int64_t began=esp_timer_get_time();
        P4UiConnections connections;const bool core=selected->session.view==P4_UI_VIEW_CORE;
        if(core)p4_ui_connections_snapshot(&connections);
        P4HmiStatus image;const uint64_t sequence=++selected->sequence;
        cJSON *message=selected->hmi?p4_ui_hmi_state(&snapshot,&machine,&selected->session,sequence,now,selected->query_token,core?&connections:NULL,&image):
            p4_ui_state_with_connections(&snapshot,&machine,&selected->session,sequence,now,selected->query_token,core?&connections:NULL);
        if(message){
            cJSON *program=cJSON_GetObjectItemCaseSensitive(message,"program");
            if(!p4_ui_program_project(program,&selected->session)){cJSON_Delete(message);message=NULL;}
            else if(selected->hmi){
                const cJSON *progress=field(program,"progress_percent");
                image.bytes[P4_HMI_PROGRESS]=cJSON_IsNumber(progress)?(uint8_t)progress->valuedouble:UINT8_MAX;
                cJSON_DeleteItemFromObjectCaseSensitive(program,"progress_percent");
            }
            if(message&&selected->session.authenticated&&!selected->session.observer&&selected->session.ready){
                uint8_t random[16];char ticket[33];esp_fill_random(random,sizeof(random));
                portENTER_CRITICAL(&ui_lock);p4_ui_commands_grant(&selected->session,random,now,ticket);portEXIT_CRITICAL(&ui_lock);
                cJSON *input=cJSON_AddObjectToObject(message,"manual_input");
                if(!input||!cJSON_AddStringToObject(input,"ticket",ticket)||!cJSON_AddNumberToObject(input,"valid_for_ms",150)||!cJSON_AddNumberToObject(input,"interval_ms",25)){
                    cJSON_Delete(message);message=NULL;
                }
            }
            diagnostic_time(&ui_diagnostics.build_last_us,&ui_diagnostics.build_max_us,began);
            if(send_ws_image(selected,message,selected->hmi?&image:NULL)){
                /* Only one state may enter TCP before the browser confirms
                 * receipt. Build the next snapshot later, never retain a FIFO.
                 * A mismatched old GUI gets one terminal reload notice. */
                const uint64_t completed=(uint64_t)esp_timer_get_time();
                portENTER_CRITICAL(&ui_lock);
                if(selected->active&&selected->generation==generation){
                    selected->last_sent_us=completed;selected->pending_state_sequence=selected->sequence;
                    selected->pending_state_epoch=snapshot.controller_epoch;
                    if(selected->session.ui_version_mismatch)selected->reload_state_sent=true;
                    p4_ui_commands_state_sent(&selected->session,&snapshot,view_id);
                }
                portEXIT_CRITICAL(&ui_lock);
            }
        }else{diagnostic_time(&ui_diagnostics.build_last_us,&ui_diagnostics.build_max_us,began);diagnostic(P4_UI_REASON_OOM,0,true);httpd_sess_trigger_close(ui_server,selected->socket);}
    }
    atomic_store(&pump_pending,false);
}
static void pump_task(void *unused){
    (void)unused;int64_t previous=0;bool have_previous=false;
    for(;;){
        const int64_t woke=esp_timer_get_time();
        if(have_previous)diagnostic_duration(&ui_diagnostics.pump_wake_last_us,&ui_diagnostics.pump_wake_max_us,woke-previous);
        previous=woke;have_previous=true;
        if(!atomic_exchange(&pump_pending,true)){
            portENTER_CRITICAL(&ui_lock);pump_queued_us=esp_timer_get_time();portEXIT_CRITICAL(&ui_lock);
            if(httpd_queue_work(ui_server,pump_work,NULL)!=ESP_OK){
                portENTER_CRITICAL(&ui_lock);pump_queued_us=-1;portEXIT_CRITICAL(&ui_lock);
                atomic_store(&pump_pending,false);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}
esp_err_t p4_ui_start(httpd_handle_t server){
    if(clients||!server)return ESP_ERR_INVALID_STATE;
    clients=heap_caps_calloc(UI_CLIENTS,sizeof(*clients),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);if(!clients)return ESP_ERR_NO_MEM;
    ws_scratch=heap_caps_malloc(UI_SEND_BYTES+UI_SEND_HEADER,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!ws_scratch){heap_caps_free(clients);clients=NULL;return ESP_ERR_NO_MEM;}
    ui_server=server;
    if(xTaskCreatePinnedToCore(pump_task,"p4_ui_pump",4096,NULL,4,NULL,0)!=pdPASS){heap_caps_free(ws_scratch);ws_scratch=NULL;heap_caps_free(clients);clients=NULL;ui_server=NULL;return ESP_ERR_NO_MEM;}
    return ESP_OK;
}
static esp_err_t rpc_status_error(httpd_req_t *r,const char *status,PipNcDiagnostic error);
static bool hmi_uri(const char *uri){return same(uri,"/ws?hmi=1")||same(uri,"/ws?hmi=1&observe=1");}
esp_err_t p4_ui_ws_pre_handshake(httpd_req_t *r){
    if(!hmi_uri(r->uri)&&!same(r->uri,"/ws")&&!same(r->uri,"/ws?observe=1"))return ESP_FAIL;
    if(!p4_ui_same_origin(r)){rpc_status_error(r,"403 Forbidden",pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22219));return ESP_FAIL;}
    return ESP_OK;
}
static bool copy_request_session(UiClient *client,unsigned generation,P4UiSession *session,const cJSON *message,PipNcDiagnostic *error);
static bool short_program_request(const char *action){
    return same(action,"program_pause")||same(action,"program_resume")||same(action,"program_abort")||same(action,"program_override");
}
esp_err_t p4_ui_ws_handler(httpd_req_t *r){
    if(!ui_server)return ESP_FAIL;
    if(r->method==HTTP_GET){
        if(httpd_ws_get_fd_info(ui_server,httpd_req_to_sockfd(r))!=HTTPD_WS_CLIENT_WEBSOCKET)return ESP_FAIL;
        P4RuntimeSnapshot snapshot;p4_runtime_snapshot(&snapshot);UiClient *client=NULL;
        portENTER_CRITICAL(&ui_lock);
        for(unsigned i=0;i<UI_CLIENTS;i++)if(!clients[i].active&&!clients[i].references){client=&clients[i];break;}
        if(client&&connection_serial<UINT32_MAX){unsigned generation=client->generation+1;memset(client,0,sizeof(*client));client->generation=generation;client->public_id=++connection_serial;client->references=1;client->active=true;client->socket=httpd_req_to_sockfd(r);}else client=NULL;
        portEXIT_CRITICAL(&ui_lock);
        if(!client)return ESP_FAIL;
        client->hmi=hmi_uri(r->uri);
        bool observer=p4_ui_observer_uri(r->uri)||same(r->uri,"/ws?hmi=1&observe=1");
        /* This flag selects the normal GUI role, not an authenticated identity.
         * Ownership still requires the original explicit ready/claim flow. */
        portENTER_CRITICAL(&ui_lock);p4_ui_commands_init(&client->session,!observer,observer,snapshot.controller_epoch);portEXIT_CRITICAL(&ui_lock);
        capture_connection(r,client);
        random_token(client->query_token);r->sess_ctx=client;r->free_ctx=client_free;return ESP_OK;
    }
    UiClient *client=r->sess_ctx;if(!client||!client->active)return ESP_FAIL;
    httpd_ws_frame_t frame={0};esp_err_t result=httpd_ws_recv_frame(r,&frame,0);
    if(result!=ESP_OK||frame.type!=(client->hmi?HTTPD_WS_TYPE_BINARY:HTTPD_WS_TYPE_TEXT)||!frame.final||!frame.len||frame.len>UI_FRAME_MAX){diagnostic(P4_UI_REASON_INPUT_FRAME,result,true);return ESP_FAIL;}
    frame.payload=ws_scratch;result=httpd_ws_recv_frame(r,&frame,frame.len);ws_scratch[frame.len]=0;
    if(result==ESP_OK&&client->hmi&&frame.len>=P4_HMI_HEADER_SIZE&&!p4_hmi_version_matches(ws_scratch,frame.len)){
        portENTER_CRITICAL(&ui_lock);
        p4_ui_commands_close(&client->session);client->session.ui_version_mismatch=true;
        portEXIT_CRITICAL(&ui_lock);
        return send_hmi_hello(client,(uint64_t)esp_timer_get_time())?ESP_OK:ESP_FAIL;
    }
    cJSON *message=result==ESP_OK?(client->hmi?p4_hmi_decode(ws_scratch,frame.len):parse_message((char*)ws_scratch,frame.len)):NULL;
    if(!message){diagnostic(P4_UI_REASON_INPUT_FRAME,result,true);return ESP_FAIL;}
    const char *type=string(message,"type");
    if(same(type,"ready")){
        const cJSON *version=field(message,"ui_version");
        if(cJSON_IsNumber(version)&&isfinite(version->valuedouble)&&version->valuedouble>=1.&&
           version->valuedouble<=UINT32_MAX&&floor(version->valuedouble)==version->valuedouble){
            portENTER_CRITICAL(&ui_lock);client->requested_ui_version=(uint32_t)version->valuedouble;portEXIT_CRITICAL(&ui_lock);
        }
    }
    /* Legacy sockets can receive the reload notice, but cannot become ready.
     * On HMI sockets, readiness also gates STOP and requests before dispatch. */
    if((!client->hmi&&!client->session.ready)||(client->hmi&&!client->session.ready&&!same(type,"ready"))){
        cJSON_Delete(message);return ESP_OK;
    }
    bool sent=true;
    if(same(type,"state_ack")){
        /* No ACK-of-ACK and no path through the native command module. */
        sent=client->socket==httpd_req_to_sockfd(r)&&accept_state_ack(client,message);
    }else if(same(type,"request")){
        const char *action=string(message,"action");char epoch[33];p4_ui_commands_epoch(client->session.epoch,epoch);
        bool barrier=same(action,"state_barrier")&&same(string(message,"controller_epoch"),epoch)&&cJSON_IsString(field(message,"id"));
        if(barrier)sent=send_ws(client,reply(message,NULL,pipnc_diagnostic(PIPNC_DIAG_NONE)));
        else if(short_program_request(action)&&cJSON_GetArraySize(message)==5&&cJSON_IsString(field(message,"id"))&&cJSON_IsObject(field(message,"data"))){
            PipNcDiagnostic error={0};cJSON *data=NULL;P4UiSession *session=heap_caps_malloc(sizeof(*session),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
            if(!session)session=heap_caps_malloc(sizeof(*session),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            if(session&&copy_request_session(client,client->generation,session,message,&error)){
                p4_ui_commands_epoch(session->epoch,epoch);
                if(!same(string(message,"controller_epoch"),epoch))error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22202);
                else if(!session->authenticated||session->observer||!session->ready||session->ui_version_mismatch||!p4_ui_commands_owned(session))error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22203);
                else data=p4_ui_program_request(session,action,field(message,"data"),submit_native,&error);
            }else if(!error.id)error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22204);
            heap_caps_free(session);sent=send_ws(client,reply(message,data,data?pipnc_diagnostic(PIPNC_DIAG_NONE):diagnostic_or(error,PIPNC_DIAG_UI_TRANSPORT_22214)));
        }else sent=send_ws(client,reply(message,NULL,pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22218)));
    }else{
        PipNcDiagnostic error={0};bool ok;
        if(p4_ui_commands_bulk(message))ok=false,error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22205);
        else {portENTER_CRITICAL(&ui_lock);ok=p4_ui_commands_handle(&client->session,message,(uint64_t)esp_timer_get_time(),&error);portEXIT_CRITICAL(&ui_lock);}
        if(ok&&same(type,"ready")&&!client->session.ui_version_mismatch)client->reload_state_sent=false;
        if(same(type,"command"))sent=send_ws(client,reply(message,NULL,ok?pipnc_diagnostic(PIPNC_DIAG_NONE):diagnostic_or(error,PIPNC_DIAG_UI_TRANSPORT_22215)));
    }
    cJSON_Delete(message);return sent?ESP_OK:ESP_FAIL;
}

static UiClient *retain_request(httpd_req_t *r,unsigned *generation){
    char token[64];if(httpd_req_get_hdr_value_str(r,"X-PipNC-Session",token,sizeof(token))!=ESP_OK||!valid_token(token))return NULL;
    UiClient *client=NULL;portENTER_CRITICAL(&ui_lock);
    for(unsigned i=0;i<UI_CLIENTS;i++)if(clients[i].active&&equal_token(token,clients[i].query_token)){
        client=&clients[i];client->references++;*generation=client->generation;break;
    }
    portEXIT_CRITICAL(&ui_lock);return client;
}
static bool client_current(UiClient *client,unsigned generation){
    bool current;portENTER_CRITICAL(&ui_lock);current=client->active&&client->generation==generation;portEXIT_CRITICAL(&ui_lock);return current;
}
/* Persistent commands share the original monotonically increasing command
 * IDs with short WS commands. Reserve the live ID before copying a session;
 * the file worker must never hold ui_lock during SD work. */
static bool copy_request_session(UiClient *client,unsigned generation,P4UiSession *session,const cJSON *message,PipNcDiagnostic *error){
    const bool command=same(string(message,"type"),"command")&&p4_ui_commands_bulk(message);
    const cJSON *id=field(message,"id");
    bool ok=true;
    portENTER_CRITICAL(&ui_lock);
    if(!client->active||client->generation!=generation||
       !client->session.ready||client->session.ui_version_mismatch)ok=false;
    else if(command&&(!cJSON_IsNumber(id)||!isfinite(id->valuedouble)||id->valuedouble<1.||
             id->valuedouble>9007199254740991.||floor(id->valuedouble)!=id->valuedouble||
             id->valuedouble<=(double)client->session.client_sequence))ok=false;
    if(ok){
        memcpy(session,&client->session,sizeof(*session));
        if(command)client->session.client_sequence=(uint64_t)id->valuedouble;
    }
    portEXIT_CRITICAL(&ui_lock);
    if(!ok)pipnc_diagnostic_fail(error,PIPNC_DIAG_UI_TRANSPORT_22206);
    return ok;
}
static void release_request(UiClient *client){portENTER_CRITICAL(&ui_lock);if(client->references)client->references--;portEXIT_CRITICAL(&ui_lock);}
static esp_err_t send_rpc_image(httpd_req_t *r,cJSON *message,bool hmi){
    size_t size=0;
    char *raw=NULL;
    if(message&&hmi){
        size=p4_hmi_encode(NULL,SIZE_MAX,message,NULL);
        if(size)raw=heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(raw&&p4_hmi_encode((uint8_t*)raw,size,message,NULL)!=size){heap_caps_free(raw);raw=NULL;}
    }else if(message){
        raw=native_program_json_print_precise(message);
        if(raw)size=strlen(raw);
    }
    cJSON_Delete(message);
    if(!raw){
        httpd_resp_set_status(r,"500 Internal Server Error");httpd_resp_set_type(r,"application/json");
        httpd_resp_set_hdr(r,"Cache-Control","no-store");
        if(httpd_resp_send(r,"{\"ok\":false,\"message\":{\"id\":22208,\"params\":{}}}",HTTPD_RESP_USE_STRLEN)!=ESP_OK)httpd_sess_trigger_close(r->handle,httpd_req_to_sockfd(r));
        return ESP_FAIL;
    }
    httpd_resp_set_type(r,hmi?"application/octet-stream":"application/json");httpd_resp_set_hdr(r,"Cache-Control","no-store");
    const char *p=raw;size_t remaining=size;esp_err_t result=ESP_OK;
    while(result==ESP_OK&&remaining){
        size_t n=remaining;if(n>4096)n=4096;
        result=httpd_resp_send_chunk(r,p,(ssize_t)n);p+=n;remaining-=n;
        /* Bound only bulk RPC bursts. Wait after a successful nonlast chunk,
         * never catch up after a blocked send; small replies do not wait. */
        if(result==ESP_OK&&remaining)vTaskDelay(pdMS_TO_TICKS(32));
    }
    if(result==ESP_OK)result=httpd_resp_send_chunk(r,NULL,0);
    /* Async completion does not close an incomplete chunked HTTP response. */
    if(result!=ESP_OK)httpd_sess_trigger_close(r->handle,httpd_req_to_sockfd(r));
    if(hmi)heap_caps_free(raw);else cJSON_free(raw);
    return result;
}
static esp_err_t send_rpc(httpd_req_t *r,cJSON *message){return send_rpc_image(r,message,false);}
static esp_err_t rpc_status_error(httpd_req_t *r,const char *status,PipNcDiagnostic error){
    cJSON *message=cJSON_CreateObject();
    if(!message||!cJSON_AddBoolToObject(message,"ok",false)||!p4_message_put(message,"message",p4_diagnostic_json(error))){
        cJSON_Delete(message);return send_rpc(r,NULL);
    }
    httpd_resp_set_status(r,status);return send_rpc(r,message);
}
esp_err_t p4_ui_rpc(httpd_req_t *r){
    if(!p4_ui_same_origin(r))return rpc_status_error(r,"403 Forbidden",pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22219));
    unsigned generation=0;UiClient *client=retain_request(r,&generation);if(!client)return rpc_status_error(r,"403 Forbidden",pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22221));
    P4UiSession *session=heap_caps_malloc(sizeof(*session),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!session){release_request(client);return send_rpc(r,NULL);}
    portENTER_CRITICAL(&ui_lock);memcpy(session,&client->session,sizeof(*session));portEXIT_CRITICAL(&ui_lock);
    char *raw=NULL;cJSON *message=NULL,*data=NULL,*response=NULL;PipNcDiagnostic error={0};bool accepted_start=false;
    if(r->content_len<=0||r->content_len>UI_RPC_MAX)error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22207);
    else if(!(raw=heap_caps_malloc((size_t)r->content_len+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)))error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22208);
    else{
        size_t read=0;unsigned timeouts=0;const int64_t began=esp_timer_get_time();
        while(read<(size_t)r->content_len){
            if(esp_timer_get_time()-began>INT64_C(30000000))break;
            int count=httpd_req_recv(r,raw+read,(size_t)r->content_len-read);
            if(count==HTTPD_SOCK_ERR_TIMEOUT&&++timeouts<3)continue;
            if(count<=0||(size_t)count>(size_t)r->content_len-read)break;
            read+=(size_t)count;timeouts=0;
        }
        raw[read]=0;if(read==(size_t)r->content_len)message=client->hmi?p4_hmi_decode((const uint8_t*)raw,read):parse_message(raw,read);
        if(!message)error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22209);
    }
    if(message&&copy_request_session(client,generation,session,message,&error)){
        const char *type=string(message,"type"),*action=string(message,"action");
        if(same(type,"command")&&p4_ui_commands_bulk(message)){
            response=prepare_commit_ack(message);
            if(response){
                P4StorageCommit commit={0};bool ok=p4_ui_commands_handle_result(session,message,(uint64_t)esp_timer_get_time(),&commit,&error);
                if(ok)complete_commit_ack(response,&commit);
                else {cJSON_Delete(response);response=reply(message,NULL,diagnostic_or(error,PIPNC_DIAG_UI_TRANSPORT_22216));}
            }else error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22210);
        }else if(same(type,"request")&&cJSON_IsString(field(message,"id"))&&cJSON_IsObject(field(message,"data"))){
            char epoch[33];p4_ui_commands_epoch(session->epoch,epoch);
            if(!same(string(message,"controller_epoch"),epoch))error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22202);
            else if(p4_ui_query_handles(action))data=p4_ui_query(session,action,field(message,"data"),&error);
            else if(p4_ui_program_handles(action))data=p4_ui_program_request(session,action,field(message,"data"),submit_native,&error);
            else error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22211);
            accepted_start=data&&same(action,"program_start");
            response=reply(message,data,data?pipnc_diagnostic(PIPNC_DIAG_NONE):diagnostic_or(error,PIPNC_DIAG_UI_TRANSPORT_22217));data=NULL;
        }else error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22212);
    }else if(!error.id)error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22213);
    if(!client_current(client,generation)){cJSON_Delete(response);response=NULL;error=pipnc_diagnostic(PIPNC_DIAG_UI_TRANSPORT_22213);}
    const bool have_response=response!=NULL;
    esp_err_t result=have_response?send_rpc_image(r,response,client->hmi):rpc_status_error(r,"409 Conflict",diagnostic_or(error,PIPNC_DIAG_UI_TRANSPORT_22217));response=NULL;
    if(accepted_start)p4_ui_program_reply(session->owner_token,have_response&&result==ESP_OK&&client_current(client,generation));
    cJSON_Delete(message);heap_caps_free(raw);heap_caps_free(session);release_request(client);return result;
}
