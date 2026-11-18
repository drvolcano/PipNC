#pragma once
/* CPU0 serialization only. Unknown parameters stay absent, NONE is JSON null.
 * 64-bit observations outside JS exact integer range use decimal strings. */
#include "p4_messages.h"
#include "cJSON.h"
#include <stdio.h>
#include <inttypes.h>
static inline cJSON *p4_message_integer(int64_t value){
    if(value>=-INT64_C(9007199254740991)&&value<=INT64_C(9007199254740991))return cJSON_CreateNumber((double)value);
    char buffer[24];snprintf(buffer,sizeof(buffer),"%" PRId64,value);return cJSON_CreateString(buffer);
}
static inline cJSON *p4_message_sequence(uint64_t value){
    if(value<=UINT64_C(9007199254740991))return cJSON_CreateNumber((double)value);
    char buffer[24];snprintf(buffer,sizeof(buffer),"%" PRIu64,value);return cJSON_CreateString(buffer);
}
static inline bool p4_message_put(cJSON *o,const char *key,cJSON *item){
    if(!item)return false;
    if(cJSON_AddItemToObjectCS(o,key,item))return true;
    cJSON_Delete(item);return false;
}
static inline cJSON *p4_message_json(P4Message message){
    if(!message.id)return cJSON_CreateNull();
    cJSON *out=cJSON_CreateObject(),*params=cJSON_CreateObject();
    if(!out||!params){cJSON_Delete(out);cJSON_Delete(params);return NULL;}
    if(!cJSON_AddItemToObjectCS(out,"params",params)){cJSON_Delete(params);cJSON_Delete(out);return NULL;}
    if(!p4_message_put(out,"id",cJSON_CreateNumber(message.id)))goto fail;
    if(message.child_id&&!p4_message_put(out,"child_id",cJSON_CreateNumber(message.child_id)))goto fail;
#define P4_MESSAGE_PUT(bit,key,value) do{if(message.fields&(bit)){cJSON *item=(value);if(!item)goto fail;if(!cJSON_AddItemToObjectCS(params,(key),item)){cJSON_Delete(item);goto fail;}}}while(0)
    P4_MESSAGE_PUT(P4_MSG_PARAM_AXIS,"axis",cJSON_CreateNumber(message.axis));
    P4_MESSAGE_PUT(P4_MSG_PARAM_SLAVE,"slave",cJSON_CreateNumber(message.slave));
    P4_MESSAGE_PUT(P4_MSG_PARAM_INDEX,"index",cJSON_CreateNumber(message.index));
    P4_MESSAGE_PUT(P4_MSG_PARAM_SUBINDEX,"subindex",cJSON_CreateNumber(message.subindex));
    P4_MESSAGE_PUT(P4_MSG_PARAM_SEQUENCE,"sequence",p4_message_sequence(message.sequence));
    P4_MESSAGE_PUT(P4_MSG_PARAM_ACTUAL,"actual",p4_message_integer(message.actual));
    P4_MESSAGE_PUT(P4_MSG_PARAM_EXPECTED,"expected",p4_message_integer(message.expected));
#undef P4_MESSAGE_PUT
    return out;
fail:cJSON_Delete(out);return NULL;
}
