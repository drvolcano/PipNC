#pragma once
/* CPU0-only JSON for explicit request diagnostics. No human fallback text. */
#include "diagnostic.h"
#include <cJSON.h>
#include <stdio.h>
#include <inttypes.h>
#include <math.h>
static inline cJSON *pipnc_diagnostic_integer(int64_t value){
    if(value>=-INT64_C(9007199254740991)&&value<=INT64_C(9007199254740991))return cJSON_CreateNumber((double)value);
    char text[24];snprintf(text,sizeof(text),"%" PRId64,value);return cJSON_CreateString(text);
}
static inline cJSON *pipnc_diagnostic_sequence(uint64_t value){
    if(value<=UINT64_C(9007199254740991))return cJSON_CreateNumber((double)value);
    char text[24];snprintf(text,sizeof(text),"%" PRIu64,value);return cJSON_CreateString(text);
}
static inline bool pipnc_diagnostic_put(cJSON *object,const char *key,cJSON *value){
    if(!value)return false;
    if(cJSON_AddItemToObjectCS(object,key,value))return true;
    cJSON_Delete(value);return false;
}
static inline bool pipnc_diagnostic_real(cJSON *params,const char *key,const char *kind_key,double value){
    if(isfinite(value))return pipnc_diagnostic_put(params,key,cJSON_CreateNumber(value));
    /* Nonfinite observations remain typed; they are not silently JSON null. */
    return pipnc_diagnostic_put(params,kind_key,cJSON_CreateNumber(isnan(value)?1:signbit(value)?3:2));
}
static inline cJSON *pipnc_diagnostic_json(const PipNcDiagnostic *diagnostic){
    if(!diagnostic||!diagnostic->id)return cJSON_CreateNull();
    cJSON *out=cJSON_CreateObject(),*params=cJSON_CreateObject();
    if(!out||!params){cJSON_Delete(out);cJSON_Delete(params);return NULL;}
    if(!cJSON_AddItemToObjectCS(out,"params",params)){cJSON_Delete(params);cJSON_Delete(out);return NULL;}
    if(!pipnc_diagnostic_put(out,"id",cJSON_CreateNumber(diagnostic->id)))goto fail;
    if((diagnostic->fields&PIPNC_DIAG_HAS_CHILD)&&!pipnc_diagnostic_put(out,"child_id",cJSON_CreateNumber(diagnostic->child_id)))goto fail;
#define DPUT(bit,key,value) do{if(diagnostic->fields&(bit)){if(!pipnc_diagnostic_put(params,key,(value)))goto fail;}}while(0)
    DPUT(PIPNC_DIAG_HAS_LINE,"line",cJSON_CreateNumber(diagnostic->line));
    DPUT(PIPNC_DIAG_HAS_INDEX,"index",cJSON_CreateNumber(diagnostic->index));
    DPUT(PIPNC_DIAG_HAS_WORD,"word",cJSON_CreateNumber(diagnostic->word));
    DPUT(PIPNC_DIAG_HAS_RESOURCE,"resource",cJSON_CreateNumber(diagnostic->resource));
    DPUT(PIPNC_DIAG_HAS_FIELD,"field",cJSON_CreateNumber(diagnostic->field));
    DPUT(PIPNC_DIAG_HAS_STAGE,"stage",cJSON_CreateNumber(diagnostic->stage));
    DPUT(PIPNC_DIAG_HAS_AXIS,"axis",cJSON_CreateNumber(diagnostic->axis));
    DPUT(PIPNC_DIAG_HAS_SLOT,"slot",cJSON_CreateNumber(diagnostic->slot));
    if((diagnostic->fields&PIPNC_DIAG_HAS_TOKEN)&&!memchr(diagnostic->token,0,sizeof(diagnostic->token)))goto fail;
    if((diagnostic->fields&PIPNC_DIAG_HAS_CONTEXT)&&!memchr(diagnostic->context,0,sizeof(diagnostic->context)))goto fail;
    DPUT(PIPNC_DIAG_HAS_TOKEN,"token",cJSON_CreateString(diagnostic->token));
    DPUT(PIPNC_DIAG_HAS_CONTEXT,"context",cJSON_CreateString(diagnostic->context));
    switch(diagnostic->payload){
    case PIPNC_PAYLOAD_NONE:break;
    case PIPNC_PAYLOAD_INTEGER:
        DPUT(PIPNC_DIAG_HAS_ACTUAL,"actual",pipnc_diagnostic_integer(diagnostic->data.integer.actual));
        DPUT(PIPNC_DIAG_HAS_EXPECTED,"expected",pipnc_diagnostic_integer(diagnostic->data.integer.expected));
        DPUT(PIPNC_DIAG_HAS_LIMIT,"limit",pipnc_diagnostic_integer(diagnostic->data.integer.limit));break;
    case PIPNC_PAYLOAD_RANGE:
#define DREAL(bit,key,value) do{if((diagnostic->fields&(bit))&&!pipnc_diagnostic_real(params,key,key "_kind",value))goto fail;}while(0)
        DREAL(PIPNC_DIAG_HAS_ACTUAL,"actual",diagnostic->data.range.actual);
        DREAL(PIPNC_DIAG_HAS_EXPECTED,"expected",diagnostic->data.range.expected);
        DREAL(PIPNC_DIAG_HAS_MINIMUM,"minimum",diagnostic->data.range.minimum);
        DREAL(PIPNC_DIAG_HAS_MAXIMUM,"maximum",diagnostic->data.range.maximum);
        DPUT(PIPNC_DIAG_MINIMUM_EXCLUSIVE,"minimum_exclusive",cJSON_CreateBool(true));
        DPUT(PIPNC_DIAG_MAXIMUM_EXCLUSIVE,"maximum_exclusive",cJSON_CreateBool(true));
#undef DREAL
        break;
    case PIPNC_PAYLOAD_IO:
        DPUT(PIPNC_DIAG_HAS_RESULT,"result",cJSON_CreateNumber(diagnostic->data.io.result));
        DPUT(PIPNC_DIAG_HAS_ERRNO,"errno",cJSON_CreateNumber(diagnostic->data.io.error));
        DPUT(PIPNC_DIAG_HAS_POSITION,"position",pipnc_diagnostic_sequence(diagnostic->data.io.position));
        DPUT(PIPNC_DIAG_HAS_GOT,"got",pipnc_diagnostic_sequence(diagnostic->data.io.got));
        DPUT(PIPNC_DIAG_HAS_WANT,"want",pipnc_diagnostic_sequence(diagnostic->data.io.want));break;
    case PIPNC_PAYLOAD_PROBES:
        if(diagnostic->fields&PIPNC_DIAG_HAS_PROBE1){
            if(!pipnc_diagnostic_put(params,"tmp_result",cJSON_CreateNumber(diagnostic->data.probes[0].result))||
               !pipnc_diagnostic_put(params,"tmp_errno",cJSON_CreateNumber(diagnostic->data.probes[0].error))||
               !pipnc_diagnostic_put(params,"tmp_type",cJSON_CreateNumber(diagnostic->data.probes[0].type)))goto fail;
        }
        if(diagnostic->fields&PIPNC_DIAG_HAS_PROBE2){
            if(!pipnc_diagnostic_put(params,"bak_result",cJSON_CreateNumber(diagnostic->data.probes[1].result))||
               !pipnc_diagnostic_put(params,"bak_errno",cJSON_CreateNumber(diagnostic->data.probes[1].error))||
               !pipnc_diagnostic_put(params,"bak_type",cJSON_CreateNumber(diagnostic->data.probes[1].type)))goto fail;
        }break;
    case PIPNC_PAYLOAD_ALLOCATION:
        DPUT(PIPNC_DIAG_HAS_REQUESTED,"requested",pipnc_diagnostic_sequence(diagnostic->data.allocation.requested));
        DPUT(PIPNC_DIAG_HAS_ALIGNMENT,"alignment",pipnc_diagnostic_sequence(diagnostic->data.allocation.alignment));
        DPUT(PIPNC_DIAG_HAS_REMAINDER,"remainder",pipnc_diagnostic_sequence(diagnostic->data.allocation.remainder));
        DPUT(PIPNC_DIAG_HAS_ITEMS,"items",cJSON_CreateNumber(diagnostic->data.allocation.items));break;
    default:goto fail;
    }
#undef DPUT
    return out;
fail:cJSON_Delete(out);return NULL;
}
