#pragma once
/* CPU0 persistence facts. Commit and cleanup are independent: a cleanup
 * warning never means the committed write should be retried. No authority. */
#include "p4_messages.h"
typedef struct {
    bool committed,cleanup_required;
    P4Message message;
} P4StorageCommit;
static inline void p4_storage_commit_reset(P4StorageCommit *out){if(out)*out=(P4StorageCommit){0};}
static inline void p4_storage_commit_cleanup(P4StorageCommit *out,bool errno_known,int code){
    if(!out)return;
    out->committed=out->cleanup_required=true;out->message=p4_message(P4_MSG_STORAGE_CLEANUP_REQUIRED);
    if(errno_known){out->message.fields=P4_MSG_PARAM_ACTUAL;out->message.actual=code;}
}
