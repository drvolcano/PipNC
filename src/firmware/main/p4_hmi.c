#include "p4_hmi.h"
#include "p4_assets.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { NULL_VALUE, FALSE_VALUE, TRUE_VALUE, UINT32_VALUE, INT32_VALUE,
       DOUBLE_VALUE, TEXT_VALUE, ARRAY_VALUE, OBJECT_VALUE };
enum { MAX_DEPTH = 16, MAX_ITEMS = 16384, MAX_PROPERTIES = 128 };
_Static_assert(sizeof(double)==8,"HMI protocol requires binary64");

typedef struct { uint8_t *data; size_t length, capacity; } Writer;
typedef struct { const uint8_t *data; size_t remaining; unsigned budget; } Reader;

void p4_hmi_header(uint8_t *dst, uint8_t kind){
    memcpy(dst,p4_assets_version(),3);
    dst[3]=kind;
}
bool p4_hmi_version_matches(const uint8_t *src, size_t length){
    return src&&length>=P4_HMI_HEADER_SIZE&&!memcmp(src,p4_assets_version(),3);
}
static bool write_bytes(Writer *w, const void *value, size_t size){
    if(size>w->capacity-w->length)return false;
    if(w->data&&size)memcpy(w->data+w->length,value,size);
    w->length+=size;
    return true;
}
static bool write_int(Writer *w, uint64_t value, size_t width){
    uint8_t bytes[8];p4_hmi_put(bytes,value,width);
    return write_bytes(w,bytes,width);
}
static bool write_value(Writer *w, const cJSON *item, unsigned depth){
    if(depth>MAX_DEPTH)return false;
    if(cJSON_IsNull(item))return write_int(w,NULL_VALUE,1);
    if(cJSON_IsBool(item))return write_int(w,cJSON_IsTrue(item)?TRUE_VALUE:FALSE_VALUE,1);
    if(cJSON_IsNumber(item)){
        const double value=item->valuedouble;
        if(!isfinite(value))return write_int(w,NULL_VALUE,1);
        if(value>=0&&value<=UINT32_MAX&&trunc(value)==value)
            return write_int(w,UINT32_VALUE,1)&&write_int(w,(uint32_t)value,4);
        if(value<0&&value>=INT32_MIN&&trunc(value)==value)
            return write_int(w,INT32_VALUE,1)&&write_int(w,(uint32_t)(int32_t)value,4);
        uint64_t bits;memcpy(&bits,&value,8);
        return write_int(w,DOUBLE_VALUE,1)&&write_int(w,bits,8);
    }
    if(cJSON_IsString(item)){
        size_t length=strlen(item->valuestring);
        return length<=UINT32_MAX&&write_int(w,TEXT_VALUE,1)&&write_int(w,length,4)&&write_bytes(w,item->valuestring,length);
    }
    const bool object=cJSON_IsObject(item);
    if(!object&&!cJSON_IsArray(item))return false;
    const unsigned count=(unsigned)cJSON_GetArraySize(item);
    if(!write_int(w,object?OBJECT_VALUE:ARRAY_VALUE,1)||!write_int(w,count,4))return false;
    for(const cJSON *child=item->child;child;child=child->next){
        if(object){
            size_t length=strlen(child->string);
            if(!length||length>UINT8_MAX||!write_int(w,length,1)||!write_bytes(w,child->string,length))return false;
        }
        if(!write_value(w,child,depth+1))return false;
    }
    return true;
}
size_t p4_hmi_encode(uint8_t *dst, size_t capacity, const cJSON *message, const P4HmiStatus *status){
    Writer w={.data=dst,.capacity=capacity};
    uint8_t header[P4_HMI_HEADER_SIZE];
    p4_hmi_header(header,status?P4_HMI_STATE:P4_HMI_MESSAGE);
    if(!write_bytes(&w,header,sizeof(header))||
       (status&&!write_bytes(&w,status->bytes,sizeof(status->bytes)))||!write_value(&w,message,0))return 0;
    return w.length;
}
static const uint8_t *take(Reader *r, size_t size){
    if(size>r->remaining)return NULL;
    const uint8_t *start=r->data;r->data+=size;r->remaining-=size;return start;
}
static double read_double(const uint8_t *src){
    uint64_t bits=p4_hmi_get(src,8);double value;memcpy(&value,&bits,8);return value;
}
static cJSON *read_value(Reader *r, unsigned depth){
    if(depth>MAX_DEPTH||!r->budget)return NULL;
    r->budget--;
    const uint8_t *tag=take(r,1);if(!tag)return NULL;
    if(*tag==NULL_VALUE)return cJSON_CreateNull();
    if(*tag==FALSE_VALUE||*tag==TRUE_VALUE)return cJSON_CreateBool(*tag==TRUE_VALUE);
    if(*tag==DOUBLE_VALUE){
        const uint8_t *src=take(r,8);if(!src)return NULL;
        const double value=read_double(src);return isfinite(value)?cJSON_CreateNumber(value):NULL;
    }
    const uint8_t *word=take(r,4);if(!word)return NULL;
    const uint32_t n=(uint32_t)p4_hmi_get(word,4);
    if(*tag==UINT32_VALUE)return cJSON_CreateNumber(n);
    if(*tag==INT32_VALUE)return cJSON_CreateNumber(n<=INT32_MAX?n:(double)n-4294967296.);
    if(*tag==TEXT_VALUE){
        const uint8_t *src=take(r,n);if(!src||memchr(src,0,n))return NULL;
        char *str=cJSON_malloc((size_t)n+1);if(!str)return NULL;
        memcpy(str,src,n);str[n]=0;
        cJSON *value=cJSON_CreateString(str);cJSON_free(str);return value;
    }
    const bool object=*tag==OBJECT_VALUE;
    if((!object&&*tag!=ARRAY_VALUE)||n>r->budget||(object&&n>MAX_PROPERTIES))return NULL;
    cJSON *value=object?cJSON_CreateObject():cJSON_CreateArray();if(!value)return NULL;
    for(uint32_t i=0;i<n;i++){
        char name[256];
        if(object){
            const uint8_t *size=take(r,1);
            const uint8_t *src=size&&*size?take(r,*size):NULL;
            if(!src||memchr(src,0,*size))goto invalid;
            memcpy(name,src,*size);name[*size]=0;
            if(cJSON_GetObjectItemCaseSensitive(value,name))goto invalid;
        }
        cJSON *item=read_value(r,depth+1);if(!item)goto invalid;
        if(!(object?cJSON_AddItemToObject(value,name,item):cJSON_AddItemToArray(value,item))){
            cJSON_Delete(item);goto invalid;
        }
    }
    return value;
invalid:
    cJSON_Delete(value);return NULL;
}
static void hex_token(char token[33],const uint8_t *bytes){
    const char digits[]="0123456789abcdef";
    for(unsigned i=0;i<16;i++){token[2*i]=digits[bytes[i]>>4];token[2*i+1]=digits[bytes[i]&15];}
    token[32]=0;
}
static cJSON *decode_touch(const uint8_t *bytes,size_t size,bool xy){
    if(xy?size!=76:(size!=68&&size!=76))return NULL;
    const bool second_value=size==76;
    const uint64_t id=p4_hmi_get(bytes+8,8);
    const double age=read_double(bytes+20),velocity=read_double(bytes+60);
    const double extra=second_value?read_double(bytes+68):0.;
    if(!id||id>UINT64_C(9007199254740991)||!isfinite(age)||!isfinite(velocity)||!isfinite(extra))return NULL;
    char epoch[20],token[33],ticket[33];
    snprintf(epoch,sizeof(epoch),"p4-%016"PRIx64,p4_hmi_get(bytes,8));
    hex_token(token,bytes+28);hex_token(ticket,bytes+44);
    cJSON *value=cJSON_CreateObject();
    if(value&&cJSON_AddStringToObject(value,"type","command")&&cJSON_AddStringToObject(value,"action","touch_delta")&&
       cJSON_AddStringToObject(value,"controller_epoch",epoch)&&cJSON_AddNumberToObject(value,"id",(double)id)&&
       cJSON_AddNumberToObject(value,"sequence",(double)p4_hmi_get(bytes+16,4))&&cJSON_AddNumberToObject(value,"age_ms",age)&&
       cJSON_AddStringToObject(value,"token",token)&&cJSON_AddStringToObject(value,"ticket",ticket)&&
       cJSON_AddNumberToObject(value,xy?"velocity_x_mm_s":"velocity_mm_s",velocity)&&
       (!second_value||cJSON_AddNumberToObject(value,xy?"velocity_y_mm_s":"displacement_mm",extra)))return value;
    cJSON_Delete(value);return NULL;
}
cJSON *p4_hmi_decode(const uint8_t *src, size_t length){
    if(!p4_hmi_version_matches(src,length))return NULL;
    if(src[3]==P4_HMI_TOUCH||src[3]==P4_HMI_TOUCH_XY)
        return decode_touch(src+P4_HMI_HEADER_SIZE,length-P4_HMI_HEADER_SIZE,src[3]==P4_HMI_TOUCH_XY);
    if(src[3]!=P4_HMI_MESSAGE)return NULL;
    Reader r={.data=src+P4_HMI_HEADER_SIZE,.remaining=length-P4_HMI_HEADER_SIZE,.budget=MAX_ITEMS};
    cJSON *value=read_value(&r,0);
    if(r.remaining||!cJSON_IsObject(value)){cJSON_Delete(value);return NULL;}
    return value;
}
