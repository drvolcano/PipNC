#define _POSIX_C_SOURCE 200809L
#include "preview.h"
#include "../../src/backend/programs.h"
#include "../../src/backend/diagnostic_json.h"
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define PREVIEW_INPUT_LIMIT (8U * 1024U * 1024U)

static bool put(cJSON *object,const char *key,cJSON *value) {
    if(!value)return false;
    if(!cJSON_AddItemToObjectCS(object,key,value)){cJSON_Delete(value);return false;}
    return true;
}
static bool fields(const cJSON *object,const char *const *keys,size_t count) {
    if(!cJSON_IsObject(object))return false;
    const cJSON *item;
    cJSON_ArrayForEach(item,object){
        bool known=false;
        if(!item->string)return false;
        for(size_t n=0;n<count;n++)if(!strcmp(item->string,keys[n]))known=true;
        if(!known)return false;
        for(const cJSON *previous=object->child;previous!=item;previous=previous->next)
            if(!strcmp(previous->string,item->string))return false;
    }
    return true;
}
/* cJSON stores C strings: refuse an escaped NUL instead of silently compiling
 * a truncated source/revision. Escaped backslashes are skipped as one unit. */
static bool text_input(const char *text,size_t *size) {
    if(!text)return false;
    *size=strnlen(text,PREVIEW_INPUT_LIMIT+1U);
    if(*size>PREVIEW_INPUT_LIMIT)return false;
    bool quoted=false;
    unsigned depth=0;
    for(size_t i=0;i<*size;i++){
        unsigned char ch=(unsigned char)text[i];
        if(quoted){
            if(ch=='\\'){
                if(i+1>=*size)return false;
                if(text[i+1]=='u'&&i+5<*size&&!memcmp(text+i+2,"0000",4))return false;
                i++;
            }else if(ch=='"')quoted=false;
            else if(ch<32)return false;
        }else if(ch=='"')quoted=true;
        else if(ch=='-'||(ch>='0'&&ch<='9')){
            size_t n=i;
            if(text[n]=='-')n++;
            if(n>=*size)return false;
            if(text[n]=='0')n++;
            else if(text[n]>='1'&&text[n]<='9'){do{n++;}while(n<*size&&text[n]>='0'&&text[n]<='9');}
            else return false;
            if(n<*size&&text[n]=='.'){
                n++;size_t first=n;while(n<*size&&text[n]>='0'&&text[n]<='9')n++;
                if(n==first)return false;
            }
            if(n<*size&&(text[n]=='e'||text[n]=='E')){
                n++;if(n<*size&&(text[n]=='+'||text[n]=='-'))n++;
                size_t first=n;while(n<*size&&text[n]>='0'&&text[n]<='9')n++;
                if(n==first)return false;
            }
            if(n<*size&&text[n]!=','&&text[n]!=']'&&text[n]!='}'&&text[n]!=' '&&text[n]!='\t'&&text[n]!='\r'&&text[n]!='\n')return false;
            i=n-1;
        }
        else if(ch=='{'||ch=='['){if(++depth>64)return false;}
        else if(ch=='}'||ch==']'){if(!depth)return false;depth--;}
    }
    return !quoted&&!depth;
}
static bool key_valid(const cJSON *key) {
    if(!cJSON_IsString(key)||strlen(key->valuestring)!=64)return false;
    for(unsigned i=0;i<64;i++){
        unsigned char ch=(unsigned char)key->valuestring[i];
        if(!((ch>='0'&&ch<='9')||(ch>='a'&&ch<='f')))return false;
    }
    return true;
}
static bool key_matches(const char *a,const char *b) {
    unsigned difference=0;
    for(unsigned i=0;i<64;i++)difference|=(unsigned char)a[i]^(unsigned char)b[i];
    return difference==0;
}
static PipNcDiagnostic preview_diagnostic(uint32_t id) {
    PipNcDiagnostic out=pipnc_diagnostic(id);pipnc_diagnostic_resource(&out,PIPNC_RESOURCE_PREVIEW);return out;
}
static char *reply(cJSON *result,PipNcDiagnostic diagnostic) {
    cJSON *out=cJSON_CreateObject();
    if(!out){cJSON_Delete(result);return NULL;}
    if(!put(out,"ok",cJSON_CreateBool(result!=NULL))){cJSON_Delete(result);cJSON_Delete(out);return NULL;}
    if(result){if(!put(out,"result",result)){cJSON_Delete(out);return NULL;}}
    else if(!put(out,"message",pipnc_diagnostic_json(&diagnostic))){cJSON_Delete(out);return NULL;}
    char *printed=native_program_json_print_precise(out);
    cJSON_Delete(out);
    return printed;
}
char *pipnc_preview(const char *input_json) {
    static const char *const input_fields[]={"source","compile_context","tools","profile","expected_document_key"};
    static const char *const context_fields[]={"preview_tool_diameter","tool_number","tool_revision"};
    size_t size=0;
    if(!text_input(input_json,&size))return reply(NULL,preview_diagnostic(PIPNC_DIAG_NC_PREVIEW_INPUT_INVALID));
    cJSON *input=cJSON_ParseWithLengthOpts(input_json,size+1,NULL,true);
    cJSON *request=NULL,*result=NULL;
    /* cJSON does not distinguish syntax failure from allocation failure here.
     * Keep that observation honest instead of inventing either root cause. */
    PipNcDiagnostic reason=preview_diagnostic(input?PIPNC_DIAG_NC_PREVIEW_SCHEMA_INVALID:PIPNC_DIAG_NC_PREVIEW_PARSE_FAILED);
    if(!fields(input,input_fields,sizeof(input_fields)/sizeof(input_fields[0])))goto done;
    const cJSON *source=cJSON_GetObjectItemCaseSensitive(input,"source");
    const cJSON *context=cJSON_GetObjectItemCaseSensitive(input,"compile_context");
    const cJSON *tools=cJSON_GetObjectItemCaseSensitive(input,"tools");
    const cJSON *profile=cJSON_GetObjectItemCaseSensitive(input,"profile");
    const cJSON *expected=cJSON_GetObjectItemCaseSensitive(input,"expected_document_key");
    if(!cJSON_IsString(source)||!tools||(!cJSON_IsNull(tools)&&!cJSON_IsObject(tools))||
       !profile||(!cJSON_IsNull(profile)&&!cJSON_IsObject(profile)))goto done;
    if(!fields(context,context_fields,sizeof(context_fields)/sizeof(context_fields[0]))){reason=preview_diagnostic(PIPNC_DIAG_NC_PREVIEW_CONTEXT_INVALID);goto done;}
    if(expected&&!key_valid(expected)){reason=preview_diagnostic(PIPNC_DIAG_NC_PREVIEW_KEY_INVALID);goto done;}
    request=cJSON_Duplicate(context,true);
    if(!request||!put(request,"source",cJSON_CreateString(source->valuestring))){reason=preview_diagnostic(PIPNC_DIAG_NC_PREVIEW_MEMORY);goto done;}
    result=native_program_request_diagnostic("program_compile",request,cJSON_IsNull(tools)?NULL:tools,
                                  cJSON_IsNull(profile)?NULL:profile,&reason);
    if(!result)goto done;
    const cJSON *preview=cJSON_GetObjectItemCaseSensitive(result,"preview");
    const cJSON *actual=cJSON_GetObjectItemCaseSensitive(preview,"document_key");
    if(!key_valid(actual)||(expected&&!key_matches(expected->valuestring,actual->valuestring))){
        cJSON_Delete(result);result=NULL;reason=preview_diagnostic(PIPNC_DIAG_NC_PREVIEW_KEY_MISMATCH);
    }
done:
    cJSON_Delete(request);cJSON_Delete(input);
    return reply(result,reason);
}
void pipnc_preview_free(char *output_json) { cJSON_free(output_json); }
