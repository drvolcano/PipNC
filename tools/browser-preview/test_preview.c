/* Actual wrapper + unmodified compiler. Run ./tools/browser-preview/test.sh
 * [--sanitize]. Test outputs live only in a private temporary directory. */
#define _POSIX_C_SOURCE 200809L
#include "preview.h"
#include "../../src/backend/programs.h"
#include "../../src/backend/program_ir.h"
#include <openssl/sha.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Inject failure only at the wrapper's own cJSON/formatter API boundaries.
 * The compiler and cJSON remain their actual separately compiled code. */
static size_t operation,fail_at;
static int fail(void){return ++operation==fail_at;}
static cJSON *checked_object(void){return fail()?NULL:cJSON_CreateObject();}
static cJSON *checked_string(const char *s){return fail()?NULL:cJSON_CreateString(s);}
static cJSON *checked_bool(cJSON_bool b){return fail()?NULL:cJSON_CreateBool(b);}
static cJSON *checked_duplicate(const cJSON *v,cJSON_bool recurse){return fail()?NULL:cJSON_Duplicate(v,recurse);}
static cJSON *checked_parse(const char *s,size_t n,const char **end,cJSON_bool term){return fail()?NULL:cJSON_ParseWithLengthOpts(s,n,end,term);}
static cJSON_bool checked_add(cJSON *o,const char *k,cJSON *v){return fail()?false:cJSON_AddItemToObjectCS(o,k,v);}
static char *checked_print(const cJSON *v){return fail()?NULL:native_program_json_print_precise(v);}
#define cJSON_CreateObject checked_object
#define cJSON_CreateString checked_string
#define cJSON_CreateBool checked_bool
#define cJSON_Duplicate checked_duplicate
#define cJSON_ParseWithLengthOpts checked_parse
#define cJSON_AddItemToObjectCS checked_add
#define native_program_json_print_precise checked_print
#include "preview.c"
#undef cJSON_CreateObject
#undef cJSON_CreateString
#undef cJSON_CreateBool
#undef cJSON_Duplicate
#undef cJSON_ParseWithLengthOpts
#undef cJSON_AddItemToObjectCS
#undef native_program_json_print_precise

