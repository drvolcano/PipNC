#pragma once
/* CPU0 only. Allocate before persistence; finish exactly once afterwards.
 * Current cleanup diagnostics have only the optional observed errno (actual).
 * Finishing never allocates, so a confirmed commit cannot become an OOM error. */
#include "p4_storage_commit.h"
#include "p4_message_json.h"
static inline cJSON *p4_storage_commit_json_prepare(void){
    P4Message warning=p4_message(P4_MSG_STORAGE_CLEANUP_REQUIRED);warning.fields=P4_MSG_PARAM_ACTUAL;
    cJSON *out=cJSON_CreateObject();
    if(!out||!p4_message_put(out,"committed",cJSON_CreateFalse())||
       !p4_message_put(out,"cleanup_required",cJSON_CreateFalse())||
       !p4_message_put(out,"message",p4_message_json(warning))){cJSON_Delete(out);return NULL;}
    return out;
}
static inline void p4_storage_commit_json_finish(cJSON *out,const P4StorageCommit *commit){
    cJSON_SetBoolValue(cJSON_GetObjectItemCaseSensitive(out,"committed"),commit->committed);
    cJSON_SetBoolValue(cJSON_GetObjectItemCaseSensitive(out,"cleanup_required"),commit->cleanup_required);
    cJSON *message=cJSON_GetObjectItemCaseSensitive(out,"message");
    if(!commit->message.id){
        cJSON_Delete(message->child);message->child=NULL;message->type=(message->type&cJSON_StringIsConst)|cJSON_NULL;
    }else{
        cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(message,"id"),commit->message.id);
        cJSON *params=cJSON_GetObjectItemCaseSensitive(message,"params");
        if(commit->message.fields&P4_MSG_PARAM_ACTUAL)cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(params,"actual"),(double)commit->message.actual);
        else cJSON_DeleteItemFromObjectCaseSensitive(params,"actual");
    }
}
