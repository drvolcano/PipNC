"""Offline execution of the public GUI HTTP module and admin Base64 codec.

Only ESP HTTPD/FreeRTOS, immutable asset data and existing admin-key lookup are
mocked. All request/auth/origin/encoding/ETag/chunk/queue logic is the real
p4_ui_http.c. No sockets, SDK tasks, devices, real keys or file mutation.

python3 tests/esp32-p4/test_ui_http.py -v
python3 tests/esp32-p4/test_ui_http.py --sanitize -v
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

HTTP_HEADER = r'''
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_STATE -2
#define ESP_ERR_NO_MEM -3
#define HTTPD_404_NOT_FOUND 404
#define HTTPD_403_FORBIDDEN 403
typedef struct {char name[48],value[512];} MockHeader;
typedef struct httpd_req {
 const char *uri,*authorization,*host,*origin,*encoding,*etag;
 char status[48],type[96];MockHeader response_headers[16];unsigned header_count;
 unsigned char body[16384];size_t body_size;unsigned sends,chunks,terminal_chunks;
 unsigned fail_chunk_at;bool get_header_error;
} httpd_req_t;
size_t httpd_req_get_hdr_value_len(httpd_req_t*,const char*);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t*,const char*,char*,size_t);
esp_err_t httpd_resp_set_status(httpd_req_t*,const char*);
esp_err_t httpd_resp_set_hdr(httpd_req_t*,const char*,const char*);
esp_err_t httpd_resp_set_type(httpd_req_t*,const char*);
esp_err_t httpd_resp_sendstr(httpd_req_t*,const char*);
esp_err_t httpd_resp_send(httpd_req_t*,const char*,ssize_t);
esp_err_t httpd_resp_send_chunk(httpd_req_t*,const char*,ssize_t);
esp_err_t httpd_resp_send_err(httpd_req_t*,int,const char*);
esp_err_t httpd_req_async_handler_begin(httpd_req_t*,httpd_req_t**);
esp_err_t httpd_req_async_handler_complete(httpd_req_t*);
'''
RTOS_HEADER = r'''
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef void *QueueHandle_t;
typedef void (*TaskFunction_t)(void*);
#define portMAX_DELAY UINT32_MAX
#define pdTRUE 1
#define pdPASS 1
QueueHandle_t xQueueCreate(unsigned,size_t);
int xQueueSend(QueueHandle_t,const void*,unsigned);
int xQueueReceive(QueueHandle_t,void*,uint32_t);
void vQueueDelete(QueueHandle_t);
int xTaskCreatePinnedToCore(TaskFunction_t,const char*,unsigned,void*,unsigned,void*,int);
void vTaskDelete(void*);
'''

HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "p4_assets.h"
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);abort();}}while(0)
static const char KEY[]="0123456789abcdef0123456789abcdef0123456789abcdef";
static const char *admin=KEY;
const char *p4_admin_token(void){return admin;}
static const char *request_header(httpd_req_t *r,const char *name){
 if(!strcasecmp(name,"Authorization"))return r->authorization;
 if(!strcasecmp(name,"Host"))return r->host;
 if(!strcasecmp(name,"Origin"))return r->origin;
 if(!strcasecmp(name,"Accept-Encoding"))return r->encoding;
 if(!strcasecmp(name,"If-None-Match"))return r->etag;
 return NULL;
}
size_t httpd_req_get_hdr_value_len(httpd_req_t *r,const char *n){const char *s=request_header(r,n);return s?strlen(s):0;}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r,const char *n,char *out,size_t size){
 const char *s=request_header(r,n);if(!s||strlen(s)>=size||r->get_header_error)return ESP_FAIL;strcpy(out,s);return ESP_OK;
}
esp_err_t httpd_resp_set_status(httpd_req_t *r,const char *s){CHECK(strlen(s)<sizeof(r->status));strcpy(r->status,s);return ESP_OK;}
esp_err_t httpd_resp_set_type(httpd_req_t *r,const char *s){CHECK(strlen(s)<sizeof(r->type));strcpy(r->type,s);return ESP_OK;}
esp_err_t httpd_resp_set_hdr(httpd_req_t *r,const char *n,const char *s){
 CHECK(r->header_count<16);MockHeader *h=&r->response_headers[r->header_count++];CHECK(strlen(n)<sizeof(h->name));CHECK(strlen(s)<sizeof(h->value));strcpy(h->name,n);strcpy(h->value,s);return ESP_OK;
}
static const char *response_header(const httpd_req_t *r,const char *n){for(unsigned i=0;i<r->header_count;i++)if(!strcasecmp(r->response_headers[i].name,n))return r->response_headers[i].value;return NULL;}
esp_err_t httpd_resp_send(httpd_req_t *r,const char *p,ssize_t n){
 r->sends++;CHECK(n>=0);CHECK((size_t)n<=sizeof(r->body)-r->body_size);if(n){CHECK(p);memcpy(r->body+r->body_size,p,(size_t)n);r->body_size+=(size_t)n;}return ESP_OK;
}
esp_err_t httpd_resp_sendstr(httpd_req_t *r,const char *p){return httpd_resp_send(r,p,(ssize_t)strlen(p));}
esp_err_t httpd_resp_send_chunk(httpd_req_t *r,const char *p,ssize_t n){
 r->chunks++;if(r->fail_chunk_at==r->chunks)return -55;CHECK(n>=0&&n<=4096);if(!n){CHECK(!p);r->terminal_chunks++;return ESP_OK;}CHECK(p);CHECK((size_t)n<=sizeof(r->body)-r->body_size);memcpy(r->body+r->body_size,p,(size_t)n);r->body_size+=(size_t)n;return ESP_OK;
}
esp_err_t httpd_resp_send_err(httpd_req_t *r,int code,const char *p){snprintf(r->status,sizeof(r->status),"%d",code);return httpd_resp_sendstr(r,p);}
static unsigned begin_calls,complete_calls,queue_sends,queue_deletes,task_deletes;
static bool begin_fails,queue_fails,create_fails,task_fails,queued;
static httpd_req_t copied,*pending;
static TaskFunction_t worker;
static int queue_object;
esp_err_t httpd_req_async_handler_begin(httpd_req_t *r,httpd_req_t **out){begin_calls++;if(begin_fails)return -77;copied=*r;*out=&copied;return ESP_OK;}
esp_err_t httpd_req_async_handler_complete(httpd_req_t *r){CHECK(r==&copied);complete_calls++;return ESP_OK;}
QueueHandle_t xQueueCreate(unsigned n,size_t size){CHECK(n==8&&size==sizeof(httpd_req_t*));return create_fails?NULL:&queue_object;}
int xQueueSend(QueueHandle_t q,const void *p,unsigned ticks){CHECK(q==&queue_object&&ticks==0);queue_sends++;if(queue_fails)return 0;CHECK(!queued);pending=*(httpd_req_t*const*)p;queued=true;return pdTRUE;}
int xQueueReceive(QueueHandle_t q,void *p,uint32_t ticks){CHECK(q==&queue_object&&ticks==portMAX_DELAY);if(!queued)return 0;*(httpd_req_t**)p=pending;queued=false;return pdTRUE;}
void vQueueDelete(QueueHandle_t q){CHECK(q==&queue_object);queue_deletes++;}
int xTaskCreatePinnedToCore(TaskFunction_t fn,const char *name,unsigned stack,void *arg,unsigned priority,void *handle,int core){CHECK(!strcmp(name,"p4_ui_assets")&&stack==8192&&!arg&&priority==2&&!handle&&core==0);worker=fn;return task_fails?0:pdPASS;}
void vTaskDelete(void *p){CHECK(!p);task_deletes++;}
static unsigned char identity[9007],compressed[4503];
static bool last_gzip;
bool p4_assets_find(const char *uri,bool gzip,P4Asset *asset){
 if(!uri||(!strcmp(uri,"/unknown")))return false;
 bool known=!strcmp(uri,"/")||!strncmp(uri,"/?",2)||!strcmp(uri,"/panel.html")||!strncmp(uri,"/panel.html?",12)||!strcmp(uri,"/panel.js")||!strcmp(uri,"/icon-192.png");if(!known)return false;
 last_gzip=gzip&&strcmp(uri,"/icon-192.png");
 *asset=(P4Asset){uri,!strcmp(uri,"/icon-192.png")?"image/png":"text/html; charset=utf-8",last_gzip?compressed:identity,last_gzip?sizeof(compressed):sizeof(identity),last_gzip?"gzip":NULL,last_gzip?"\"gzip-hash\"":"\"identity-hash\"","decoded-content-hash"};return true;
}

#include "@ROOT@/src/firmware/main/p4_ui_http.c"
#include "@ROOT@/src/backend/diagnostic.h"
/* This fixture owns HTTP/auth/handshake policy; actual descriptor JSON and
 * sender ownership are covered by the transport fixture. Keep the typed
 * response boundary observable here, without a second serializer mock. */
static PipNcDiagnostic handshake_error;
static unsigned handshake_errors;
static esp_err_t rpc_status_error(httpd_req_t *request,const char *status,PipNcDiagnostic diagnostic){
 handshake_error=diagnostic;handshake_errors++;
 return httpd_resp_set_status(request,status);
}
@WS_HANDSHAKE@

static void authorization(char out[160],const unsigned char *plain,size_t n){size_t size;memcpy(out,"Basic ",6);CHECK(mbedtls_base64_encode((unsigned char*)out+6,153,&size,plain,n)==0);out[size+6]=0;}
static void valid_authorization(char out[160]){char plain[55];snprintf(plain,sizeof(plain),"pipnc:%s",KEY);authorization(out,(const unsigned char*)plain,54);}
static httpd_req_t request(void){httpd_req_t r={0};r.uri="/";return r;}
static void test_auth(void){
 httpd_req_t r=request();char auth[160];valid_authorization(auth);r.authorization=auth;CHECK(p4_ui_basic_authenticated(&r));
 admin=NULL;CHECK(!p4_ui_basic_authenticated(&r));admin="";CHECK(!p4_ui_basic_authenticated(&r));admin="short";CHECK(!p4_ui_basic_authenticated(&r));admin=KEY;
 r.authorization=NULL;CHECK(!p4_ui_basic_authenticated(&r));r.authorization="Bearer not-a-key";CHECK(!p4_ui_basic_authenticated(&r));r.authorization="Basic !!!!";CHECK(!p4_ui_basic_authenticated(&r));r.authorization="Basic ";CHECK(!p4_ui_basic_authenticated(&r));
 const char *invalid[]={"pipnc:pipnc","admin:0123456789abcdef0123456789abcdef0123456789abcdef","pipnc:0123456789abcdef0123456789abcdef0123456789abcdee","pipnc:0123456789abcdef0123456789abcdef0123456789abcdefx"};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++){authorization(auth,(const unsigned char*)invalid[i],strlen(invalid[i]));r.authorization=auth;CHECK(!p4_ui_basic_authenticated(&r));}
 unsigned char embedded[54];memcpy(embedded,"pipnc:",6);memcpy(embedded+6,KEY,48);embedded[17]=0;authorization(auth,embedded,sizeof(embedded));CHECK(!p4_ui_basic_authenticated(&r));
 valid_authorization(auth);r.authorization=auth;r.get_header_error=true;CHECK(!p4_ui_basic_authenticated(&r));r.get_header_error=false;
 char huge[200];memset(huge,'A',sizeof(huge));huge[sizeof(huge)-1]=0;r.authorization=huge;CHECK(!p4_ui_basic_authenticated(&r));
}
static void test_origin(void){
 httpd_req_t r=request();r.host="espnc.local";r.origin="http://espnc.local";CHECK(p4_ui_same_origin(&r));r.host="192.0.2.1:8080";r.origin="http://192.0.2.1:8080";CHECK(p4_ui_same_origin(&r));r.host="[::1]:80";r.origin="http://[::1]:80";CHECK(p4_ui_same_origin(&r));
 const char *bad[]={NULL,"null","http://evil.invalid","https://espnc.local","http://espnc.local/","http://espnc.local:80","http://espnc.local.evil.invalid","http://user@espnc.local"};r.host="espnc.local";
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){r.origin=bad[i];CHECK(!p4_ui_same_origin(&r));}
 r.origin="http://espnc.local";r.host=NULL;CHECK(!p4_ui_same_origin(&r));r.host="espnc.local\r\nInjected: yes";CHECK(!p4_ui_same_origin(&r));r.host="espnc.local/path";CHECK(!p4_ui_same_origin(&r));r.host="espnc.local";r.get_header_error=true;CHECK(!p4_ui_same_origin(&r));
}
static void test_observer(void){
 const char *yes[]={"/?observe=1","/panel.html?observe=1","/ws?observe=1"};for(unsigned i=0;i<3;i++)CHECK(p4_ui_observer_uri(yes[i]));
 const char *no[]={NULL,"/","/ws","/?observe=0","/?observe=10","/?observe=true","/?observe=1&x=1","/?x=1&observe=1","/?Observe=1","/?observe=%31","/?observe=1#fragment"};for(unsigned i=0;i<sizeof(no)/sizeof(*no);i++)CHECK(!p4_ui_observer_uri(no[i]));
}
static void test_ws_handshake(void){
 httpd_req_t r=request();r.uri="/ws";r.host="espnc.local";r.origin="http://espnc.local";
 CHECK(p4_ui_ws_pre_handshake(&r)==ESP_OK);CHECK(!response_header(&r,"WWW-Authenticate")&&!handshake_errors);
 admin="";CHECK(p4_ui_ws_pre_handshake(&r)==ESP_OK);admin=KEY;
 char auth[160];valid_authorization(auth);r=request();r.uri="/ws";r.host="espnc.local";r.origin="http://espnc.local";r.authorization=auth;CHECK(p4_ui_ws_pre_handshake(&r)==ESP_OK);
 r=request();r.uri="/ws";r.host="espnc.local";r.authorization=auth;CHECK(p4_ui_ws_pre_handshake(&r)==ESP_FAIL);CHECK(!strcmp(r.status,"403 Forbidden")&&handshake_error.id==PIPNC_DIAG_UI_TRANSPORT_22219);
 r=request();r.uri="/ws";r.host="espnc.local";r.origin="http://evil.invalid";r.authorization=auth;CHECK(p4_ui_ws_pre_handshake(&r)==ESP_FAIL);CHECK(!strcmp(r.status,"403 Forbidden")&&handshake_error.id==PIPNC_DIAG_UI_TRANSPORT_22219);
 r=request();r.uri="/ws?observe=1";r.host="espnc.local";r.origin="http://espnc.local";CHECK(p4_ui_ws_pre_handshake(&r)==ESP_OK);
 r=request();r.uri="/ws?observe=1";r.host="espnc.local";CHECK(p4_ui_ws_pre_handshake(&r)==ESP_FAIL);CHECK(!strcmp(r.status,"403 Forbidden")&&handshake_error.id==PIPNC_DIAG_UI_TRANSPORT_22219);
 CHECK(handshake_errors==3);
 const char *hmi[]={"/ws?hmi=1","/ws?hmi=1&observe=1"};
 for(unsigned i=0;i<2;i++){
  r=request();r.uri=hmi[i];r.host="espnc.local";r.origin="http://espnc.local";CHECK(p4_ui_ws_pre_handshake(&r)==ESP_OK);
  r.origin="http://evil.invalid";CHECK(p4_ui_ws_pre_handshake(&r)==ESP_FAIL);
 }
 r=request();r.uri="/ws?observe=10";r.host="espnc.local";r.origin="http://espnc.local";r.authorization=auth;CHECK(p4_ui_ws_pre_handshake(&r)==ESP_FAIL);
}
static void test_encoding(void){
 const char *no[]={NULL,"","br","identity","gzip;q=0","gzip; q=0.000","gzip;q=0, *;q=1","*;q=1,gzip;q=0","*;q=0","gzip;q=2","gzip;q=-1","gzip;q=NaN"};
 const char *yes[]={"gzip","br, gzip","gzip;q=1","gzip; q=0.5","*","*;q=0.5","br;q=1, *;q=0.2"};
 for(unsigned i=0;i<sizeof(no)/sizeof(*no);i++){httpd_req_t r=request();r.encoding=no[i];CHECK(!gzip_accepted(&r));}
 for(unsigned i=0;i<sizeof(yes)/sizeof(*yes);i++){httpd_req_t r=request();r.encoding=yes[i];CHECK(gzip_accepted(&r));}
}
static void test_encoding_strict(void){
 /* Content-coding tokens/quality parameter names are case-insensitive; q=0
  * must win over a wildcard even when token spelling is mixed case. */
 httpd_req_t r=request();r.encoding="GZIP;q=0, *;q=1";CHECK(!gzip_accepted(&r));
 r.encoding="gzip;Q=0";CHECK(!gzip_accepted(&r));r.encoding="GZip";CHECK(gzip_accepted(&r));
 r.encoding="gzip;q=0.5junk";CHECK(!gzip_accepted(&r));
}
static void test_binary(void){
 httpd_req_t r=request();CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(r.body_size==sizeof(identity));CHECK(!memcmp(r.body,identity,sizeof(identity)));CHECK(r.chunks==4&&r.terminal_chunks==1);CHECK(!response_header(&r,"Content-Encoding"));CHECK(!strcmp(response_header(&r,"ETag"),"\"identity-hash\""));CHECK(!strcmp(response_header(&r,"Vary"),"Accept-Encoding"));CHECK(!strcmp(response_header(&r,"X-Content-Type-Options"),"nosniff"));CHECK(strstr(response_header(&r,"Content-Security-Policy"),"script-src 'self'"));
 const char *csp=response_header(&r,"Content-Security-Policy");
 CHECK(strstr(csp,"'wasm-unsafe-eval'")&&strstr(csp,"worker-src 'self'"));
 CHECK(!strstr(csp,"'unsafe-eval'")&&!strstr(csp,"worker-src blob:")&&!strstr(csp,"script-src *"));
 r=request();r.encoding="gzip";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(last_gzip);CHECK(r.body_size==sizeof(compressed)&&!memcmp(r.body,compressed,sizeof(compressed)));CHECK(r.chunks==3&&r.terminal_chunks==1);CHECK(!strcmp(response_header(&r,"Content-Encoding"),"gzip"));
 r=request();r.uri="/icon-192.png";r.encoding="gzip";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(!last_gzip);CHECK(r.body_size==sizeof(identity));CHECK(!strcmp(r.type,"image/png"));
}
static void test_etag(void){
 httpd_req_t r=request();r.etag="\"identity-hash\"";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(!strcmp(r.status,"304 Not Modified"));CHECK(r.sends==1&&!r.body_size&&!r.chunks);
 r=request();r.etag="\"identity-hash\"";r.encoding="gzip";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(!*r.status&&r.body_size==sizeof(compressed));
 r=request();r.etag="\"gzip-hash\"";r.encoding="gzip";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(!strcmp(r.status,"304 Not Modified"));CHECK(!r.body_size&&!r.chunks);
 r=request();r.etag="\"identity-hash\"";r.encoding="gzip;q=0,*;q=1";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(!strcmp(r.status,"304 Not Modified"));CHECK(!response_header(&r,"Content-Encoding"));
}
static void test_send_errors(void){httpd_req_t r=request();r.uri="/unknown";CHECK(p4_ui_asset_response(&r)==ESP_OK);CHECK(!strcmp(r.status,"404")&&!r.chunks);r=request();r.fail_chunk_at=2;CHECK(p4_ui_asset_response(&r)==-55);CHECK(r.body_size==4096&&r.chunks==2&&!r.terminal_chunks);r=request();r.fail_chunk_at=4;CHECK(p4_ui_asset_response(&r)==-55);CHECK(r.body_size==sizeof(identity)&&!r.terminal_chunks);}
static void test_start(void){
 create_fails=true;CHECK(p4_ui_assets_start()==ESP_ERR_NO_MEM);CHECK(!asset_jobs);create_fails=false;task_fails=true;CHECK(p4_ui_assets_start()==ESP_ERR_NO_MEM);CHECK(!asset_jobs&&queue_deletes==1);task_fails=false;CHECK(p4_ui_assets_start()==ESP_OK);CHECK(asset_jobs&&worker);CHECK(p4_ui_assets_start()==ESP_ERR_INVALID_STATE);
}
static void test_handler_auth(void){
 CHECK(p4_ui_assets_start()==ESP_OK);
 const char *uris[]={"/","/?observe=0","/panel.html","/panel.html?observe=1","/panel.js","/icon-192.png"};
 for(unsigned i=0;i<sizeof(uris)/sizeof(*uris);i++){
  httpd_req_t r=request();r.uri=uris[i];admin=i%2?"":KEY;
  CHECK(p4_ui_asset_handler(&r)==ESP_OK);CHECK(begin_calls==i+1&&!r.header_count&&!r.body_size);
  worker(NULL);CHECK(complete_calls==i+1&&copied.body_size>0);
  CHECK(!response_header(&copied,"WWW-Authenticate")&&!strcmp(response_header(&copied,"X-Frame-Options"),"DENY"));
 }
 admin=KEY;
}
static void test_lifecycle(void){
 CHECK(p4_ui_assets_start()==ESP_OK);httpd_req_t r=request();r.uri="/?observe=1";CHECK(p4_ui_asset_handler(&r)==ESP_OK);CHECK(queued&&begin_calls==1&&!complete_calls);worker(NULL);CHECK(!queued&&complete_calls==1&&task_deletes==1);CHECK(copied.body_size==sizeof(identity));
 queue_fails=true;r=request();r.uri="/panel.js";CHECK(p4_ui_asset_handler(&r)==ESP_OK);CHECK(begin_calls==2&&complete_calls==2&&!strncmp(copied.status,"503",3));queue_fails=false;
 begin_fails=true;r=request();r.uri="/panel.js";CHECK(p4_ui_asset_handler(&r)==-77);CHECK(begin_calls==3&&complete_calls==2);begin_fails=false;
 r=request();r.uri="/panel.js";r.fail_chunk_at=1;CHECK(p4_ui_asset_handler(&r)==ESP_OK);worker(NULL);CHECK(complete_calls==3&&copied.body_size==0);
}
int main(int argc,char **argv){
 CHECK(argc==2);for(size_t i=0;i<sizeof(identity);i++)identity[i]=(unsigned char)(i*37);for(size_t i=0;i<sizeof(compressed);i++)compressed[i]=(unsigned char)(i*17);
 const char *names[]={"auth","origin","observer","ws_handshake","encoding","encoding_strict","binary","etag","send_errors","start","handler_auth","lifecycle"};
 void (*tests[])(void)={test_auth,test_origin,test_observer,test_ws_handshake,test_encoding,test_encoding_strict,test_binary,test_etag,test_send_errors,test_start,test_handler_auth,test_lifecycle};
 for(unsigned i=0;i<sizeof(tests)/sizeof(*tests);i++)if(!strcmp(argv[1],names[i])){tests[i]();printf("%s: %u actual-module checks PASS\n",names[i],checks);return 0;}return 2;
}
'''


def extract_function(source, name):
    """Copy an actual definition, respecting braces in strings/comments."""
    matches = list(re.finditer(r'(?m)^(?:static )?(?:bool|esp_err_t)\s+' + re.escape(name) +
                               r'\s*\([^;]*?\)\s*\{', source))
    if len(matches) != 1:
        raise RuntimeError(f'Expected one actual definition of {name}')
    start, index, depth, lexical = matches[0].start(), matches[0].end()-1, 0, 'code'
    while index < len(source):
        char, after = source[index], source[index+1:index+2]
        if lexical == 'code':
            if char == '/' and after in ('/', '*'):
                lexical, index = ('line' if after == '/' else 'comment'), index+1
            elif char in ('"', "'"):
                lexical = char
            elif char == '{':
                depth += 1
            elif char == '}':
                depth -= 1
                if not depth:
                    return source[start:index+1]
        elif lexical == 'line':
            if char == '\n':
                lexical = 'code'
        elif lexical == 'comment':
            if char == '*' and after == '/':
                lexical, index = 'code', index+1
        elif char == '\\':
            index += 1
        elif char == lexical:
            lexical = 'code'
        index += 1
    raise RuntimeError(f'Unterminated definition of {name}')


class UiHttpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.checks = 0
        cls.temporary = tempfile.TemporaryDirectory(prefix='p4-ui-http-test-')
        directory = Path(cls.temporary.name)
        cls.executable = directory / 'ui-http'
        (directory / 'esp_http_server.h').write_text(HTTP_HEADER)
        (directory / 'freertos').mkdir()
        for header in ('FreeRTOS.h', 'task.h', 'queue.h'):
            (directory / 'freertos' / header).write_text(RTOS_HEADER)
        (directory / 'test_mbedtls_config.h').write_text('#define MBEDTLS_BASE64_C\n')
        ui_source = (ROOT / 'src/firmware/main/p4_ui.c').read_text()
        handshake = '\n'.join(extract_function(ui_source, name)
                              for name in ('same', 'hmi_uri', 'p4_ui_ws_pre_handshake'))
        (directory / 'harness.c').write_text(HARNESS.replace('@ROOT@', str(ROOT)).replace('@WS_HANDSHAKE@', handshake))
        mbedtls = ROOT / '.local/esp-idf/components/mbedtls/mbedtls'
        if not (mbedtls / 'library/base64.c').is_file():
            raise RuntimeError('Authoritative local ESP-IDF mbedTLS/base64.c is required')
        flags = ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror']
        if SANITIZE:
            flags += ['-O1', '-g', '-fsanitize=address,undefined',
                      '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
        command = [os.environ.get('CC', 'cc'), *flags,
                   '-DMBEDTLS_CONFIG_FILE="test_mbedtls_config.h"',
                   '-I' + str(directory), '-I' + str(ROOT / 'src/firmware/main'),
                   '-I' + str(mbedtls / 'include'), '-I' + str(mbedtls / 'library'),
                   str(directory / 'harness.c'), str(mbedtls / 'library/base64.c'),
                   str(mbedtls / 'library/constant_time.c'),
                   '-o', str(cls.executable)]
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError('HTTP host fixture failed to compile:\n' + result.stdout + result.stderr)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()
        print(f'GUI HTTP/handshake: {cls.checks} actual-module checks')

    def check_case(self, name):
        result = subprocess.run([str(self.executable), name], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('actual-module checks PASS', result.stdout)
        type(self).checks += int(re.search(r': (\d+) actual-module checks PASS', result.stdout)[1])


for _case in ('auth', 'origin', 'observer', 'ws_handshake', 'encoding', 'encoding_strict',
              'binary', 'etag', 'send_errors', 'start', 'handler_auth', 'lifecycle'):
    setattr(UiHttpTests, 'test_' + _case, lambda self, name=_case: self.check_case(name))

if __name__ == '__main__':
    unittest.main()
