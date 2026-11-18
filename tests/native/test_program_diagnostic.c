/* Actual NC predicates, first-cause and every allocator boundary; no I/O API. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdalign.h>
#include "../../src/backend/programs.h"
#include "../../src/backend/program_ir.h"
#include "../../src/backend/diagnostic_json.h"
static unsigned checks;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);abort();}checks++;}while(0)
typedef union {max_align_t alignment;struct {size_t size;uint64_t magic;} value;} Allocation;
static size_t live,operation,fail_at;
static void *test_malloc(size_t size){
    if(++operation==fail_at)return NULL;
    Allocation *p=malloc(sizeof(*p)+size);if(!p)return NULL;
    p->value.size=size;p->value.magic=UINT64_C(0xbddac142b58abb36);live++;return p+1;
}
static void test_free(void *data){if(!data)return;Allocation *p=(Allocation*)data-1;CHECK(p->value.magic==UINT64_C(0xbddac142b58abb36));p->value.magic=0;CHECK(live>0);live--;free(p);}
static void *test_calloc(size_t count,size_t size){if(count&&size>SIZE_MAX/count)return NULL;void *p=test_malloc(count*size);if(p)memset(p,0,count*size);return p;}
static void *test_realloc(void *data,size_t size){
    if(!data)return test_malloc(size);
    if(++operation==fail_at)return NULL;
    Allocation *old=(Allocation*)data-1;CHECK(old->value.magic==UINT64_C(0xbddac142b58abb36));
    Allocation *p=realloc(old,sizeof(*p)+size);if(!p)return NULL;p->value.size=size;return p+1;
}
static char *test_strdup(const char *s){size_t n=strlen(s)+1;char *p=test_malloc(n);if(p)memcpy(p,s,n);return p;}
#define malloc test_malloc
#define calloc test_calloc
#define realloc test_realloc
#define strdup test_strdup
#define free test_free
#include "../../src/backend/programs.c"
#undef malloc
#undef calloc
#undef realloc
#undef strdup
#undef free
static cJSON *data(const char *source){cJSON *v=cJSON_CreateObject();CHECK(v);CHECK(cJSON_AddStringToObject(v,"source",source));return v;}
static void rejected(const char *source,uint32_t id,uint32_t line,unsigned word){
    cJSON *v=data(source);PipNcDiagnostic diagnostic={.id=99};
    cJSON *result=native_program_request_diagnostic("program_compile",v,NULL,NULL,&diagnostic);
    CHECK(!result);CHECK(diagnostic.id==id);CHECK((diagnostic.fields&PIPNC_DIAG_HAS_LINE)!=0);CHECK(diagnostic.line==line);
    if(word){CHECK(diagnostic.fields&PIPNC_DIAG_HAS_WORD);CHECK(diagnostic.word==word);}
    PipNcDiagnostic ir_diagnostic={0};NativeProgramIR *ir=native_program_ir_compile_diagnostic(v,NULL,NULL,&ir_diagnostic);
    CHECK(!ir);CHECK(!memcmp(&diagnostic,&ir_diagnostic,sizeof(diagnostic)));
    cJSON_Delete(v);CHECK(live==0);
}
static void allocation_matrix(const char *action,const char *json,bool ir_mode){
    cJSON *request=cJSON_Parse(json);CHECK(request);size_t baseline=live;PipNcDiagnostic diagnostic;
    operation=0;fail_at=0;
    cJSON *result=NULL;NativeProgramIR *ir=NULL;
    if(ir_mode)ir=native_program_ir_compile_diagnostic(request,NULL,NULL,&diagnostic);
    else result=native_program_request_diagnostic(action,request,NULL,NULL,&diagnostic);
    CHECK(result||ir);CHECK(!diagnostic.id);size_t total=operation;cJSON_Delete(result);native_program_ir_free(ir);CHECK(live==baseline);
    for(size_t n=1;n<=total;n++){
        operation=0;fail_at=n;
        if(ir_mode){ir=native_program_ir_compile_diagnostic(request,NULL,NULL,&diagnostic);CHECK(!ir);}
        else {result=native_program_request_diagnostic(action,request,NULL,NULL,&diagnostic);if(result)fprintf(stderr,"Unexpected success %s n=%zu total=%zu\n",action,n,total);CHECK(!result);}
        CHECK(diagnostic.id!=0);CHECK(diagnostic.id!=PIPNC_DIAG_NC_GENERATED_SOURCE_LIMIT);
        if(live!=baseline)fprintf(stderr,"Leak action=%s ir=%d n=%zu total=%zu id=%u live=%zu baseline=%zu\n",action,ir_mode,n,total,diagnostic.id,live,baseline);
        CHECK(live==baseline);
    }
    fail_at=0;cJSON_Delete(request);CHECK(live==0);printf("OOM %s %s %zu boundaries\n",action,ir_mode?"IR":"JSON",total);
}
static void nested_subprograms(void){
    /* Exercise every permitted recursive frame, then the first disallowed
     * call. RV32 frame-size enforcement is a separate actual SDK compile. */
    for(unsigned depth=NP_DEPTH;depth<=NP_DEPTH+1;depth++){
        char source[4096];size_t used=(size_t)snprintf(source,sizeof(source),"G91\nM98 P1\nM30\n");
        for(unsigned n=1;n<=depth;n++){
            int got=snprintf(source+used,sizeof(source)-used,n<depth?"O%u\nM98 P%u\nM99\n":"O%u\nG1 X0.01 F100\nM99\n",n,n+1);
            CHECK(got>0&&(size_t)got<sizeof(source)-used);used+=(size_t)got;
        }
        cJSON *v=data(source);PipNcDiagnostic diagnostic;NativeProgramIR *ir=native_program_ir_compile_diagnostic(v,NULL,NULL,&diagnostic);
        if(depth==NP_DEPTH){CHECK(ir);CHECK(!diagnostic.id);NativeProgramIRInfo info;CHECK(native_program_ir_info(ir,&info));CHECK(info.motion_count==1);}
        else {CHECK(!ir);CHECK(diagnostic.id==PIPNC_DIAG_NC_CALL_DEPTH);CHECK(diagnostic.fields&PIPNC_DIAG_HAS_LINE);}
        native_program_ir_free(ir);cJSON_Delete(v);CHECK(!live);
    }
}
int main(void){
    cJSON_Hooks hooks={test_malloc,test_free};cJSON_InitHooks(&hooks);
    nested_subprograms();
    rejected("(first)\nG1 X",PIPNC_DIAG_NC_WORD_NUMBER_MISSING,2,'X');
    rejected("G123 X1",PIPNC_DIAG_NC_G_CODE_UNSUPPORTED,1,0);
    rejected("G1 X1 F100\nG2 X2",PIPNC_DIAG_NC_ARC_CENTER_REQUIRED,2,0);
    rejected("G1 X1 F100\nG1 X1 X2",PIPNC_DIAG_NC_WORD_DUPLICATE,2,'X');
    rejected("G1 X1 F100\nM98 P123",PIPNC_DIAG_NC_SUBPROGRAM_MISSING,2,0);
    cJSON *v=data("G1 X1 F100\nM30");PipNcDiagnostic d;
    CHECK(cJSON_AddNumberToObject(v,"preview_tool_diameter",-2));
    CHECK(!native_program_request_diagnostic("program_compile",v,NULL,NULL,&d));
    CHECK(d.id==PIPNC_DIAG_NC_PREVIEW_DIAMETER_RANGE);CHECK(d.payload==PIPNC_PAYLOAD_RANGE);CHECK(d.data.range.actual==-2);CHECK(d.data.range.minimum==.001);CHECK(d.data.range.maximum==1000);
    CHECK(cJSON_ReplaceItemInObject(v,"preview_tool_diameter",cJSON_CreateString("invalid")));
    CHECK(!native_program_request_diagnostic("program_compile",v,NULL,NULL,&d));
    CHECK(d.id==PIPNC_DIAG_NC_PREVIEW_DIAMETER_RANGE);CHECK(!(d.fields&PIPNC_DIAG_HAS_ACTUAL));
    NativeProgramIR *wrong_type=native_program_ir_compile_diagnostic(v,NULL,NULL,&d);
    CHECK(!wrong_type);CHECK(d.id==PIPNC_DIAG_NC_PREVIEW_DIAMETER_RANGE);CHECK(!(d.fields&PIPNC_DIAG_HAS_ACTUAL));
    cJSON_DeleteItemFromObject(v,"preview_tool_diameter");CHECK(cJSON_AddNumberToObject(v,"invalid_key",1));
    CHECK(!native_program_request_diagnostic("program_compile",v,NULL,NULL,&d));CHECK(d.id==PIPNC_DIAG_NC_UNKNOWN_PARAMETER);CHECK(!strcmp(d.token,"invalid_key"));CHECK(!strcmp(d.context,"gcode"));cJSON_Delete(v);CHECK(live==0);
    allocation_matrix("program_compile","{\"source\":\"G1 X1 F100\\nG2 X1 I-.5 J0\\nM0\\nG4 P1\\nM30\"}",false);
    allocation_matrix("program_compile","{\"source\":\"G1 X1 F100\\nG2 X1 I-.5 J0\\nM0\\nM30\"}",true);
    allocation_matrix("program_generate","{\"shape\":{\"length\":20,\"width\":10,\"corner_radius\":2},\"cut\":{\"tool_diameter\":2,\"depth\":1,\"stepdown\":1,\"stepover\":1,\"feed\":100,\"entry_feed\":50,\"safe_z\":2,\"mode\":\"contour\"}}",false);
    cJSON_InitHooks(NULL);printf("PASS %u NC diagnostic checks\n",checks);return 0;
}
