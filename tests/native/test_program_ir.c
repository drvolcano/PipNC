/* Offline actual compiler/IR, including allocation faults; no controller/SDK.
 * cc -std=c11 -O2 -Wall -Wextra -Werror -I/opt/homebrew/opt/openssl@3/include \
 * -Isrc/firmware/main/compat -I.local/esp-idf/components/json/cJSON \
 * tests/native/test_program_ir.c .local/esp-idf/components/json/cJSON/cJSON.c \
 * -L/opt/homebrew/opt/openssl@3/lib -lcrypto -lm -o /tmp/test-program-ir
 * /tmp/test-program-ir tests/native/fixtures/programs.jsonl
 * For sanitizers compile vendor cJSON separately with its existing Apple
 * -Wno-deprecated-declarations accommodation, then add ASan/UBSan to both.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <math.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"IR check %d: %s\n",__LINE__,#x);abort();}}while(0)
static size_t allocations,fail_at,live;
static size_t json_live,json_peak,json_largest;
static void *observed_malloc(size_t n){if(++allocations==fail_at)return NULL;void *p=malloc(n);if(p)live++;return p;}
static void *observed_calloc(size_t n,size_t size){if(++allocations==fail_at)return NULL;void *p=calloc(n,size);if(p)live++;return p;}
static void observed_free(void *p){if(p){CHECK(live>0);live--;free(p);}}
static void *observed_realloc(void *p,size_t n){if(++allocations==fail_at)return NULL;void *q=realloc(p,n);if(q&&!p)live++;return q;}
static char *observed_strdup(const char *s){size_t n=strlen(s)+1;char *p=observed_malloc(n);if(p)memcpy(p,s,n);return p;}
static void *observed_json_malloc(size_t n){void *p=observed_malloc(n);if(p){json_live++;if(json_live>json_peak)json_peak=json_live;if(n>json_largest)json_largest=n;}return p;}
static void observed_json_free(void *p){if(p){CHECK(json_live>0);json_live--;}observed_free(p);}
#define malloc observed_malloc
#define calloc observed_calloc
#define realloc observed_realloc
#define free observed_free
#define strdup observed_strdup
#include "../../src/backend/programs.c"
#undef malloc
#undef calloc
#undef realloc
#undef free
#undef strdup

static const cJSON *field(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static double numeric(const cJSON *o,const char *key){const cJSON *n=field(o,key);CHECK(cJSON_IsNumber(n));return n->valuedouble;}
static void same_number(double value,const cJSON *json){CHECK(cJSON_IsNumber(json)?value==json->valuedouble:cJSON_IsNull(json)&&!isfinite(value));}
static void same_point(const double value[3],const cJSON *json){CHECK(cJSON_IsArray(json)&&cJSON_GetArraySize(json)==3);for(unsigned i=0;i<3;i++)same_number(value[i],cJSON_GetArrayItem(json,(int)i));}
static void begin_fault(size_t failure){CHECK(!live&&!json_live);allocations=0;json_peak=json_largest=0;fail_at=failure;cJSON_Hooks hooks={observed_json_malloc,observed_json_free};cJSON_InitHooks(&hooks);}
static void end_fault(void){CHECK(!live&&!json_live);cJSON_InitHooks(NULL);fail_at=0;}
static void compare_frames(const NativeProgramIR *ir,const cJSON *legacy){
    NativeProgramIRInfo info;CHECK(native_program_ir_info(ir,&info));
    const cJSON *p=field(legacy,"preview"),*blocks=field(p,"blocks");
    CHECK(info.version==1&&info.instruction_count==(unsigned)cJSON_GetArraySize(blocks));
    CHECK(!strcmp(info.document_key,field(p,"document_key")->valuestring));
    CHECK(!strcmp(native_program_ir_source(ir),field(legacy,"source")->valuestring));
    same_point(info.end,field(p,"end"));same_point(info.bounds_min,field(field(p,"bounds"),"low"));same_point(info.bounds_max,field(field(p,"bounds"),"high"));same_number(info.length_mm,field(p,"length_mm"));
    const char *types[]={"line","arc","dwell","spindle","coolant","tool_select","tool_change","compensation","program_stop"};
    unsigned n=0,moves=0;const cJSON *b;
    cJSON_ArrayForEach(b,blocks){
        NativeProgramFrame f;size_t before=allocations;CHECK(native_program_ir_frame(ir,n,&f));CHECK(allocations==before);n++;
        CHECK(f.kind>=1&&f.kind<=9&&!strcmp(types[f.kind-1],field(b,"type")->valuestring));
        CHECK(f.instruction_index==numeric(b,"index")&&f.source_line==numeric(b,"source_line")&&f.source_occurrence==numeric(b,"source_occurrence")&&f.source_count==numeric(b,"source_count"));
        CHECK(f.source_call_count==(unsigned)cJSON_GetArraySize(field(b,"source_calls")));
        for(unsigned i=0;i<f.source_call_count;i++)CHECK(f.source_calls[i]==cJSON_GetArrayItem(field(b,"source_calls"),(int)i)->valuedouble);
        if(f.kind==NATIVE_IR_LINE||f.kind==NATIVE_IR_ARC){
            moves++;same_point(f.start,field(b,"start"));same_point(f.end,field(b,"end"));same_number(f.feed_mm_min,field(b,"feed"));CHECK(f.rapid==cJSON_IsTrue(field(b,"rapid")));
            CHECK(f.blend_tolerance_mm==(field(b,"blend_tolerance_mm")?numeric(b,"blend_tolerance_mm"):0.));
            if(f.kind==NATIVE_IR_ARC){
                CHECK(f.plane==(field(b,"plane")?numeric(b,"plane"):17.));CHECK(f.clockwise==cJSON_IsTrue(field(b,"clockwise")));
                for(int axis=0;axis<2;axis++)same_number(f.centre[plane_axis(f.plane,axis)],cJSON_GetArrayItem(field(b,"centre"),axis));
                CHECK(isfinite(f.sweep_radians)&&f.sweep_radians!=0.&&f.radius_mm>0.);CHECK((f.sweep_radians<0.)==f.clockwise);
            }
        }else if(f.kind==NATIVE_IR_DWELL)same_number(f.seconds,field(b,"seconds"));
        else if(f.kind==NATIVE_IR_SPINDLE||f.kind==NATIVE_IR_COOLANT){CHECK(f.enabled==cJSON_IsTrue(field(b,"enabled")));if(f.kind==NATIVE_IR_SPINDLE)same_number(f.rpm,field(b,"rpm"));}
        else if(f.kind==NATIVE_IR_COMPENSATION){CHECK(f.compensation_mode==numeric(b,"mode"));same_number(f.radius_mm,field(b,"radius"));CHECK(cJSON_IsNull(field(b,"tool_number"))?f.tool_number==0:f.tool_number==numeric(b,"tool_number"));}
        else if(f.kind==NATIVE_IR_TOOL_SELECT||f.kind==NATIVE_IR_TOOL_CHANGE)CHECK(f.tool_number==numeric(b,"tool_number"));
    }
    CHECK(moves==info.motion_count&&info.non_motion_count==n-moves);
    NativeProgramFrame unchanged={.kind=99};CHECK(!native_program_ir_frame(ir,n,&unchanged)&&unchanged.kind==99);
    cJSON *document=native_program_ir_document(ir);CHECK(document);const cJSON *preview=field(document,"preview");
    CHECK(!field(preview,"blocks")&&!field(preview,"duration_estimate"));CHECK(cJSON_IsFalse(field(preview,"drawing_available"))&&cJSON_GetArraySize(field(preview,"segments"))==0);
    CHECK(!strcmp(field(preview,"document_key")->valuestring,info.document_key));cJSON_Delete(document);
}
static bool compare(const cJSON *data,const cJSON *tools,const cJSON *profile){
    char error[512];begin_fault(0);
    cJSON *legacy=native_program_request("program_compile",data,tools,profile,error,sizeof(error));
    NativeProgramIR *ir=native_program_ir_compile(data,tools,profile,error,sizeof(error));
    if(!!legacy!=!!ir){fprintf(stderr,"IR mismatch: %s\n",error);CHECK(false);}
    if(ir)compare_frames(ir,legacy);
    bool valid=ir!=NULL;native_program_ir_free(ir);cJSON_Delete(legacy);end_fault();return valid;
}
static void fixtures(const char *name){
    FILE *file=fopen(name,"rb");CHECK(file);char *line=NULL;size_t size=0;unsigned accepted=0,rejected=0;
    while(getline(&line,&size,file)>0){
        cJSON *row=cJSON_Parse(line);CHECK(row);const cJSON *q=field(row,"query");
        if(q&&cJSON_IsString(field(q,"action"))&&!strcmp(field(q,"action")->valuestring,"program_compile")){
            if(compare(field(q,"data"),field(q,"tools"),field(q,"profile")))accepted++;else rejected++;
        }cJSON_Delete(row);
    }
    CHECK(accepted>20&&rejected>20);free(line);CHECK(!fclose(file));
    printf("IR legacy fixtures: %u accepted, %u rejected\n",accepted,rejected);
}
static cJSON *request_source(const char *source){cJSON *r=cJSON_CreateObject();CHECK(r&&cJSON_AddStringToObject(r,"source",source));return r;}
static void planes_and_events(void){
    const char *sources[]={
        "G21 G90 G17 G94\nG0 X1 Y0 Z0\nG3 X0 Y1 I-1 J0 Z2 F60\n",
        "G21 G90 G18 G94\nG0 X1 Y0 Z0\nG3 X0 Z1 I-1 K0 Y2 F60\nG17\nG1 X2 Y2 F60\n",
        "G21 G90 G19 G94\nG0 X0 Y1 Z0\nG3 Y0 Z1 J-1 K0 X2 F60\n",
        "G21 G90 G17 G94\nG52 X2 Y3 Z4\nG1 X1 Y1 Z1 F60\nG91\nG1 X-1 Y-2 Z-3\n",
        "G21 G90 G17 G94\nG64 P.01\nG1 X1 F60\nM3\nM8\nG4 P.2\nM0\nM5\nM9\nG61\nG1 X0\n",
        "G21 G90 G17 G94\nT1\nM6\nG1 X1 F60\n"
    };
    for(unsigned i=0;i<sizeof(sources)/sizeof(*sources);i++){cJSON *r=request_source(sources[i]);CHECK(compare(r,NULL,NULL));cJSON_Delete(r);}
    cJSON *r=request_source("(encoding ä \" \\ \t)\nT1\nM6\nG1 X1 F60\n");
    cJSON *tools=cJSON_Parse("{\"tools\":[{\"number\":1,\"name\":\"ä \\\" \\\\ \\b \\f \\r \\t \\n\",\"diameter\":2,\"diameter_correction\":0}],\"revision\":\"synthetic\"}");
    CHECK(tools&&compare(r,tools,NULL));cJSON_Delete(tools);cJSON_Delete(r);
}
static void ownership_and_oom(void){
    cJSON *r=request_source("(UTF8: ä \" \\ \t)\nG21 G90 G17 G94\nG1 X1 F60\nM3\nG4 P.1\nM0\nM5\n");
    char error[512];begin_fault(0);NativeProgramIR *ir=native_program_ir_compile(r,NULL,NULL,error,sizeof(error));CHECK(ir);size_t total=allocations;
    native_program_ir_free(ir);end_fault();
    for(size_t failure=1;failure<=total;failure++){
        begin_fault(failure);ir=native_program_ir_compile(r,NULL,NULL,error,sizeof(error));CHECK(!ir&&*error);end_fault();
    }
    begin_fault(0);ir=native_program_ir_compile(r,NULL,NULL,error,sizeof(error));CHECK(ir);
    cJSON_InitHooks(NULL);cJSON_Delete(r);cJSON_Hooks hooks={observed_json_malloc,observed_json_free};cJSON_InitHooks(&hooks);
    NativeProgramFrame f;CHECK(native_program_ir_frame(ir,0,&f)&&f.end[0]==1.);CHECK(strstr(native_program_ir_source(ir),"UTF8"));
    allocations=0;cJSON *document=native_program_ir_document(ir);CHECK(document);size_t docs=allocations;cJSON_Delete(document);
    size_t retained=live;
    for(size_t failure=1;failure<=docs;failure++){
        allocations=0;fail_at=failure;document=native_program_ir_document(ir);CHECK(!document&&live==retained);
    }
    fail_at=0;native_program_ir_free(ir);end_fault();
}
static void large(void){
    const unsigned motions=8191;size_t capacity=motions*32U+128;char *source=malloc(capacity);CHECK(source);
    size_t used=(size_t)snprintf(source,capacity,"G21 G90 G17 G94\n");
    for(unsigned i=0;i<motions;i++)used+=(size_t)snprintf(source+used,capacity-used,"G1 X%u F60\n",(i&1U)?0:1);
    cJSON *r=request_source(source);free(source);CHECK(compare(r,NULL,NULL));
    char error[512];begin_fault(0);NativeProgramIR *ir=native_program_ir_compile(r,NULL,NULL,error,sizeof(error));CHECK(ir);size_t total=allocations;
    CHECK(json_peak<256&&json_largest<1024); /* One analytic block, never a preview tree or escaped source string. */
    NativeProgramIRInfo info;CHECK(native_program_ir_info(ir,&info)&&info.instruction_count==motions);native_program_ir_free(ir);end_fault();
    const size_t early[]={1,2,3,4,5,6,7,8};
    for(unsigned i=0;i<sizeof(early)/sizeof(*early)+6;i++){
        size_t failure=i<8?early[i]:i==8?total/4:i==9?total/2:i==10?total*3/4:total-(i-11);
        begin_fault(failure);ir=native_program_ir_compile(r,NULL,NULL,error,sizeof(error));CHECK(!ir&&*error);end_fault();
    }
    cJSON_Delete(r);
}
int main(int argc,char **argv){
    CHECK(argc==2);CHECK(!native_program_ir_compile(NULL,NULL,NULL,NULL,0));CHECK(!native_program_ir_frame(NULL,0,NULL));CHECK(!native_program_ir_document(NULL));
    fixtures(argv[1]);planes_and_events();ownership_and_oom();large();printf("Native analytic IR: %u checks PASS\n",checks);return 0;
}
