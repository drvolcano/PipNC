/* Actual portable CPU0 diagnostic serializer, bounded parameters and every
 * allocation failure. No SDK, device, network or human-text error lookup. */
#include "../../src/backend/diagnostic_json.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
static unsigned checks,allocations,fail_at,live;
#define CHECK(v) do{checks++;if(!(v)){fprintf(stderr,"diagnostic line %d: %s\n",__LINE__,#v);abort();}}while(0)
static void *allocate(size_t size){allocations++;if(fail_at&&allocations==fail_at)return NULL;void *out=malloc(size);if(out)live++;return out;}
static void release(void *p){if(p){assert(live);live--;free(p);}}
static cJSON *get(cJSON *j,const char *key){return cJSON_GetObjectItemCaseSensitive(j,key);}
static void oom(PipNcDiagnostic diagnostic){
    allocations=0;fail_at=0;cJSON *j=pipnc_diagnostic_json(&diagnostic);CHECK(j);unsigned total=allocations;cJSON_Delete(j);CHECK(!live);
    for(unsigned n=1;n<=total;n++){allocations=0;fail_at=n;j=pipnc_diagnostic_json(&diagnostic);CHECK(!j);CHECK(!live);}
    fail_at=0;
}
int main(void){
    cJSON_Hooks hooks={allocate,release};cJSON_InitHooks(&hooks);
    CHECK(sizeof(PipNcDiagnostic)<=192);
    PipNcDiagnostic d=pipnc_diagnostic(PIPNC_DIAG_UNKNOWN);CHECK(pipnc_diagnostic_present(&d));
    pipnc_diagnostic_line(&d,17);pipnc_diagnostic_axis(&d,2);pipnc_diagnostic_resource(&d,PIPNC_RESOURCE_NC);
    pipnc_diagnostic_token(&d,"a\"\\\n\xe2\x82\xac");pipnc_diagnostic_context(&d,"source");
    d.fields|=PIPNC_DIAG_HAS_INDEX|PIPNC_DIAG_HAS_WORD|PIPNC_DIAG_HAS_CHILD|PIPNC_DIAG_HAS_FIELD|PIPNC_DIAG_HAS_SLOT|PIPNC_DIAG_HAS_STAGE;
    d.index=8;d.word='G';d.child_id=30000;d.field=9;d.slot=0;d.stage=PIPNC_STAGE_READ;
    cJSON *j=pipnc_diagnostic_json(&d);CHECK(j);cJSON *p=get(j,"params");CHECK(get(j,"id")->valuedouble==10000&&get(j,"child_id")->valuedouble==30000);
    CHECK(get(p,"line")->valuedouble==17&&get(p,"axis")->valuedouble==2&&get(p,"slot")->valuedouble==0);
    CHECK(!strcmp(get(p,"token")->valuestring,d.token)&&!get(p,"actual"));cJSON_Delete(j);CHECK(!live);oom(d);
    PipNcDiagnostic first=d;CHECK(!pipnc_diagnostic_fail(&d,20000)&&!memcmp(&d,&first,sizeof(d)));
    d=pipnc_diagnostic(11020);d.payload=PIPNC_PAYLOAD_IO;d.fields=PIPNC_DIAG_HAS_RESULT|PIPNC_DIAG_HAS_ERRNO|PIPNC_DIAG_HAS_POSITION|PIPNC_DIAG_HAS_GOT|PIPNC_DIAG_HAS_WANT;
    d.data.io.result=-1;d.data.io.error=0;d.data.io.position=UINT64_MAX;d.data.io.got=0;d.data.io.want=4096;
    j=pipnc_diagnostic_json(&d);CHECK(j);p=get(j,"params");CHECK(get(p,"errno")->valuedouble==0&&get(p,"result")->valuedouble==-1);
    CHECK(cJSON_IsString(get(p,"position"))&&!strcmp(get(p,"position")->valuestring,"18446744073709551615"));CHECK(get(p,"got")->valuedouble==0);cJSON_Delete(j);oom(d);
    d=pipnc_diagnostic(12007);d.payload=PIPNC_PAYLOAD_PROBES;d.fields=PIPNC_DIAG_HAS_PROBE1|PIPNC_DIAG_HAS_PROBE2;
    d.data.probes[0].result=-1;d.data.probes[0].type=PIPNC_PROBE_UNKNOWN;d.data.probes[1].result=0;d.data.probes[1].type=PIPNC_PROBE_DIRECTORY;
    j=pipnc_diagnostic_json(&d);CHECK(j);p=get(j,"params");CHECK(get(p,"tmp_errno")->valuedouble==0&&get(p,"bak_type")->valuedouble==PIPNC_PROBE_DIRECTORY);cJSON_Delete(j);oom(d);
    d=pipnc_diagnostic(10024);d.payload=PIPNC_PAYLOAD_RANGE;d.fields=PIPNC_DIAG_HAS_ACTUAL|PIPNC_DIAG_HAS_EXPECTED|PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM;
    d.data.range.actual=NAN;d.data.range.expected=-INFINITY;d.data.range.minimum=.001;d.data.range.maximum=INFINITY;
    j=pipnc_diagnostic_json(&d);CHECK(j);p=get(j,"params");CHECK(!get(p,"actual")&&get(p,"actual_kind")->valuedouble==1&&get(p,"expected_kind")->valuedouble==3&&get(p,"maximum_kind")->valuedouble==2);cJSON_Delete(j);oom(d);
    d=pipnc_diagnostic(10054);d.payload=PIPNC_PAYLOAD_INTEGER;d.fields=PIPNC_DIAG_HAS_ACTUAL|PIPNC_DIAG_HAS_EXPECTED|PIPNC_DIAG_HAS_LIMIT;
    d.data.integer.actual=INT64_MIN;d.data.integer.expected=INT64_MAX;d.data.integer.limit=0;
    j=pipnc_diagnostic_json(&d);CHECK(j);p=get(j,"params");CHECK(!strcmp(get(p,"actual")->valuestring,"-9223372036854775808")&&get(p,"limit")->valuedouble==0);cJSON_Delete(j);oom(d);
    d=pipnc_diagnostic(21100);d.payload=PIPNC_PAYLOAD_ALLOCATION;d.fields=PIPNC_DIAG_HAS_REQUESTED|PIPNC_DIAG_HAS_ALIGNMENT|PIPNC_DIAG_HAS_REMAINDER|PIPNC_DIAG_HAS_ITEMS;
    d.data.allocation.requested=227880;d.data.allocation.alignment=8;d.data.allocation.remainder=4;d.data.allocation.items=7948;
    j=pipnc_diagnostic_json(&d);CHECK(j);p=get(j,"params");CHECK(get(p,"requested")->valuedouble==227880&&get(p,"alignment")->valuedouble==8&&get(p,"remainder")->valuedouble==4&&get(p,"items")->valuedouble==7948);cJSON_Delete(j);oom(d);
    char input[110];memset(input,'A',95);memcpy(input+95,"\xe2\x82\xac",4);pipnc_diagnostic_token(&d,input);CHECK(strlen(d.token)==95);
    char tiny[3];pipnc_diagnostic_text(tiny,sizeof(tiny),"\xe2\x82\xac");CHECK(!tiny[0]);pipnc_diagnostic_text(tiny,sizeof(tiny),"\xff" "A");CHECK(!strcmp(tiny,"?A"));
    d.fields=PIPNC_DIAG_HAS_TOKEN;memset(d.token,'x',sizeof(d.token));CHECK(!pipnc_diagnostic_json(&d)&&!live);
    d=pipnc_diagnostic(1);d.payload=(PipNcDiagnosticPayload)99;CHECK(!pipnc_diagnostic_json(&d)&&!live);
    pipnc_diagnostic_clear(&d);CHECK(!pipnc_diagnostic_present(&d));j=pipnc_diagnostic_json(&d);CHECK(cJSON_IsNull(j));cJSON_Delete(j);oom(d);
    CHECK(!live);cJSON_InitHooks(NULL);printf("diagnostic: %u checks passed\n",checks);return 0;
}
