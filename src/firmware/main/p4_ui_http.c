#include "p4_ui_http.h"
#include "p4_assets.h"
#include "p4_runtime.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static QueueHandle_t asset_jobs;
static bool header(httpd_req_t *r,const char *name,char *out,size_t size){
    size_t length=httpd_req_get_hdr_value_len(r,name);
    return length>0&&length<size&&httpd_req_get_hdr_value_str(r,name,out,size)==ESP_OK;
}
bool p4_ui_basic_authenticated(httpd_req_t *r){
    char value[160],decoded[96]={0};size_t length=0;
    const char *key=p4_admin_token();
    if(!key||strlen(key)!=48||!header(r,"Authorization",value,sizeof(value))||strncmp(value,"Basic ",6))return false;
    if(mbedtls_base64_decode((unsigned char*)decoded,sizeof(decoded)-1,&length,(const unsigned char*)value+6,strlen(value)-6)!=0)return false;
    unsigned different=length!=54;
    for(unsigned i=0;i<6;i++)different|=(unsigned char)decoded[i]^(unsigned char)"pipnc:"[i];
    for(unsigned i=0;i<48;i++)different|=(unsigned char)decoded[6+i]^(unsigned char)key[i];
    memset(decoded,0,sizeof(decoded));memset(value,0,sizeof(value));return different==0;
}
bool p4_ui_same_origin(httpd_req_t *r){
    char host[128],origin[160],expected[160];
    if(!header(r,"Host",host,sizeof(host))||!header(r,"Origin",origin,sizeof(origin)))return false;
    for(const unsigned char *p=(const unsigned char*)host;*p;p++)
        if(!isalnum(*p)&&*p!='.'&&*p!='-'&&*p!=':'&&*p!='['&&*p!=']')return false;
    int n=snprintf(expected,sizeof(expected),"http://%s",host);
    return n>0&&(size_t)n<sizeof(expected)&&!strcmp(expected,origin);
}
bool p4_ui_observer_uri(const char *uri){
    const char *q=uri?strchr(uri,'?'):NULL;return q&&!strcmp(q,"?observe=1");
}
static bool gzip_accepted(httpd_req_t *r){
    char value[256];if(!header(r,"Accept-Encoding",value,sizeof(value)))return false;
    bool wildcard=false;char *part=value;
    while(part&&*part){
        char *next=strchr(part,',');if(next)*next++=0;
        while(*part==' '||*part=='\t')part++;
        char *semi=strchr(part,';');if(semi)*semi++=0;
        size_t n=strlen(part);while(n&&(part[n-1]==' '||part[n-1]=='\t'))part[--n]=0;
        bool enabled=true;
        if(semi){
            while(*semi==' '||*semi=='\t')semi++;
            if(strncasecmp(semi,"q=",2))enabled=false;
            else{
                char *end=NULL;double q=strtod(semi+2,&end);
                if(end)while(*end==' '||*end=='\t')end++;
                enabled=end&&end!=semi+2&&!*end&&q>0.&&q<=1.;
            }
        }
        if(!strcasecmp(part,"gzip"))return enabled;
        if(!strcmp(part,"*"))wildcard=enabled;
        part=next;
    }return wildcard;
}
esp_err_t p4_ui_asset_response(httpd_req_t *r){
    P4Asset asset;
    if(!p4_assets_find(r->uri,gzip_accepted(r),&asset))return httpd_resp_send_err(r,HTTPD_404_NOT_FOUND,"Nicht gefunden.");
    httpd_resp_set_type(r,asset.content_type);
    httpd_resp_set_hdr(r,"Cache-Control","no-cache");
    httpd_resp_set_hdr(r,"ETag",asset.etag);
    httpd_resp_set_hdr(r,"Vary","Accept-Encoding");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    httpd_resp_set_hdr(r,"Content-Security-Policy","default-src 'self'; img-src 'self' data:; style-src 'self' 'unsafe-inline'; script-src 'self' 'wasm-unsafe-eval'; worker-src 'self'; connect-src 'self' ws: wss:; object-src 'none'; base-uri 'self'; frame-ancestors 'none'");
    if(asset.content_encoding)httpd_resp_set_hdr(r,"Content-Encoding",asset.content_encoding);
    char etag[128];if(header(r,"If-None-Match",etag,sizeof(etag))&&!strcmp(etag,asset.etag)){
        httpd_resp_set_status(r,"304 Not Modified");return httpd_resp_send(r,NULL,0);
    }
    size_t offset=0;while(offset<asset.size){
        size_t count=asset.size-offset;if(count>4096)count=4096;
        esp_err_t result=httpd_resp_send_chunk(r,(const char*)asset.data+offset,(ssize_t)count);
        if(result!=ESP_OK)return result;
        offset+=count;
    }return httpd_resp_send_chunk(r,NULL,0);
}
static void assets_worker(void *unused){
    (void)unused;httpd_req_t *request;
    while(xQueueReceive(asset_jobs,&request,portMAX_DELAY)==pdTRUE){
        (void)p4_ui_asset_response(request);httpd_req_async_handler_complete(request);
    }
    vTaskDelete(NULL);
}
esp_err_t p4_ui_assets_start(void){
    if(asset_jobs)return ESP_ERR_INVALID_STATE;
    asset_jobs=xQueueCreate(8,sizeof(httpd_req_t*));if(!asset_jobs)return ESP_ERR_NO_MEM;
    if(xTaskCreatePinnedToCore(assets_worker,"p4_ui_assets",8192,NULL,2,NULL,0)!=pdPASS){vQueueDelete(asset_jobs);asset_jobs=NULL;return ESP_ERR_NO_MEM;}
    return ESP_OK;
}
esp_err_t p4_ui_asset_handler(httpd_req_t *r){
    httpd_req_t *copy=NULL;esp_err_t result=httpd_req_async_handler_begin(r,&copy);if(result!=ESP_OK)return result;
    if(!asset_jobs||xQueueSend(asset_jobs,&copy,0)!=pdTRUE){
        httpd_resp_set_status(copy,"503 Service Unavailable");
        httpd_resp_sendstr(copy,"GUI-Uebertragung belegt; bitte neu laden.");httpd_req_async_handler_complete(copy);
    }return ESP_OK;
}