static unsigned checks;
static FILE *manifest;
#define CHECK(x) do{assert(x);checks++;}while(0)
static cJSON *parse(const char *text){cJSON *v=cJSON_Parse(text);CHECK(v);return v;}
static char *read_file(const char *name){
    FILE *f=fopen(name,"rb");CHECK(f);CHECK(fseek(f,0,SEEK_END)==0);long n=ftell(f);CHECK(n>=0);rewind(f);
    char *out=malloc((size_t)n+1);CHECK(out);CHECK(fread(out,1,(size_t)n,f)==(size_t)n);out[n]=0;CHECK(!fclose(f));return out;
}
static cJSON *input_for(const char *source,const cJSON *context,const cJSON *tools,const cJSON *profile){
    cJSON *in=cJSON_CreateObject();CHECK(in);
    CHECK(cJSON_AddStringToObject(in,"source",source));
    CHECK(cJSON_AddItemToObject(in,"compile_context",cJSON_Duplicate(context,true)));
    CHECK(cJSON_AddItemToObject(in,"tools",tools?cJSON_Duplicate(tools,true):cJSON_CreateNull()));
    CHECK(cJSON_AddItemToObject(in,"profile",profile?cJSON_Duplicate(profile,true):cJSON_CreateNull()));return in;
}
static char *call(const cJSON *input){char *text=cJSON_PrintUnformatted(input);CHECK(text);char *out=pipnc_preview(text);cJSON_free(text);return out;}
static void expect_reject(const char *text){char *out=pipnc_preview(text);CHECK(out);cJSON *r=parse(out);CHECK(cJSON_IsFalse(cJSON_GetObjectItem(r,"ok")));CHECK(!cJSON_GetObjectItem(r,"result"));CHECK(cJSON_IsObject(cJSON_GetObjectItem(r,"message")));CHECK(!cJSON_GetObjectItem(r,"error"));cJSON_Delete(r);pipnc_preview_free(out);}
static void parity(const char *name,const char *source,const cJSON *context,const cJSON *tools,const cJSON *profile){
    cJSON *input=input_for(source,context,tools,profile),*request=cJSON_Duplicate(context,true);CHECK(request);CHECK(cJSON_AddStringToObject(request,"source",source));
    char error[1024]={0};PipNcDiagnostic diagnostic;
    cJSON *legacy=native_program_request("program_compile",request,tools,profile,error,sizeof(error));
    cJSON *expected=native_program_request_diagnostic("program_compile",request,tools,profile,&diagnostic);
    CHECK((legacy!=NULL)==(expected!=NULL));
    if(expected){
        CHECK(diagnostic.id==0);
        cJSON *normalized=cJSON_Duplicate(expected,true);CHECK(normalized);
        cJSON *np=cJSON_GetObjectItem(normalized,"preview"),*lp=cJSON_GetObjectItem(legacy,"preview");
        cJSON *duration=cJSON_GetObjectItem(np,"duration_estimate");
        CHECK(cJSON_IsArray(cJSON_GetObjectItem(duration,"note_codes")));
        CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(duration,"notes"))==0);
        cJSON_DeleteItemFromObject(duration,"note_codes");
        CHECK(cJSON_ReplaceItemInObject(duration,"notes",cJSON_Duplicate(cJSON_GetObjectItem(cJSON_GetObjectItem(lp,"duration_estimate"),"notes"),true)));
        cJSON_DeleteItemFromObject(np,"drawing_message");
        const cJSON *legacy_note=cJSON_GetObjectItem(lp,"drawing_note");
        if(legacy_note)CHECK(cJSON_AddItemToObject(np,"drawing_note",cJSON_Duplicate(legacy_note,true)));
        /* The optional drawing annotation precedes duration_estimate in legacy.
         * Compare objects structurally plus full exact numeric/analytic fields. */
        CHECK(cJSON_Compare(normalized,legacy,true));
        const cJSON *codes=cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(expected,"preview"),"duration_estimate"),"note_codes");
        CHECK(cJSON_GetArraySize(codes)==cJSON_GetArraySize(cJSON_GetObjectItem(cJSON_GetObjectItem(lp,"duration_estimate"),"notes")));
        cJSON_Delete(normalized);
    }else CHECK(diagnostic.id>=30000&&diagnostic.id<31000);
    cJSON_Delete(legacy);
    char *out=call(input);CHECK(out);cJSON *reply_json=parse(out);const cJSON *result=cJSON_GetObjectItem(reply_json,"result");
    if(manifest){
        cJSON *row=cJSON_CreateObject();CHECK(row);CHECK(cJSON_AddStringToObject(row,"name",name));
        CHECK(cJSON_AddItemToObject(row,"input",cJSON_Duplicate(input,true)));
        CHECK(cJSON_AddItemToObject(row,"expected",cJSON_Duplicate(reply_json,true)));
        char *line=native_program_json_print_precise(row);CHECK(line);CHECK(fprintf(manifest,"%s\n",line)>0);cJSON_free(line);cJSON_Delete(row);
    }
    if(!expected){CHECK(cJSON_IsFalse(cJSON_GetObjectItem(reply_json,"ok")));CHECK(!result);cJSON *wanted=pipnc_diagnostic_json(&diagnostic);CHECK(wanted);CHECK(cJSON_Compare(wanted,cJSON_GetObjectItem(reply_json,"message"),true));cJSON_Delete(wanted);CHECK(!cJSON_GetObjectItem(reply_json,"error"));}
    else{
        CHECK(cJSON_IsTrue(cJSON_GetObjectItem(reply_json,"ok")));CHECK(result);
        char *a=native_program_json_print_precise(expected),*b=native_program_json_print_precise(result);CHECK(a&&b);CHECK(!strcmp(a,b));cJSON_free(a);cJSON_free(b);
        const cJSON *key=cJSON_GetObjectItem(cJSON_GetObjectItem(result,"preview"),"document_key");CHECK(cJSON_IsString(key));
        if(!strcmp(name,"haase-sphere-burnin-100mm-1mm.nc")){
            const cJSON *preview=cJSON_GetObjectItem(result,"preview");
            CHECK(cJSON_GetNumberValue(cJSON_GetObjectItem(preview,"move_count"))==7948);
#if NP_LARGE_DRAWING_BUDGET == 131072
            CHECK(cJSON_GetNumberValue(cJSON_GetObjectItem(preview,"segment_count"))==78370);
            CHECK(!cJSON_IsTrue(cJSON_GetObjectItem(preview,"drawing_simplified")));
#else
            CHECK(cJSON_GetNumberValue(cJSON_GetObjectItem(preview,"segment_count"))==7948);
            CHECK(cJSON_GetNumberValue(cJSON_GetObjectItem(preview,"drawing_requested_segments"))==78370);
            CHECK(cJSON_IsTrue(cJSON_GetObjectItem(preview,"drawing_simplified")));
#endif
        }
        NativeProgramIR *ir=native_program_ir_compile_diagnostic(request,tools,profile,&diagnostic);CHECK(ir);NativeProgramIRInfo info;CHECK(native_program_ir_info(ir,&info));CHECK(!strcmp(info.document_key,key->valuestring));native_program_ir_free(ir);
        CHECK(cJSON_AddStringToObject(input,"expected_document_key",key->valuestring));char *matched=call(input);CHECK(matched);cJSON *m=parse(matched);CHECK(cJSON_IsTrue(cJSON_GetObjectItem(m,"ok")));cJSON_Delete(m);pipnc_preview_free(matched);
        cJSON *wrong=cJSON_GetObjectItem(input,"expected_document_key");CHECK(cJSON_SetValuestring(wrong,"0000000000000000000000000000000000000000000000000000000000000000"));
        char *mismatch=call(input);CHECK(mismatch);m=parse(mismatch);CHECK(cJSON_IsFalse(cJSON_GetObjectItem(m,"ok")));CHECK(!cJSON_GetObjectItem(m,"result"));cJSON_Delete(m);pipnc_preview_free(mismatch);
        printf("PARITY %s %s\n",name,key->valuestring);
    }
    cJSON_Delete(request);cJSON_Delete(expected);cJSON_Delete(input);cJSON_Delete(reply_json);pipnc_preview_free(out);
}
static size_t live;
static void *tracked_malloc(size_t n){void *p=malloc(n);if(p)live++;return p;}
static void tracked_free(void *p){if(p){CHECK(live);live--;free(p);}}
static void boundary_oom(void){
    const char *in="{\"source\":\"G1 X1 F300\\nM30\",\"compile_context\":{},\"tools\":null,\"profile\":null}";
    cJSON_Hooks hooks={tracked_malloc,tracked_free};cJSON_InitHooks(&hooks);
    operation=0;fail_at=0;char *out=pipnc_preview(in);CHECK(out);size_t total=operation;pipnc_preview_free(out);CHECK(live==0);
    for(size_t n=1;n<=total;n++){
        operation=0;fail_at=n;out=pipnc_preview(in);
        if(out){cJSON *r=parse(out);CHECK(cJSON_IsFalse(cJSON_GetObjectItem(r,"ok")));cJSON_Delete(r);pipnc_preview_free(out);}
        CHECK(live==0);
    }
    fail_at=0;cJSON_InitHooks(NULL);printf("WRAPPER_OOM %zu boundaries\n",total);
}
static void sha_vectors(void){
    const char *messages[]={"","abc","abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"};
    const char *digests[]={"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"};
    for(unsigned n=0;n<3;n++){
        unsigned char digest[32],streamed[32];char hex[65];SHA256_CTX ctx;CHECK(SHA256_Init(&ctx));
        size_t len=strlen(messages[n]);for(size_t i=0;i<len;i++)CHECK(SHA256_Update(&ctx,messages[n]+i,1));CHECK(SHA256_Final(streamed,&ctx));
        CHECK(SHA256((const unsigned char*)messages[n],len,digest));CHECK(!memcmp(digest,streamed,32));
        for(unsigned k=0;k<32;k++)snprintf(hex+2*k,3,"%02x",digest[k]);CHECK(!strcmp(hex,digests[n]));
    }
}
static void fixture_matrix(void){
    FILE *f=fopen("tests/native/fixtures/programs.jsonl","r");CHECK(f);
    char *line=NULL;size_t capacity=0;CHECK(getline(&line,&capacity,f)>0);cJSON *header=parse(line);
    const cJSON *contexts=cJSON_GetObjectItem(header,"contexts");unsigned count=0;
    while(getline(&line,&capacity,f)>0){
        cJSON *row=parse(line);const cJSON *query=cJSON_GetObjectItem(row,"query");
        const char *action=cJSON_GetStringValue(cJSON_GetObjectItem(query,"action"));
        if(action&&!strcmp(action,"program_compile")){
            const char *name=cJSON_GetStringValue(cJSON_GetObjectItem(row,"name"));
            const char *context_name=cJSON_GetStringValue(cJSON_GetObjectItem(row,"context"));
            const cJSON *config=cJSON_GetObjectItem(contexts,context_name);
            const cJSON *data=cJSON_GetObjectItem(query,"data");
            const char *source=cJSON_GetStringValue(cJSON_GetObjectItem(data,"source"));
            cJSON *context=cJSON_Duplicate(data,true);CHECK(context);cJSON_DeleteItemFromObject(context,"source");
            static const char *const allowed[]={"preview_tool_diameter","tool_number","tool_revision"};
            if(source&&fields(context,allowed,3)){
                parity(name,source,context,cJSON_GetObjectItem(config,"tools"),cJSON_GetObjectItem(config,"profile"));count++;
            }
            cJSON_Delete(context);
        }
        cJSON_Delete(row);
    }
    CHECK(!ferror(f));CHECK(!fclose(f));free(line);cJSON_Delete(header);CHECK(count>=90);printf("COMPILE_MATRIX %u cases\n",count);
}
int main(int argc,char **argv){
    CHECK(argc==2||argc==3);if(argc==3){manifest=fopen(argv[2],"w");CHECK(manifest);}CHECK(!chdir(argv[1]));
    sha_vectors();
    cJSON *context=parse("{}"),*profile=parse("{\"max_speed\":100,\"acceleration\":20}");
    const char *files[]={"haase-sphere-burnin-100mm-1mm.nc","cutter-circle-inside.nc","haase-xyz-check-20mm.nc","haase-fullspeed-axes.nc","subprogram-pattern.nc","lupus-demo.nc","cutter-circle-outside.nc"};
    cJSON *tools=parse("{\"revision\":\"r1\",\"selected_tool\":1,\"tools\":[{\"number\":1,\"name\":\"Fräser ä\\n\\\"\\\\\",\"diameter\":2,\"diameter_correction\":0}]}");
    for(unsigned i=0;i<7;i++){char path[256];snprintf(path,sizeof(path),"examples/%s",files[i]);char *s=read_file(path);parity(files[i],s,context,tools,profile);free(s);}
    parity("planes", "G17 G1 X1 F300\nG2 X1 I-.5 J0\nG18 G3 X1 I-.5 K0\nG19 G2 Y0 J0 K-.5\nM30",context,NULL,profile);
    parity("all-planes-helix", "G17 G1 X1 F300\nG2 X1 Z1 I-.5 J0\nG18 G3 X1 Y1 I-.5 K0\nG19 G2 Y1 X2 J0 K-.5\nM30",context,NULL,profile);
    cJSON *selected=parse("{\"preview_tool_diameter\":99,\"tool_number\":1,\"tool_revision\":\"r1\"}");
    parity("selected-correction", "G1 X1 F300\nT1 M6\nG1 Y1\nM30",selected,tools,profile);
    parity("selected-stale", "G1 X1 F300",selected,NULL,profile);
    parity("syntax-error", "G1 Xnan",context,NULL,profile);
    parity("nul-literal", "(literal \\u0000 in comment)\nG1 X1 F300",context,NULL,NULL);
    const char *bad[]={"null","{}","{\"source\":\"G1 X1 F300\",\"compile_context\":{},\"tools\":null}","{\"source\":\"G1 X1\",\"source\":\"G1 X2\",\"compile_context\":{},\"tools\":null,\"profile\":null}","{\"source\":\"G1 X1\\u0000G1 X2\",\"compile_context\":{},\"tools\":null,\"profile\":null}","{\"source\":\"G1 X1 F300\",\"compile_context\":{\"source\":\"G1 X2\"},\"tools\":null,\"profile\":null}","{\"source\":\"G1 X1 F300\",\"compile_context\":{\"preview_tool_diameter\":01},\"tools\":null,\"profile\":null}","{\"source\":\"G1 X1 F300\",\"compile_context\":{\"preview_tool_diameter\":1.},\"tools\":null,\"profile\":null}","{\"source\":\"G1 X1 F300\",\"compile_context\":{},\"tools\":null,\"profile\":null,\"expected_document_key\":\"BAD\"}"};
    for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);i++)expect_reject(bad[i]);
    fixture_matrix();
    if(manifest){CHECK(!fclose(manifest));manifest=NULL;}
    expect_reject(NULL);
    char *huge=malloc(PREVIEW_INPUT_LIMIT+2U);CHECK(huge);memset(huge,' ',PREVIEW_INPUT_LIMIT+1U);huge[PREVIEW_INPUT_LIMIT+1U]=0;expect_reject(huge);free(huge);
    boundary_oom();cJSON_Delete(context);cJSON_Delete(profile);cJSON_Delete(tools);cJSON_Delete(selected);
    pipnc_preview_free(NULL);printf("PASS %u checks\n",checks);return 0;
}
