/* Host-only tests of the real SDK-free parser. All strings below are synthetic
 * placeholders/test vectors, never a deployable Network.ini or credentials.
 * From repository root:
 * cc -std=c11 -O2 -Wall -Wextra -Werror src/firmware/main/p4_settings.c \
 *   tests/esp32-p4/test_settings.c -o /tmp/pipnc-test-settings && /tmp/pipnc-test-settings
 * clang -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
 *   -fno-omit-frame-pointer src/firmware/main/p4_settings.c \
 *   tests/esp32-p4/test_settings.c -o /tmp/pipnc-test-settings-asan && /tmp/pipnc-test-settings-asan
 */
#include "../../src/firmware/main/p4_settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
static unsigned checks;
#define CHECK(v) do{checks++;if(!(v)){fprintf(stderr,"settings check failed, line %d: %s\n",__LINE__,#v);assert(v);}}while(0)
static P4Settings good(const char *text) {
    /* Leaf fixtures share an explicit synthetic mandatory hostname section.
     * The parser itself never fills missing network settings. */
    char complete[8192];if(!strstr(text,"[network]")){int n=snprintf(complete,sizeof(complete),"%s\n[network]\nhostname=PLACEHOLDER-HOST\n",text);CHECK(n>0&&(size_t)n<sizeof(complete));text=complete;}
    P4Settings s;memset(&s,0xa5,sizeof(s));PipNcDiagnostic error={0};
    CHECK(p4_settings_parse(&s,text,strlen(text),&error));
    CHECK(s.status==P4_SETTINGS_VALID);CHECK(!error.id);return s;
}
static void bad_bytes(const void *text,size_t size) {
    P4Settings s,want;memset(&s,0xa5,sizeof(s));memset(&want,0,sizeof(want));want.status=P4_SETTINGS_INVALID;
    PipNcDiagnostic error={0};pipnc_diagnostic_clear(&error);
    CHECK(!p4_settings_parse(&s,text,size,&error));CHECK(!memcmp(&s,&want,sizeof(s)));
    CHECK(error.id);CHECK(error.resource==PIPNC_RESOURCE_NETWORK);
    /* This synthetic sentinel must never escape through a parse error. */
    CHECK(strstr(error.token,"SYNTHETIC_PRIVATE_VALUE")==NULL&&strstr(error.context,"SYNTHETIC_PRIVATE_VALUE")==NULL);
}
static void bad(const char *text){
    if(*text&&text[strlen(text)-1]=='\r'){bad_bytes(text,strlen(text));return;}
    char complete[8192];if(!strstr(text,"[network]")){int n=snprintf(complete,sizeof(complete),"%s\n[network]\nhostname=PLACEHOLDER-HOST\n",text);CHECK(n>0&&(size_t)n<sizeof(complete));text=complete;}
    bad_bytes(text,strlen(text));
}
static void basics(void) {
    P4Settings s=good("[wifi]\nmode=station\nssid=PLACEHOLDER_SSID\npassword=TEST-ONLY\n[web]\nadmin_key=\n");
    CHECK(s.mode==P4_SETTINGS_STATION);CHECK(!strcmp(s.ssid,"PLACEHOLDER_SSID"));CHECK(!strcmp(s.password,"TEST-ONLY"));CHECK(!*s.admin_key);
    CHECK(s.present_keys==31);
    s=good("[wifi]\nmode=ap\nssid=PLACEHOLDER");CHECK(s.mode==P4_SETTINGS_AP);CHECK(!strcmp(s.ssid,"PLACEHOLDER")&&! *s.password&&! *s.admin_key);CHECK(s.present_keys==19);
    s=good("[web]\nadmin_key=\n[wifi]\nmode=station\nssid=OPEN_PLACEHOLDER\npassword=\n");CHECK(!*s.password);CHECK(s.present_keys==31);
    s=good("\xef\xbb\xbf#comment\r\n  [wifi] \t\r\n mode \t= station \t\r\n ssid=PLACEHOLDER\r\n;end\r\n");
    CHECK(!strcmp(s.ssid,"PLACEHOLDER"));CHECK(s.present_keys==(P4_SETTINGS_HAS_MODE|P4_SETTINGS_HAS_SSID|P4_SETTINGS_HAS_HOSTNAME));
    s=good("[wifi]\nmode=\"station\"\nssid=\"  PLACEHOLDER  \"\npassword=\" TEST-ONLY \"\n");
    CHECK(!strcmp(s.ssid,"  PLACEHOLDER  "));CHECK(!strcmp(s.password," TEST-ONLY "));
    s=good("[wifi]\nmode=station\nssid=\"A\"\"B\"\npassword=\"TEST-\\n-\"\"#;=\"\n");
    CHECK(!strcmp(s.ssid,"A\"B"));CHECK(!strcmp(s.password,"TEST-\\n-\"#;="));
    s=good("[wifi]\nmode=station\nssid=#PLACEHOLDER;=kept\npassword=TEST#;= ONLY\n");
    CHECK(!strcmp(s.ssid,"#PLACEHOLDER;=kept"));CHECK(!strcmp(s.password,"TEST#;= ONLY"));
    s=good("[wifi]\nmode=station\nssid=  PLACEHOLDER \t\npassword=TEST-ONLY # literal\n");
    CHECK(!strcmp(s.ssid,"PLACEHOLDER"));CHECK(!strcmp(s.password,"TEST-ONLY # literal"));
    s=good("[wifi]\nmode=station\nssid=PLACEHOLDER\npassword=\"TEST-ONLY\"\"\"\n");CHECK(!strcmp(s.password,"TEST-ONLY\""));
}
static void lengths(void) {
    char text[512],value[80];
    memset(value,'S',32);value[32]=0;snprintf(text,sizeof(text),"[wifi]\nmode=station\nssid=%s\n",value);CHECK(strlen(good(text).ssid)==32);
    value[32]='S';value[33]=0;snprintf(text,sizeof(text),"[wifi]\nmode=station\nssid=%s\n",value);bad(text);
    const unsigned sizes[]={0,7,8,63,64,65};
    for(unsigned i=0;i<sizeof(sizes)/sizeof(*sizes);i++){
        memset(value,'Z',sizes[i]);value[sizes[i]]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\npassword=%s\n",value);
        if(sizes[i]==0||sizes[i]==8||sizes[i]==63)CHECK(strlen(good(text).password)==sizes[i]);else bad(text);
    }
    memset(value,'A',64);value[64]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\npassword=%s\n",value);CHECK(strlen(good(text).password)==64);
    memset(value,'a',48);value[48]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nadmin_key=%s\n",value);CHECK(strlen(good(text).admin_key)==48);
    value[0]='A';snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nadmin_key=%s\n",value);bad(text);
    value[0]='a';value[47]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nadmin_key=%s\n",value);bad(text);
    memset(value,'a',49);value[49]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nadmin_key=%s\n",value);bad(text);
    strcpy(value,"\xc3\xa4");for(unsigned i=1;i<16;i++)strcat(value,"\xc3\xa4");
    snprintf(text,sizeof(text),"[wifi]\nmode=station\nssid=%s\n",value);CHECK(strlen(good(text).ssid)==32);
    strcat(value,"\xc3\xa4");snprintf(text,sizeof(text),"[wifi]\nmode=station\nssid=%s\n",value);bad(text);
}
static void rejection(void) {
    const char *invalid[]={"","# only comments\n","[web]\nadmin_key=\n","[wifi]\nmode=station\n","[wifi]\nmode=station\nssid=\n",
        "[wifi]\nssid=PLACEHOLDER\n","[wifi]\nmode=Station\n","[wifi]\nmode=sta\n","[wifi]\nmode=station # nope\nssid=PLACEHOLDER\n",
        "[other]\nmode=ap\n","[WIFI]\nmode=ap\n","[wifi] #comment\nmode=ap\n","[wifi]\nmode=ap\nssid=PLACEHOLDER\nextra=SYNTHETIC_PRIVATE_VALUE\n",
        "mode=ap\n[wifi]\n","[wifi]\nmode\n","[wifi]\nmode=ap\nssid=PLACEHOLDER\nmode=ap\n","[wifi]\nmode=ap\nssid=PLACEHOLDER\n[wifi]\nssid=X\n",
        "[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nadmin_key=\nadmin_key=\n","[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nssid=PLACEHOLDER\n",
        "[wifi]\nmode=ap\nssid=\"unterminated\n","[wifi]\nmode=ap\nssid=\"A\" trailing\n","[wifi]\nmode=ap\nssid=A\"B\n",
        "[wifi]\nmode=ap\nssid=\"A\nB\"\n","[wifi]\nmode=ap\nssid=PLACEHOLDER\r","[wifi]\rmode=ap\n","[wifi]\nmode=ap\nssid=A\rB\n",
        "[wifi]\nmode=ap\nssid=\"A\tB\"\n","[wifi]\nmode=ap\nssid=PLACEHOLDER\npassword=SYNTHETIC_PRIVATE_VALUE\"bad\n",
        "[wifi]\nmode=ap\nssid=PLACEHOLDER\n[web]\nadmin_key=SYNTHETIC_PRIVATE_VALUE\n"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++)bad(invalid[i]);
    char nul[]="[wifi]\nmode=ap\nssid=PLACEHOLDER\n#nul\0hidden";bad_bytes(nul,sizeof(nul)-1);
    char text[96];const unsigned char bytes[]={0,1,8,11,12,27,31,127,128,192,193,245,255};
    for(unsigned i=0;i<sizeof(bytes);i++){
        int n=snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=A");text[n++]=(char)bytes[i];text[n++]='B';text[n++]='\n';bad_bytes(text,(size_t)n);
    }
    const char *unicode[]={"\xc0\xaf","\xe0\x80\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\xc2\x85","\xe2\x80\xa8","\xe2\x80\xae","\xef\xbb\xbf","\xf0\x9f"};
    for(unsigned i=0;i<sizeof(unicode)/sizeof(*unicode);i++){snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=A%sB\n",unicode[i]);bad(text);}
}
static void hostnames(void) {
    const char missing_host[]="[wifi]\nmode=ap\nssid=PLACEHOLDER\n";bad_bytes(missing_host,sizeof(missing_host)-1);
    const char missing_ap_ssid[]="[wifi]\nmode=ap\n[network]\nhostname=PLACEHOLDER-HOST\n";bad_bytes(missing_ap_ssid,sizeof(missing_ap_ssid)-1);
    const char missing_sta_ssid[]="[wifi]\nmode=station\n[network]\nhostname=PLACEHOLDER-HOST\n";bad_bytes(missing_sta_ssid,sizeof(missing_sta_ssid)-1);
    P4Settings s;
    const char *valid[]={"a","1","ESPnc","espnc-42","a--b","123456"};
    char text[256],name[80];
    for(unsigned i=0;i<sizeof(valid)/sizeof(*valid);i++){
        snprintf(text,sizeof(text),"[network]\nhostname=%s\n[wifi]\nmode=ap\nssid=PLACEHOLDER\n",valid[i]);s=good(text);
        CHECK(!strcmp(s.hostname,valid[i]));CHECK(s.present_keys==(P4_SETTINGS_HAS_MODE|P4_SETTINGS_HAS_SSID|P4_SETTINGS_HAS_HOSTNAME));
    }
    memset(name,'A',63);name[63]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=%s\n",name);
    s=good(text);CHECK(strlen(s.hostname)==63);CHECK(!memcmp(s.hostname,name,64));
    name[63]='A';name[64]=0;snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=%s\n",name);bad(text);
    const char *invalid[]={"","-a","a-","-","a_b","espnc.local","a b","a#b","a;b","a=b","a/b","a:b","\" a\"","\"a \"","\xc3\xa4","SYNTHETIC_PRIVATE_VALUE"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++){
        snprintf(text,sizeof(text),"[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=%s\n",invalid[i]);bad(text);
    }
    bad("[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=one\nhostname=two\n");
    bad("[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=one\n[network]\n");
    bad("[wifi]\nmode=ap\nssid=PLACEHOLDER\nhostname=espnc\n");bad("[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nport=80\n");
    bad("[wifi]\nmode=ap\nssid=PLACEHOLDER\n[Network]\nhostname=espnc\n");
}
static P4MachineSettings machine_good(const char *text) {
    P4MachineSettings m;PipNcDiagnostic error={0};memset(&m,0xa5,sizeof(m));
    CHECK(p4_machine_settings_parse(&m,text,strlen(text),&error));CHECK(p4_machine_settings_valid(&m));CHECK(!error.id);return m;
}
static void machine_bad(const void *text,size_t length) {
    P4MachineSettings m,empty;PipNcDiagnostic error={0};memset(&m,0xa5,sizeof(m));memset(&empty,0,sizeof(empty));empty.status=P4_SETTINGS_INVALID;
    CHECK(!p4_machine_settings_parse(&m,text,length,&error));CHECK(!memcmp(&m,&empty,sizeof(m)));
    CHECK(error.resource==PIPNC_RESOURCE_MACHINE);CHECK(strstr(error.token,"SYNTHETIC_PRIVATE_VALUE")==NULL&&strstr(error.context,"SYNTHETIC_PRIVATE_VALUE")==NULL);
}
static void machine_settings(void) {
    P4MachineSettings m=machine_good("[drive]\n");
    CHECK(m.run_current_ma==4200&&m.hold_current_ma==2100&&m.supply_voltage_mv==48000&&m.full_steps_per_rev==200&&m.present_keys==0);
    m=machine_good("[drive]\nrun_current_ma=1\nhold_current_ma=0\nsupply_voltage_mv=8000\nfull_steps_per_rev=200\n");
    CHECK(m.run_current_ma==1&&m.hold_current_ma==0&&m.supply_voltage_mv==8000&&m.present_keys==15);
    m=machine_good("[drive]\nrun_current_ma=4200\nhold_current_ma=4200\nsupply_voltage_mv=50000\nfull_steps_per_rev=200\n");CHECK(m.hold_current_ma==4200&&m.supply_voltage_mv==50000);
    m=machine_good("\xef\xbb\xbf # defaults\r\n[drive] \r\n full_steps_per_rev = \"200\"\r\n");CHECK(m.present_keys==P4_MACHINE_HAS_FULL_STEPS);
    const char *invalid[]={"","#only comment","[wifi]\nmode=ap\nssid=PLACEHOLDER\n","[Drive]\n","[drive]\n[drive]\n","run_current_ma=4200\n[drive]\n",
      "[drive]\nrun_current_ma=0\n","[drive]\nrun_current_ma=4201\n","[drive]\nrun_current_ma=1000\n",/* default hold2100 is not silently clamped */
      "[drive]\nhold_current_ma=4201\n","[drive]\nsupply_voltage_mv=7999\n","[drive]\nsupply_voltage_mv=50001\n","[drive]\nfull_steps_per_rev=199\n","[drive]\nfull_steps_per_rev=201\n",
      "[drive]\nrun_current_ma=-1\n","[drive]\nrun_current_ma=+4200\n","[drive]\nrun_current_ma=4200.0\n","[drive]\nrun_current_ma=4.2e3\n","[drive]\nrun_current_ma=0x1068\n",
      "[drive]\nrun_current_ma=65536\n","[drive]\nrun_current_ma=999999999999999\n","[drive]\nrun_current_ma=4200 #comment\n","[drive]\nrun_current_ma=\n",
      "[drive]\nrun_current_ma=4200\nrun_current_ma=4200\n","[drive]\nmicrostep=64\n","[drive]\naxis_x=1\n","[drive]\npassword=SYNTHETIC_PRIVATE_VALUE\n",
      "[drive]\nrun_current_ma=SYNTHETIC_PRIVATE_VALUE\n","[drive]\nrun_current_ma=\" 4200\"\n","[drive]\r"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++)machine_bad(invalid[i],strlen(invalid[i]));
    char nul[]="[drive]\n#X\0hidden";machine_bad(nul,sizeof(nul)-1);machine_bad(NULL,0);machine_bad(NULL,10);
    char maximum[P4_SETTINGS_MAX_BYTES+1];memcpy(maximum,"[drive]\n#",9);memset(maximum+9,'x',sizeof(maximum)-9);
    PipNcDiagnostic error={0};CHECK(p4_machine_settings_parse(&m,maximum,P4_SETTINGS_MAX_BYTES,&error));machine_bad(maximum,sizeof(maximum));
    CHECK(!p4_machine_settings_valid(NULL));m=machine_good("[drive]\n");m.status=P4_SETTINGS_INVALID;CHECK(!p4_machine_settings_valid(&m));
    m=machine_good("[drive]\n");m.present_keys=16;CHECK(!p4_machine_settings_valid(&m));
    m=machine_good("[drive]\n");m.run_current_ma=4201;CHECK(!p4_machine_settings_valid(&m));
    m=machine_good("[drive]\n");m.hold_current_ma=4201;CHECK(!p4_machine_settings_valid(&m));
    m=machine_good("[drive]\n");m.supply_voltage_mv=7999;CHECK(!p4_machine_settings_valid(&m));
    m=machine_good("[drive]\n");m.full_steps_per_rev=201;CHECK(!p4_machine_settings_valid(&m));
    CHECK(!p4_machine_settings_parse(NULL,"[drive]",7,&error));CHECK(p4_machine_settings_parse(&m,"[drive]",7,NULL));
    CHECK(!p4_machine_settings_parse(&m,"bad",3,NULL));
}

static void full_machine_text(char *out,size_t capacity) {
    int used=snprintf(out,capacity,"[drive]\nrun_current_ma=4200\nhold_current_ma=2100\nsupply_voltage_mv=48000\nfull_steps_per_rev=200\n");
    for(unsigned a=0;a<3;a++){
        int n=snprintf(out+used,capacity-(size_t)used,
            "\n[axis.%c]\nmm_per_rev=10\nmax_speed=%u\nacceleration=20\ndeceleration=20\nacceleration_cap=%u\ndeceleration_cap=%u\n"
            "kv=5\nmax_error=2\ntolerance=0.01\npath_kv=%u\npath_deadband=%s\npath_tolerance=%s\nmin_mm=0\nmax_mm=%u\n"
            "home_seek_mm_s=5\nhome_release_mm_s=2\nhome_acceleration=%u\nhome_search_mm=%u\nhome_release_mm=%u\nhome_mm=%u\nhome_seek_sign=%d\nhome_debounce=5\n",
            'X'+a,a==2?30:100,a==2?125:250,a==2?125:250,a==2?5:10,a==2?"0.01":"0.001",a==2?"0.01":"0.002",
            a==0?400:a==1?650:125,a==2?125:250,a==0?410:a==1?660:135,a==2?3:6,a==0?400:a==1?0:125,a==1?-1:1);
        CHECK(n>0&&(size_t)n<capacity-(size_t)used);used+=n;
    }
}
static void replace_one(char *text,size_t capacity,const char *from,const char *to) {
    char *at=strstr(text,from);CHECK(at);size_t old=strlen(from),replacement=strlen(to),tail=strlen(at+old);
    CHECK(strlen(text)-old+replacement<capacity);memmove(at+replacement,at+old,tail+1);memcpy(at,to,replacement);
}
static void motion_settings(void) {
    char full[4097],text[4097],encoded[4097];PipNcDiagnostic error={0};full_machine_text(full,sizeof(full));
    P4MachineSettings m=machine_good(full);
    CHECK(m.motion_present==7&&m.motion_config_valid);
    for(unsigned a=0;a<3;a++){
        CHECK(m.axis[a].present_keys==P4_AXIS_REQUIRED_KEYS);CHECK(m.axis[a].counts_per_mm==1280);
        CHECK(m.axis[a].velocity_full_scale_mm_s==100.);CHECK(m.axis[a].acceleration==20.);
        CHECK(m.axis[a].min_count==0);CHECK(m.axis[a].max_count==(a==0?512000:a==1?832000:160000));
        CHECK(m.axis[a].home_count==(a==0?512000:a==1?0:160000));
    }
    CHECK(p4_machine_settings_serialize(&m,encoded,sizeof(encoded),&error));
    P4MachineSettings again=machine_good(encoded);CHECK(again.motion_config_valid);CHECK(again.axis[1].max_mm==650.);
    CHECK(!p4_machine_settings_serialize(&m,encoded,10,&error)&&!*encoded);
    CHECK(!p4_machine_settings_serialize(&m,NULL,0,&error));
    m=machine_good("[drive]\n");CHECK(!m.motion_config_valid&&!m.motion_present);
    CHECK(p4_machine_settings_serialize(&m,encoded,sizeof(encoded),&error));CHECK(!machine_good(encoded).motion_config_valid);
    strcpy(text,full);char *second=strstr(text,"[axis.Y]");CHECK(second);*second=0;m=machine_good(text);CHECK(m.motion_present==1&&!m.motion_config_valid);
    const char *keys[]={"mm_per_rev","max_speed","acceleration","deceleration","acceleration_cap","deceleration_cap","kv","max_error","tolerance","path_kv","path_deadband","path_tolerance","min_mm","max_mm","home_seek_mm_s","home_release_mm_s","home_acceleration","home_search_mm","home_release_mm","home_mm","home_seek_sign","home_debounce"};
    for(unsigned a=0;a<3;a++)for(unsigned f=0;f<22;f++){
        strcpy(text,full);char section[16],key[48];snprintf(section,sizeof(section),"[axis.%c]",'X'+a);snprintf(key,sizeof(key),"\n%s=",keys[f]);
        char *start=strstr(strstr(text,section),key);CHECK(start);char *end=strchr(start+1,'\n');CHECK(end);memmove(start,end,strlen(end)+1);machine_bad(text,strlen(text));
    }
    const char *old[]={"max_speed=100","mm_per_rev=10","mm_per_rev=10","mm_per_rev=10","acceleration=20","acceleration_cap=250","home_seek_sign=1","home_debounce=5","home_mm=400","home_release_mm_s=2","path_deadband=0.001","path_tolerance=0.002","kv=5","max_error=2"};
    const char *badvalue[]={"max_speed=101","mm_per_rev=5","mm_per_rev=10.1","mm_per_rev=1e-100","acceleration=251","acceleration_cap=251","home_seek_sign=1.0","home_debounce=true","home_mm=399","home_release_mm_s=6","path_deadband=0.003","path_tolerance=3","kv=nan","max_error=1e999"};
    for(unsigned i=0;i<sizeof(old)/sizeof(*old);i++){strcpy(text,full);replace_one(text,sizeof(text),old[i],badvalue[i]);machine_bad(text,strlen(text));}
    strcpy(text,full);replace_one(text,sizeof(text),"min_mm=0","min_mm=1e-999");machine_bad(text,strlen(text));
    strcpy(text,full);strcat(text,"\n[axis.X]\n");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"[axis.X]","[axis.x]");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"min_mm=0","min_mm=0.0001");m=machine_good(text);CHECK(m.axis[0].min_mm==.0001&&m.axis[0].min_count==1);
    strcpy(text,full);replace_one(text,sizeof(text),"max_mm=400","max_mm=400.0001");replace_one(text,sizeof(text),"home_mm=400","home_mm=400.0001");m=machine_good(text);CHECK(m.axis[0].max_count==512000&&m.axis[0].home_count==512000&&m.axis[0].home_mm==400.0001);
    m=machine_good(full);m.axis[0].counts_per_mm=1;CHECK(!p4_machine_settings_valid(&m));CHECK(!p4_machine_settings_serialize(&m,encoded,sizeof(encoded),&error));
    m=machine_good(full);m.motion_config_valid=false;CHECK(!p4_machine_settings_valid(&m));
}
static const char workspace[]="\n[workspace]\nselected_x=1\nselected_y=0\nselected_z=0\nmin_slot_x=1\nmin_slot_y=0\nmin_slot_z=0\nmax_slot_x=0\nmax_slot_y=0\nmax_slot_z=0\nlimits_enabled=1\nz_guard=1\n";
static void workspace_settings(void) {
    char full[4097],text[4097],encoded[4097];PipNcDiagnostic error={0};full_machine_text(full,sizeof(full));
    strcat(full,"\n[position.A]\nx_mm=100.0001\ny_mm=50\nz_mm=10\n");strcat(full,workspace);
    P4MachineSettings m=machine_good(full);CHECK(m.position[0].requested_mm[0]==100.0001);CHECK(m.position[0].count[0]==128000);
    CHECK(m.workspace.offset_count[0]==128000&&m.workspace.min_count[0]==128001&&m.workspace.max_count[0]==512000);
    CHECK(m.workspace.z_guard&&m.workspace.limits_enabled);
    CHECK(p4_machine_settings_serialize(&m,encoded,sizeof(encoded),&error));
    P4MachineSettings again=machine_good(encoded);CHECK(again.position[0].requested_mm[0]==m.position[0].requested_mm[0]);CHECK(again.workspace.min_count[0]==128001);
    strcpy(text,full);replace_one(text,sizeof(text),"max_slot_x=0","max_slot_x=1");machine_bad(text,strlen(text)); /* no integer fits equal off-grid target */
    replace_one(text,sizeof(text),"x_mm=100.0001","x_mm=100.00078125");m=machine_good(text);CHECK(m.workspace.min_count[0]==128001&&m.workspace.max_count[0]==128001);
    strcpy(text,full);replace_one(text,sizeof(text),"selected_x=1","selected_x=2");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"selected_x=1","selected_x=7");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"limits_enabled=1","limits_enabled=true");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"z_mm=10\n","");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"x_mm=100.0001","x_mm=-1");machine_bad(text,strlen(text));
    strcpy(text,full);replace_one(text,sizeof(text),"min_slot_z=0\n","");machine_bad(text,strlen(text));
    m=machine_good(full);m.position[0].count[0]++;CHECK(!p4_machine_settings_valid(&m));
    m=machine_good(full);m.workspace.min_count[0]--;CHECK(!p4_machine_settings_valid(&m));
    const char no_axes[]="[drive]\n[position.A]\nx_mm=1\ny_mm=2\nz_mm=3\n";
    machine_bad(no_axes,sizeof(no_axes)-1);
    strcpy(text,"[drive]\n");strcat(text,workspace);machine_bad(text,strlen(text));
}
static void example_machine(void) {
    FILE *f=fopen("src/firmware/Machine.example.ini","rb");CHECK(f);
    char text[4097],encoded[4097];PipNcDiagnostic error={0};size_t n=fread(text,1,sizeof(text),f);
    CHECK(!ferror(f)&&fclose(f)==0&&n<=4096);
    P4MachineSettings m;CHECK(p4_machine_settings_parse(&m,text,n,&error));
    CHECK(m.motion_config_valid&&m.motion_present==7&&!m.workspace.present);
    f=fopen("src/firmware/POS.example.ini","rb");CHECK(f);n=fread(text,1,sizeof(text),f);CHECK(!ferror(f)&&!fclose(f)&&n<=4096);
    CHECK(p4_pos_settings_parse(&m,&m,text,n,&error));CHECK(m.workspace.present);
    CHECK(m.axis[0].max_speed==100.&&m.axis[2].max_speed==30.);
    CHECK(p4_machine_settings_serialize(&m,encoded,sizeof(encoded),&error));
    CHECK(strlen(encoded)<=4096);
}
static void pos_split_settings(void){
    char full[4097],pos[4097],core[4097],again[4097];PipNcDiagnostic error={0};full_machine_text(full,sizeof(full));
    strcat(full,"\n[position.A]\nx_mm=100.0001\ny_mm=-0\nz_mm=10.123456789012345\n");strcat(full,workspace);
    P4MachineSettings original=machine_good(full),base,merged;bool split=true;
    CHECK(p4_machine_settings_parse_file(&base,&split,full,strlen(full),&error)&&!split);
    CHECK(p4_machine_settings_serialize_core(&original,core,sizeof(core),&error));
    CHECK(strstr(core,"[machine]\nversion=2")&&!strstr(core,"[workspace]")&&!strstr(core,"[position."));
    CHECK(p4_machine_settings_parse_file(&base,&split,core,strlen(core),&error)&&split);
    CHECK(!base.workspace.present&&!base.position[0].present);
    CHECK(p4_pos_settings_serialize(&original,pos,sizeof(pos),&error));
    CHECK(!strstr(pos,"[drive]")&&!strstr(pos,"[axis."));
    CHECK(strstr(pos,"sections=3\n"));
    CHECK(p4_pos_settings_parse(&merged,&base,pos,strlen(pos),&error));
    CHECK(!memcmp(original.position,merged.position,sizeof(original.position))&&!memcmp(&original.workspace,&merged.workspace,sizeof(original.workspace)));
    CHECK(signbit(merged.position[0].requested_mm[1]));
    CHECK(p4_pos_settings_serialize(&merged,again,sizeof(again),&error)&&!strcmp(pos,again));
    /* Alias-safe merge and calibration changes retain requested mm exactly. */
    base.axis[0].mm_per_rev=20.;CHECK(p4_machine_settings_rederive(&base,&error));
    CHECK(p4_pos_settings_parse(&base,&base,pos,strlen(pos),&error));
    CHECK(base.axis[0].counts_per_mm==640&&base.position[0].count[0]==64000&&base.workspace.min_count[0]==64001);
    CHECK(!memcmp(base.position[0].requested_mm,original.position[0].requested_mm,sizeof(base.position[0].requested_mm)));
    CHECK(p4_pos_settings_serialize(&base,again,sizeof(again),&error)&&!strcmp(pos,again));
    /* The manifest prevents a truncated formerly populated document from
     * masquerading as empty or silently dropping a complete trailing slot. */
    strcpy(again,pos);char *last=strstr(again,"\n[position.A]");CHECK(last);*last=0;
    CHECK(!p4_pos_settings_parse(&merged,&base,again,strlen(again),&error));
    const char *mask_bad[]={"[pos]\nversion=1\nsections=128\n","[pos]\nversion=1\nsections=-1\n","[pos]\nversion=1\nsections=0.0\n","[pos]\nversion=1\nsections=0\nsections=0\n","[pos]\nversion=1\nsections=2\n"};
    for(unsigned i=0;i<sizeof(mask_bad)/sizeof(*mask_bad);i++)CHECK(!p4_pos_settings_parse(&merged,&base,mask_bad[i],strlen(mask_bad[i]),&error));
    const char *bad[]={"","#empty","[pos]\n","[pos]\nversion=2\n","[pos]\nversion=1\nversion=1\n", "[pos]\nversion=1\n[pos]\nversion=1\n", "[pos]\nversion=true\n", "[workspace]\n", "[pos]\nversion=1\n[drive]\n", "[pos]\nversion=1\n[axis.X]\n", "[pos]\nversion=1\n[position.A]\nx_mm=1\ny_mm=2\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){P4MachineSettings before=base;memset(&merged,0xa5,sizeof(merged));CHECK(!p4_pos_settings_parse(&merged,&base,bad[i],strlen(bad[i]),&error));CHECK(merged.status==P4_SETTINGS_INVALID&&!merged.position[0].present);CHECK(!memcmp(&base,&before,sizeof(base)));}
    const char *bad_machine[]={"[machine]\nversion=1\n[drive]\n", "[machine]\n[drive]\n", "[machine]\nversion=2\nversion=2\n[drive]\n", "[machine]\nversion=2\n[drive]\n[workspace]\n"};
    for(unsigned i=0;i<sizeof(bad_machine)/sizeof(*bad_machine);i++){split=true;CHECK(!p4_machine_settings_parse_file(&merged,&split,bad_machine[i],strlen(bad_machine[i]),&error)&&!split);}
    base=machine_good("[drive]\n");CHECK(p4_pos_settings_serialize(&base,pos,sizeof(pos),&error));CHECK(!strcmp(pos,"[pos]\nversion=1\nsections=0\n"));
    CHECK(p4_pos_settings_parse(&merged,&base,pos,strlen(pos),&error)&&!merged.workspace.present&&!merged.position[0].present&&!merged.motion_config_valid);
    CHECK(!p4_pos_settings_parse(&merged,NULL,pos,strlen(pos),&error));
    char tiny[2];CHECK(!p4_pos_settings_serialize(&original,tiny,sizeof(tiny),&error)&&!tiny[0]);
}

static void size_and_output(void) {
    char source[P4_SETTINGS_MAX_BYTES+2];const char prefix[]="[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=PLACEHOLDER-HOST\n#";memcpy(source,prefix,sizeof(prefix)-1);memset(source+sizeof(prefix)-1,'c',P4_SETTINGS_MAX_BYTES-(sizeof(prefix)-1));
    P4Settings s;PipNcDiagnostic error={0};CHECK(p4_settings_parse(&s,source,P4_SETTINGS_MAX_BYTES,&error));CHECK(s.status==P4_SETTINGS_VALID);
    source[P4_SETTINGS_MAX_BYTES]='x';bad_bytes(source,P4_SETTINGS_MAX_BYTES+1);bad_bytes(NULL,0);bad_bytes(NULL,12);
    CHECK(!p4_settings_parse(NULL,"[wifi]\nmode=ap\nssid=PLACEHOLDER",14,&error));CHECK(error.id);
    const char valid[]="[wifi]\nmode=ap\nssid=PLACEHOLDER\n[network]\nhostname=PLACEHOLDER-HOST\n";
    CHECK(p4_settings_parse(&s,valid,sizeof(valid)-1,NULL));CHECK(!p4_settings_parse(&s,"invalid",7,NULL));
    PipNcDiagnostic dirty;memset(&dirty,0xa5,sizeof(dirty));CHECK(!p4_settings_parse(&s,"invalid",7,&dirty));CHECK(dirty.id==PIPNC_DIAG_SETTINGS_ENTRY_STRUCTURE);
    CHECK(!p4_settings_parse(&s,"invalid",7,NULL));
    /* Deterministic bounded-input fuzzing: no out-of-range read/write, and
     * all failed parses clear old data. Seed has no private information. */
    uint32_t seed=1;
    for(unsigned iteration=0;iteration<12000;iteration++){
        size_t n=iteration%sizeof(source);for(size_t j=0;j<n;j++){seed=seed*1664525U+1013904223U;source[j]=(char)(seed>>24);}
        memset(&s,0xa5,sizeof(s));bool valid=p4_settings_parse(&s,source,n,&error);
        CHECK(valid?s.status==P4_SETTINGS_VALID:s.status==P4_SETTINGS_INVALID);
        if(!valid){P4Settings empty;memset(&empty,0,sizeof(empty));empty.status=P4_SETTINGS_INVALID;CHECK(!memcmp(&s,&empty,sizeof(s)));}
    }
}
static void diagnostic_contract(void){
    PipNcDiagnostic error;P4Settings network;
    const char private_input[]="[wifi]\nmode=station\nssid=SYNTHETIC_PRIVATE_VALUE\npassword=SYNTHETIC_PRIVATE_VALUE\n[network]\nhostname=bad.hostname\n";
    memset(&error,0xa5,sizeof(error));CHECK(!p4_settings_parse(&network,private_input,sizeof(private_input)-1,&error));
    CHECK(error.id==PIPNC_DIAG_SETTINGS_HOSTNAME&&error.resource==PIPNC_RESOURCE_NETWORK&&error.line==6);
    CHECK(!(error.fields&(PIPNC_DIAG_HAS_TOKEN|PIPNC_DIAG_HAS_CONTEXT)));
    const char secret[]="SYNTHETIC_PRIVATE_VALUE";for(size_t n=0;n+sizeof(secret)-1<=sizeof(error);n++)CHECK(memcmp((const unsigned char*)&error+n,secret,sizeof(secret)-1));
    char full[4097];full_machine_text(full,sizeof(full));P4MachineSettings machine=machine_good(full),before=machine;
    machine.axis[1].max_speed=101.;before=machine;CHECK(!p4_machine_settings_rederive(&machine,&error));
    CHECK(!memcmp(&machine,&before,sizeof(machine))&&error.id==PIPNC_DIAG_SETTINGS_MOTION_VALUES);
    CHECK(error.resource==PIPNC_RESOURCE_MACHINE&&error.axis==1&&(error.fields&PIPNC_DIAG_HAS_AXIS)&&!strcmp(error.token,"max_speed"));
    CHECK(error.payload==PIPNC_PAYLOAD_RANGE&&error.data.range.actual==101.&&error.data.range.minimum==.1&&error.data.range.maximum==100.);
    machine=machine_good(full);machine.axis[0].kv=0;CHECK(!p4_machine_settings_rederive(&machine,&error));
    CHECK(!strcmp(error.token,"kv")&&(error.fields&PIPNC_DIAG_MINIMUM_EXCLUSIVE)&&error.data.range.actual==0.);
    machine=machine_good(full);machine.axis[2].acceleration=NAN;CHECK(!p4_machine_settings_rederive(&machine,&error));
    CHECK(error.id==PIPNC_DIAG_SETTINGS_AXIS_NOT_FINITE&&error.axis==2&&!strcmp(error.token,"acceleration")&&isnan(error.data.range.actual));
    CHECK(!(error.fields&(PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM)));
    CHECK(!p4_pos_settings_parse(&machine,NULL,"",0,&error)&&error.id==PIPNC_DIAG_SETTINGS_POS_MACHINE_REQUIRED&&error.resource==PIPNC_RESOURCE_POS);
    CHECK(!p4_machine_settings_parse(&machine,"[drive]\n[axis.Y]\nmax_speed=oops\n",strlen("[drive]\n[axis.Y]\nmax_speed=oops\n"),&error));
    CHECK(error.id==PIPNC_DIAG_SETTINGS_AXIS_DECIMAL&&error.axis==1&&error.line==3&&!strcmp(error.token,"max_speed"));
}
int main(void){basics();lengths();rejection();hostnames();machine_settings();motion_settings();workspace_settings();example_machine();pos_split_settings();size_and_output();diagnostic_contract();printf("settings parser: %u checks passed (only synthetic placeholders)\n",checks);return 0;}
