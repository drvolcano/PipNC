#ifndef P4_TEST_FIXTURE_MACHINE_H
#define P4_TEST_FIXTURE_MACHINE_H
/* Public, offline fixtures only. Match the real split-file parser contract;
 * do not infer or duplicate INI fields in a test-side parser. */
#include "../../src/firmware/main/p4_settings.h"
#include <stdio.h>
#include <string.h>

static bool p4_test_fixture_read(const char *path,char data[P4_SETTINGS_MAX_BYTES+1],size_t *length,char *error,size_t size){
    FILE *file=fopen(path,"rb");
    if(!file){if(error&&size)snprintf(error,size,"Public fixture could not be opened: %s",path);return false;}
    *length=fread(data,1,P4_SETTINGS_MAX_BYTES+1,file);
    bool ok=!ferror(file);if(fclose(file))ok=false;
    if(!ok||*length>P4_SETTINGS_MAX_BYTES){if(error&&size)snprintf(error,size,"Public fixture could not be read completely: %s",path);return false;}
    return true;
}
static bool p4_test_machine_fixture(P4MachineSettings *out,const char *path,char *error,size_t size){
    char data[P4_SETTINGS_MAX_BYTES+1];size_t length;bool split=false;
    memset(out,0,sizeof(*out));out->status=P4_SETTINGS_INVALID;
    P4MachineSettings base;PipNcDiagnostic diagnostic={0};
    if(!p4_test_fixture_read(path,data,&length,error,size))return false;
    if(!p4_machine_settings_parse_file(&base,&split,data,length,&diagnostic)){
        if(error&&size)snprintf(error,size,"Public fixture diagnostic ID %u",diagnostic.id);
        return false;
    }
    if(!split){*out=base;return true;}
    const char *slash=strrchr(path,'/');size_t prefix=slash?(size_t)(slash+1-path):0;
    char pos[1024];int n=snprintf(pos,sizeof(pos),"%.*sPOS.example.ini",(int)prefix,path);
    if(n<0||(size_t)n>=sizeof(pos)){if(error&&size)snprintf(error,size,"Public fixture path is too long.");return false;}
    if(!p4_test_fixture_read(pos,data,&length,error,size))return false;
    if(!p4_pos_settings_parse(out,&base,data,length,&diagnostic)){
        if(error&&size)snprintf(error,size,"Public fixture diagnostic ID %u",diagnostic.id);
        return false;
    }
    return true;
}
#endif
