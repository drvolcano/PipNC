#include "p4_settings.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stddef.h>
#include <errno.h>

static bool settings_error(P4Settings *out,PipNcDiagnostic *error,unsigned line,uint32_t id) {
    if(out){memset(out,0,sizeof(*out));out->status=P4_SETTINGS_INVALID;}
    if(error&&!error->id){*error=pipnc_diagnostic(id);pipnc_diagnostic_resource(error,PIPNC_RESOURCE_NETWORK);pipnc_diagnostic_line(error,line);}
    return false;
}
static bool space(unsigned char c) {return c==' '||c=='\t';}
static bool text_equal(const unsigned char *start,const unsigned char *end,const char *text) {
    return (size_t)(end-start)==strlen(text)&&!memcmp(start,text,(size_t)(end-start));
}
static bool valid_utf8(const unsigned char *data,size_t length,unsigned *error_line) {
    unsigned line=1;
    for(size_t i=0;i<length;){
        unsigned char first=data[i++];uint32_t code;unsigned following;
        if(first<0x80){
            if(first=='\n')line++;
            if((first<0x20&&first!='\n'&&first!='\r'&&first!='\t')||first==0x7f){*error_line=line;return false;}
            continue;
        }
        if(first>=0xc2&&first<=0xdf){code=first&0x1fU;following=1;}
        else if(first>=0xe0&&first<=0xef){code=first&0x0fU;following=2;}
        else if(first>=0xf0&&first<=0xf4){code=first&0x07U;following=3;}
        else {*error_line=line;return false;}
        if(length-i<following){*error_line=line;return false;}
        for(unsigned j=0;j<following;j++){
            unsigned char c=data[i++];if((c&0xc0U)!=0x80U){*error_line=line;return false;}
            code=(code<<6)|(c&0x3fU);
        }
        if((following==1&&code<0x80)||(following==2&&code<0x800)||(following==3&&code<0x10000)||
           code>0x10ffff||(code>=0xd800&&code<=0xdfff)||
           (code>=0x80&&code<=0x9f)||code==0x2028||code==0x2029||code==0xfeff||
           (code>=0x200b&&code<=0x200f)||(code>=0x202a&&code<=0x202e)||(code>=0x2060&&code<=0x206f)){
            *error_line=line;return false;
        }
    }
    return true;
}
static bool parse_value(const unsigned char *start,const unsigned char *end,char *out,size_t capacity) {
    size_t used=0;bool quoted=start<end&&*start=='"';
    if(quoted){
        start++;bool closed=false;
        while(start<end){
            unsigned char c=*start++;
            if(c=='"'){
                if(start==end){closed=true;break;}
                if(*start!='"')return false;
                start++;
            }
            if(c<0x20||c==0x7f||used+1>=capacity)return false;
            out[used++]=(char)c;
        }
        if(!closed)return false;
    } else {
        for(;start<end;start++){
            unsigned char c=*start;
            if(c<0x20||c==0x7f||c=='"'||used+1>=capacity)return false;
            out[used++]=(char)c;
        }
    }
    out[used]=0;return true;
}
static bool hex(const char *value,size_t length,bool lowercase_only) {
    for(size_t i=0;i<length;i++){
        unsigned char c=(unsigned char)value[i];
        if((c>='0'&&c<='9')||(c>='a'&&c<='f')||(!lowercase_only&&c>='A'&&c<='F'))continue;
        return false;
    }
    return true;
}
bool p4_settings_parse(P4Settings *out,const void *input,size_t length,PipNcDiagnostic *error) {
    pipnc_diagnostic_clear(error);
    if(!out)return settings_error(NULL,error,0,PIPNC_DIAG_SETTINGS_OUTPUT_MISSING);
    memset(out,0,sizeof(*out));out->status=P4_SETTINGS_INVALID;
    if(length>P4_SETTINGS_MAX_BYTES)return settings_error(out,error,0,PIPNC_DIAG_SETTINGS_INPUT_TOO_LARGE);
    if(!input||!length)return settings_error(out,error,0,PIPNC_DIAG_SETTINGS_INPUT_EMPTY);
    const unsigned char *data=input;size_t offset=0;
    if(length>=3&&data[0]==0xef&&data[1]==0xbb&&data[2]==0xbf)offset=3;
    unsigned bad_line=0;
    if(!valid_utf8(data+offset,length-offset,&bad_line))return settings_error(out,error,bad_line,PIPNC_DIAG_SETTINGS_UTF8_INVALID);
    P4Settings next={0};unsigned line=1,section=0,sections=0;
    while(offset<length){
        size_t end_offset=offset;while(end_offset<length&&data[end_offset]!='\n')end_offset++;
        const unsigned char *start=data+offset,*end=data+end_offset;
        if(end>start&&end[-1]=='\r'){
            if(end_offset==length)return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_LINE_ENDING_REQUIRED);
            end--;
        }
        if(memchr(start,'\r',(size_t)(end-start)))return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_LINE_ENDING_INVALID);
        while(start<end&&space(*start))start++;
        while(end>start&&space(end[-1]))end--;
        if(start<end&&*start!='#'&&*start!=';'){
            if(*start=='['){
                unsigned found=text_equal(start,end,"[wifi]")?1U:text_equal(start,end,"[web]")?2U:text_equal(start,end,"[network]")?4U:0U;
                if(!found)return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_SECTION_UNKNOWN);
                if(sections&found)return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_SECTION_DUPLICATE);
                sections|=found;section=found;
            } else {
                const unsigned char *equal=memchr(start,'=',(size_t)(end-start));
                if(!section||!equal)return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_ENTRY_STRUCTURE);
                const unsigned char *key_end=equal;while(key_end>start&&space(key_end[-1]))key_end--;
                uint32_t key=0;char *target=NULL;size_t capacity=0;
                char mode[8]={0};
                if(section==1&&text_equal(start,key_end,"mode")){key=P4_SETTINGS_HAS_MODE;target=mode;capacity=sizeof(mode);}
                else if(section==1&&text_equal(start,key_end,"ssid")){key=P4_SETTINGS_HAS_SSID;target=next.ssid;capacity=sizeof(next.ssid);}
                else if(section==1&&text_equal(start,key_end,"password")){key=P4_SETTINGS_HAS_PASSWORD;target=next.password;capacity=sizeof(next.password);}
                else if(section==2&&text_equal(start,key_end,"admin_key")){key=P4_SETTINGS_HAS_ADMIN_KEY;target=next.admin_key;capacity=sizeof(next.admin_key);}
                else if(section==4&&text_equal(start,key_end,"hostname")){key=P4_SETTINGS_HAS_HOSTNAME;target=next.hostname;capacity=sizeof(next.hostname);}
                else return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_KEY_UNKNOWN);
                if(next.present_keys&key)return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_KEY_DUPLICATE);
                const unsigned char *value=equal+1;while(value<end&&space(*value))value++;
                if(!parse_value(value,end,target,capacity))return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_VALUE_ENCODING);
                if(key==P4_SETTINGS_HAS_MODE){
                    if(!strcmp(mode,"station"))next.mode=P4_SETTINGS_STATION;
                    else if(!strcmp(mode,"ap"))next.mode=P4_SETTINGS_AP;
                    else return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_WIFI_MODE);
                } else if(key==P4_SETTINGS_HAS_PASSWORD){
                    size_t n=strlen(target);
                    if(n&&!(n>=8&&n<=63)&&!(n==64&&hex(target,n,false)))return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_WIFI_PASSWORD);
                } else if(key==P4_SETTINGS_HAS_ADMIN_KEY){
                    size_t n=strlen(target);
                    if(n&&!(n==48&&hex(target,n,true)))return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_ADMIN_KEY);
                } else if(key==P4_SETTINGS_HAS_HOSTNAME){
                    size_t n=strlen(target);bool valid=n>0&&target[0]!='-'&&target[n-1]!='-';
                    for(size_t i=0;i<n;i++){
                        unsigned char c=(unsigned char)target[i];
                        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'))valid=false;
                    }
                    if(!valid)return settings_error(out,error,line,PIPNC_DIAG_SETTINGS_HOSTNAME);
                }
                next.present_keys|=key;
            }
        }
        offset=end_offset<length?end_offset+1:end_offset;line++;
    }
    if(!(next.present_keys&P4_SETTINGS_HAS_MODE))return settings_error(out,error,0,PIPNC_DIAG_SETTINGS_WIFI_MODE_MISSING);
    if(!next.ssid[0])return settings_error(out,error,0,PIPNC_DIAG_SETTINGS_SSID_MISSING);
    if(!(next.present_keys&P4_SETTINGS_HAS_HOSTNAME))return settings_error(out,error,0,PIPNC_DIAG_SETTINGS_HOSTNAME_MISSING);
    next.status=P4_SETTINGS_VALID;*out=next;pipnc_diagnostic_clear(error);return true;
}

static bool machine_error(P4MachineSettings *out,PipNcDiagnostic *error,unsigned line,uint32_t id) {
    if(out){memset(out,0,sizeof(*out));out->status=P4_SETTINGS_INVALID;}
    if(error&&!error->id){error->id=id;if(!(error->fields&PIPNC_DIAG_HAS_RESOURCE))pipnc_diagnostic_resource(error,PIPNC_RESOURCE_MACHINE);pipnc_diagnostic_line(error,line);}
    return false;
}

static void machine_location(PipNcDiagnostic *error,int axis,int slot,const char *token){
    if(!error||error->id)return;
    error->fields&=~(PIPNC_DIAG_HAS_AXIS|PIPNC_DIAG_HAS_SLOT|PIPNC_DIAG_HAS_TOKEN);
    error->axis=0;error->slot=0;error->token[0]=0;
    if(axis>=0)pipnc_diagnostic_axis(error,(unsigned)axis);
    if(slot>=0){error->slot=(int8_t)slot;error->fields|=PIPNC_DIAG_HAS_SLOT;}
    if(token)pipnc_diagnostic_token(error,token);
}
static bool machine_range(PipNcDiagnostic *error,uint32_t id,unsigned axis,const char *field,double actual,double minimum,double maximum){
    machine_location(error,(int)axis,-1,field);
    bool first=error&&!error->id;machine_error(NULL,error,0,id);
    if(first){error->payload=PIPNC_PAYLOAD_RANGE;error->fields|=PIPNC_DIAG_HAS_ACTUAL|PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM;error->data.range.actual=actual;error->data.range.minimum=minimum;error->data.range.maximum=maximum;}
    return false;
}

static bool decimal_u16(const char *text,uint16_t *out) {
    if(!*text)return false;
    uint32_t v=0;
    for(const unsigned char *p=(const unsigned char*)text;*p;p++){
        if(*p<'0'||*p>'9')return false;
        unsigned d=*p-'0';if(v>(UINT16_MAX-d)/10U)return false;v=v*10U+d;
    }
    *out=(uint16_t)v;return true;
}
static bool decimal_double(const char *text,double *out) {
    const char *p=text;if(*p=='+'||*p=='-')p++;
    unsigned n=0;while(*p>='0'&&*p<='9'){p++;n++;}
    if(*p=='.'){p++;while(*p>='0'&&*p<='9'){p++;n++;}}
    if(!n)return false;
    if(*p=='e'||*p=='E'){p++;if(*p=='+'||*p=='-')p++;n=0;while(*p>='0'&&*p<='9'){p++;n++;}if(!n)return false;}
    if(*p)return false;
    char *end;errno=0;double value=strtod(text,&end);
    if(*end||errno==ERANGE||!isfinite(value))return false;
    *out=value;return true;
}
typedef struct {const char *name;size_t offset;unsigned kind;} AxisField;
#define AF(n) {#n,offsetof(P4AxisSettings,n),0}
static const AxisField axis_fields[]={
    AF(mm_per_rev),AF(max_speed),AF(acceleration),AF(deceleration),AF(acceleration_cap),AF(deceleration_cap),
    AF(kv),AF(max_error),AF(tolerance),AF(path_kv),AF(path_deadband),AF(path_tolerance),AF(min_mm),AF(max_mm),
    AF(home_seek_mm_s),AF(home_release_mm_s),AF(home_acceleration),AF(home_search_mm),AF(home_release_mm),AF(home_mm),
    {"home_seek_sign",offsetof(P4AxisSettings,home_seek_sign),1},{"home_debounce",offsetof(P4AxisSettings,home_debounce),2}
};
#undef AF
bool p4_machine_settings_core_equal(const P4MachineSettings *a,const P4MachineSettings *b){
    if(!p4_machine_settings_valid(a)||!p4_machine_settings_valid(b)||
       a->motion_present!=b->motion_present||a->run_current_ma!=b->run_current_ma||
       a->hold_current_ma!=b->hold_current_ma||a->supply_voltage_mv!=b->supply_voltage_mv||
       a->full_steps_per_rev!=b->full_steps_per_rev)return false;
    for(unsigned axis=0;axis<3;axis++){
        if(!(a->motion_present&(1U<<axis)))continue;
        const P4AxisSettings *x=&a->axis[axis],*y=&b->axis[axis];
        if(x->home_seek_sign!=y->home_seek_sign||x->home_debounce!=y->home_debounce)return false;
        for(unsigned i=0;i<20;i++){
            size_t offset=axis_fields[i].offset;
            if(memcmp((const char*)x+offset,(const char*)y+offset,sizeof(double)))return false;
        }
    }
    return true;
}
static const char *const workspace_keys[]={"selected_x","selected_y","selected_z","min_slot_x","min_slot_y","min_slot_z",
    "max_slot_x","max_slot_y","max_slot_z","limits_enabled","z_guard"};
static bool quantize(double mm,uint32_t scale,int direction,int64_t *out) {
    double v=mm*(double)scale;
    /* The current shared C kernels convert counts to doubles. Keep every
     * canonical integer exact there and reject overflow rather than cast UB. */
    if(!isfinite(v)||fabs(v)>=0x1p52)return false;
    v=direction>0?ceil(v):direction<0?floor(v):round(v);*out=(int64_t)v;return true;
}
static bool normalize_machine(P4MachineSettings *s,PipNcDiagnostic *error) {
#define INVALID(msg) return machine_error(NULL,error,0,msg)
    machine_location(error,-1,-1,NULL);
    if(!s||s->status!=P4_SETTINGS_VALID||(s->present_keys&~UINT32_C(15))||
       s->run_current_ma<1||s->run_current_ma>4200||s->hold_current_ma>s->run_current_ma||
       s->supply_voltage_mv<8000||s->supply_voltage_mv>50000||s->full_steps_per_rev!=200||s->motion_present>7)INVALID(PIPNC_DIAG_SETTINGS_DRIVE_VALUES);
    s->motion_config_valid=false;
    for(unsigned i=0;i<3;i++){
        P4AxisSettings *a=&s->axis[i];machine_location(error,(int)i,-1,NULL);
        if(!(s->motion_present&(1U<<i))){
            P4AxisSettings zero={0};if(memcmp(a,&zero,sizeof(zero)))INVALID(PIPNC_DIAG_SETTINGS_AXIS_WITHOUT_SECTION);continue;
        }
        if(a->present_keys!=P4_AXIS_REQUIRED_KEYS)INVALID(PIPNC_DIAG_SETTINGS_AXIS_INCOMPLETE);
        for(unsigned j=0;j<20;j++){double v;memcpy(&v,(unsigned char*)a+axis_fields[j].offset,sizeof(v));if(!isfinite(v)){machine_range(error,PIPNC_DIAG_SETTINGS_AXIS_NOT_FINITE,i,axis_fields[j].name,v,0,0);if(error)error->fields&=~(PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM);return false;}}
        const double cap=i==2?125.:250.;
        if(a->mm_per_rev<=0.||a->mm_per_rev>1000.){machine_range(error,PIPNC_DIAG_SETTINGS_CALIBRATION,i,"mm_per_rev",a->mm_per_rev,0,1000);if(error)error->fields|=PIPNC_DIAG_MINIMUM_EXCLUSIVE;return false;}
        const double counts=12800./a->mm_per_rev;
        if(!isfinite(counts)||counts<1.||counts>UINT32_MAX||floor(counts)!=counts)return machine_range(error,PIPNC_DIAG_SETTINGS_COUNTS_NOT_INTEGRAL,i,"counts_per_mm",counts,1,UINT32_MAX);
        a->counts_per_mm=(uint32_t)counts;a->velocity_full_scale_mm_s=a->mm_per_rev*10.;
        if(a->max_speed<.1||a->max_speed>100.||a->max_speed>a->velocity_full_scale_mm_s||
           a->acceleration_cap<1.||a->acceleration_cap>cap||a->deceleration_cap<1.||a->deceleration_cap>cap||
           a->acceleration<1.||a->acceleration>a->acceleration_cap||a->deceleration<1.||a->deceleration>a->deceleration_cap||
           a->kv<=0.||a->kv>100.||a->path_kv<=0.||a->path_kv>100.||a->max_error<=0.||a->max_error>100.||
           a->tolerance<=0.||a->tolerance>a->max_error||a->path_deadband<0.||a->path_tolerance<=0.||
           a->path_deadband>a->path_tolerance||a->path_tolerance>a->max_error){
#define MOTION_RANGE(field,low,high,open) do{double value=a->field;if((open)?(value<=(low)||value>(high)):(value<(low)||value>(high))){machine_range(error,PIPNC_DIAG_SETTINGS_MOTION_VALUES,i,#field,value,low,high);if((open)&&error)error->fields|=PIPNC_DIAG_MINIMUM_EXCLUSIVE;return false;}}while(0)
        MOTION_RANGE(max_speed,.1,fmin(100.,a->velocity_full_scale_mm_s),false);
        MOTION_RANGE(acceleration_cap,1.,cap,false);MOTION_RANGE(deceleration_cap,1.,cap,false);
        MOTION_RANGE(acceleration,1.,a->acceleration_cap,false);MOTION_RANGE(deceleration,1.,a->deceleration_cap,false);
        MOTION_RANGE(kv,0.,100.,true);MOTION_RANGE(path_kv,0.,100.,true);MOTION_RANGE(max_error,0.,100.,true);
        MOTION_RANGE(tolerance,0.,a->max_error,true);MOTION_RANGE(path_deadband,0.,a->path_tolerance,false);
        MOTION_RANGE(path_tolerance,0.,a->max_error,true);
#undef MOTION_RANGE
            INVALID(PIPNC_DIAG_SETTINGS_MOTION_VALUES);
        }

        if(a->min_mm>=a->max_mm||a->max_mm-a->min_mm>2000.||
           (a->home_seek_sign!=1&&a->home_seek_sign!=-1)||a->home_debounce<1||a->home_debounce>100||
           a->home_seek_mm_s<=0.||a->home_seek_mm_s>a->max_speed||a->home_release_mm_s<=0.||a->home_release_mm_s>a->home_seek_mm_s||
           a->home_acceleration<1.||a->home_acceleration>a->acceleration_cap||a->home_acceleration>a->deceleration_cap||
           a->home_search_mm<=0.||a->home_search_mm>2000.||a->home_release_mm<=0.||a->home_release_mm>100.||
           a->home_mm!=(a->home_seek_sign>0?a->max_mm:a->min_mm))INVALID(PIPNC_DIAG_SETTINGS_HOME_OR_BOX);
        if(!quantize(a->min_mm,a->counts_per_mm,1,&a->min_count)||!quantize(a->max_mm,a->counts_per_mm,-1,&a->max_count)||a->min_count>=a->max_count)INVALID(PIPNC_DIAG_SETTINGS_BOX_COUNTS);
        a->home_count=a->home_seek_sign>0?a->max_count:a->min_count;
    }
    s->motion_config_valid=s->motion_present==7;
    bool positions=false;
    for(unsigned p=0;p<6;p++){
        P4PositionSettings *slot=&s->position[p];machine_location(error,-1,(int)p,NULL);
        if(!slot->present){P4PositionSettings zero={0};if(memcmp(slot,&zero,sizeof(zero)))INVALID(PIPNC_DIAG_SETTINGS_POSITION_WITHOUT_SECTION);continue;}
        positions=true;
        if(!s->motion_config_valid||slot->present_keys!=7)INVALID(PIPNC_DIAG_SETTINGS_POSITION_INCOMPLETE);
        for(unsigned a=0;a<3;a++){
            const P4AxisSettings *cfg=&s->axis[a];double v=slot->requested_mm[a];machine_location(error,(int)a,(int)p,NULL);
            if(!isfinite(v)||v<cfg->min_mm||v>cfg->max_mm||!quantize(v,cfg->counts_per_mm,0,&slot->count[a])||
               slot->count[a]<cfg->min_count||slot->count[a]>cfg->max_count)INVALID(PIPNC_DIAG_SETTINGS_POSITION_RANGE);
        }
    }
    P4WorkspaceSettings *w=&s->workspace;machine_location(error,-1,-1,NULL);
    if(!w->present){P4WorkspaceSettings zero={0};if(memcmp(w,&zero,sizeof(zero)))INVALID(PIPNC_DIAG_SETTINGS_WORKSPACE_WITHOUT_SECTION);}
    if(w->present){
        if(!s->motion_config_valid||w->present_keys!=2047)INVALID(PIPNC_DIAG_SETTINGS_WORKSPACE_INCOMPLETE);
        for(unsigned a=0;a<3;a++){
            machine_location(error,(int)a,-1,NULL);unsigned ids[3]={w->selected[a],w->min_slot[a],w->max_slot[a]};
            for(unsigned j=0;j<3;j++)if(ids[j]>6||(ids[j]&&!s->position[ids[j]-1].present))INVALID(PIPNC_DIAG_SETTINGS_WORKSPACE_SLOT_MISSING);
            const P4AxisSettings *cfg=&s->axis[a];
            w->offset_count[a]=ids[0]?s->position[ids[0]-1].count[a]:0;
            double lo=ids[1]?s->position[ids[1]-1].requested_mm[a]:cfg->min_mm;
            double hi=ids[2]?s->position[ids[2]-1].requested_mm[a]:cfg->max_mm;
            if(lo>hi||!quantize(lo,cfg->counts_per_mm,1,&w->min_count[a])||!quantize(hi,cfg->counts_per_mm,-1,&w->max_count[a])||w->min_count[a]>w->max_count[a])INVALID(PIPNC_DIAG_SETTINGS_WORKSPACE_RANGE);
        }
    }
    (void)positions;return true;
#undef INVALID
}
bool p4_machine_settings_valid(const P4MachineSettings *s) {
    if(!s)return false;
    P4MachineSettings copy=*s;
    if(!normalize_machine(&copy,NULL)||copy.motion_config_valid!=s->motion_config_valid)return false;
    for(unsigned i=0;i<3;i++){
        const P4AxisSettings *a=&s->axis[i],*b=&copy.axis[i];
        if(a->counts_per_mm!=b->counts_per_mm||a->min_count!=b->min_count||a->max_count!=b->max_count||a->home_count!=b->home_count||a->velocity_full_scale_mm_s!=b->velocity_full_scale_mm_s)return false;
    }
    for(unsigned p=0;p<6;p++)for(unsigned a=0;a<3;a++)if(s->position[p].count[a]!=copy.position[p].count[a])return false;
    for(unsigned a=0;a<3;a++)if(s->workspace.offset_count[a]!=copy.workspace.offset_count[a]||s->workspace.min_count[a]!=copy.workspace.min_count[a]||s->workspace.max_count[a]!=copy.workspace.max_count[a])return false;
    return true;
}
bool p4_machine_settings_rederive(P4MachineSettings *s,PipNcDiagnostic *error) {
    pipnc_diagnostic_clear(error);
    if(!s)return machine_error(NULL,error,0,PIPNC_DIAG_SETTINGS_OUTPUT_MISSING);
    P4MachineSettings copy=*s;
    if(!normalize_machine(&copy,error))return false;
    *s=copy;pipnc_diagnostic_clear(error);return true;
}
static bool parse_machine(P4MachineSettings *out,const P4MachineSettings *base,const void *input,size_t length,bool *split,PipNcDiagnostic *error) {
    const bool pos=base!=NULL;
    if(split)*split=false;
    pipnc_diagnostic_clear(error);pipnc_diagnostic_resource(error,pos?PIPNC_RESOURCE_POS:PIPNC_RESOURCE_MACHINE);
    if(!out)return machine_error(NULL,error,0,PIPNC_DIAG_SETTINGS_OUTPUT_MISSING);
    memset(out,0,sizeof(*out));out->status=P4_SETTINGS_INVALID;
    if(length>P4_SETTINGS_MAX_BYTES)return machine_error(out,error,0,PIPNC_DIAG_SETTINGS_INPUT_TOO_LARGE);
    if(!input||!length)return machine_error(out,error,0,PIPNC_DIAG_SETTINGS_INPUT_EMPTY);
    const unsigned char *data=input;size_t offset=0;
    if(length>=3&&data[0]==0xef&&data[1]==0xbb&&data[2]==0xbf)offset=3;
    unsigned bad_line=0;if(!valid_utf8(data+offset,length-offset,&bad_line))return machine_error(out,error,bad_line,PIPNC_DIAG_SETTINGS_UTF8_INVALID);
    P4MachineSettings next={.status=P4_SETTINGS_VALID,.run_current_ma=4200,.hold_current_ma=2100,.supply_voltage_mv=48000,.full_steps_per_rev=200};
    if(pos){
        if(!p4_machine_settings_valid(base))return machine_error(out,error,0,PIPNC_DIAG_SETTINGS_POS_MACHINE_REQUIRED);
        next=*base;memset(next.position,0,sizeof(next.position));memset(&next.workspace,0,sizeof(next.workspace));
    }
    unsigned section=0,seen=0,line=1,declared_sections=0;bool version=false,sections=false;
    while(offset<length){
        machine_location(error,-1,-1,NULL);
        size_t stop=offset;while(stop<length&&data[stop]!='\n')stop++;
        const unsigned char *start=data+offset,*end=data+stop;
        if(end>start&&end[-1]=='\r'){if(stop==length)return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_LINE_ENDING_REQUIRED);end--;}
        if(memchr(start,'\r',(size_t)(end-start)))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_LINE_ENDING_INVALID);
        while(start<end&&space(*start))start++;
        while(end>start&&space(end[-1]))end--;
        if(start<end&&*start!='#'&&*start!=';'){
            if(*start=='['){
                unsigned found=text_equal(start,end,"[drive]")?1U:0U;
                for(unsigned a=0;a<3;a++){char name[16];snprintf(name,sizeof(name),"[axis.%c]",'X'+a);if(text_equal(start,end,name))found=2+a;}
                if(text_equal(start,end,"[workspace]"))found=5;
                for(unsigned p=0;p<6;p++){char name[20];snprintf(name,sizeof(name),"[position.%c]",'A'+p);if(text_equal(start,end,name))found=6+p;}
                if(text_equal(start,end,pos?"[pos]":"[machine]"))found=12;
                if(!found||(pos&&found<5)||(seen&(1U<<found)))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_SECTION_UNKNOWN_OR_DUPLICATE);
                section=found;seen|=1U<<found;
                if(found>=2&&found<=4)next.motion_present|=(uint8_t)(1U<<(found-2));
                if(found==5)next.workspace.present=true;
                if(found>=6&&found<=11)next.position[found-6].present=true;
            }else{
                const unsigned char *equal=memchr(start,'=',(size_t)(end-start));if(!section||!equal)return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_ENTRY_STRUCTURE);
                const unsigned char *key_end=equal;while(key_end>start&&space(key_end[-1]))key_end--;
                const unsigned char *value=equal+1;while(value<end&&space(*value))value++;
                char field_token[97];size_t token_length=(size_t)(key_end-start);if(token_length>=sizeof(field_token))token_length=sizeof(field_token)-1;memcpy(field_token,start,token_length);field_token[token_length]=0;
                machine_location(error,section>=2&&section<=4?(int)section-2:-1,section>=6&&section<=11?(int)section-6:-1,field_token);
                char number[96];if(!parse_value(value,end,number,sizeof(number)))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_NUMBER_SYNTAX);
                unsigned field=0;bool found=false;
                if(section==12){
                    if(text_equal(start,key_end,"version")){
                        if(version||strcmp(number,pos?"1":"2"))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_FILE_VERSION);
                        version=true;
                    }else if(pos&&text_equal(start,key_end,"sections")){
                        uint16_t value;if(sections||!decimal_u16(number,&value)||value>127)return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_POS_SECTIONS);
                        declared_sections=value;sections=true;
                    }else return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_FORMAT_KEY);
                }else if(section==1){
                    static const char *const names[]={"run_current_ma","hold_current_ma","supply_voltage_mv","full_steps_per_rev"};
                    for(field=0;field<4;field++)if(text_equal(start,key_end,names[field])){found=true;break;}
                    uint16_t v;if(!found||(next.present_keys&(1U<<field))||!decimal_u16(number,&v))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_DRIVE_ENTRY);
                    uint16_t *targets[]={&next.run_current_ma,&next.hold_current_ma,&next.supply_voltage_mv,&next.full_steps_per_rev};*targets[field]=v;next.present_keys|=1U<<field;
                }else if(section<=4){
                    P4AxisSettings *a=&next.axis[section-2];
                    for(field=0;field<22;field++)if(text_equal(start,key_end,axis_fields[field].name)){found=true;break;}
                    if(!found||(a->present_keys&(1U<<field)))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_AXIS_ENTRY);
                    const AxisField *f=&axis_fields[field];
                    if(f->kind==0){double v;if(!decimal_double(number,&v))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_AXIS_DECIMAL);memcpy((unsigned char*)a+f->offset,&v,sizeof(v));}
                    else if(f->kind==1){if(strcmp(number,"1")&&strcmp(number,"-1"))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_HOME_SIGN);a->home_seek_sign=number[0]=='-'?-1:1;}
                    else {uint16_t v;if(!decimal_u16(number,&v))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_HOME_DEBOUNCE);a->home_debounce=v;}
                    a->present_keys|=1U<<field;
                }else if(section==5){
                    P4WorkspaceSettings *w=&next.workspace;for(field=0;field<11;field++)if(text_equal(start,key_end,workspace_keys[field])){found=true;break;}
                    uint16_t v;if(!found||(w->present_keys&(1U<<field))||!decimal_u16(number,&v)||v>(field<9?6:1))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_WORKSPACE_ENTRY);
                    if(field<3)w->selected[field]=(uint8_t)v;else if(field<6)w->min_slot[field-3]=(uint8_t)v;else if(field<9)w->max_slot[field-6]=(uint8_t)v;else if(field==9)w->limits_enabled=v;else w->z_guard=v;
                    w->present_keys|=1U<<field;
                }else{
                    P4PositionSettings *p=&next.position[section-6];static const char *const names[]={"x_mm","y_mm","z_mm"};
                    for(field=0;field<3;field++)if(text_equal(start,key_end,names[field])){found=true;break;}
                    double v;if(!found||(p->present_keys&(1U<<field))||!decimal_double(number,&v))return machine_error(out,error,line,PIPNC_DIAG_SETTINGS_POSITION_ENTRY);
                    p->requested_mm[field]=v;p->present_keys|=1U<<field;
                }
            }
        }
        offset=stop<length?stop+1:stop;line++;
    }
    if(pos?(!(seen&(1U<<12))||!version||!sections):(!(seen&(1U<<1))))return machine_error(out,error,0,pos?PIPNC_DIAG_SETTINGS_POS_HEADER:PIPNC_DIAG_SETTINGS_DRIVE_SECTION_MISSING);
    if(pos&&((seen>>5)&127U)!=declared_sections)return machine_error(out,error,0,PIPNC_DIAG_SETTINGS_POS_MASK_MISMATCH);
    if(!pos&&(seen&(1U<<12))&&(!version||(split&&(seen&UINT32_C(0xfe0)))))return machine_error(out,error,0,PIPNC_DIAG_SETTINGS_SPLIT_WITH_POS);
    if(!normalize_machine(&next,error)){memset(out,0,sizeof(*out));out->status=P4_SETTINGS_INVALID;return false;}
    *out=next;if(split)*split=!pos&&version;pipnc_diagnostic_clear(error);return true;
}
bool p4_machine_settings_parse(P4MachineSettings *out,const void *input,size_t length,PipNcDiagnostic *error){
    return parse_machine(out,NULL,input,length,NULL,error);
}
bool p4_machine_settings_parse_file(P4MachineSettings *out,bool *split,const void *input,size_t length,PipNcDiagnostic *error){
    bool header=false;return parse_machine(out,NULL,input,length,split?split:&header,error);
}
bool p4_pos_settings_parse(P4MachineSettings *out,const P4MachineSettings *base,const void *input,size_t length,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!base){machine_error(out,error,0,PIPNC_DIAG_SETTINGS_POS_MACHINE_REQUIRED);pipnc_diagnostic_resource(error,PIPNC_RESOURCE_POS);return false;}
    /* out may alias base; the shared parser clears its output first. */
    P4MachineSettings copy=*base;bool ok=parse_machine(out,&copy,input,length,NULL,error);
    if(!ok&&error)pipnc_diagnostic_resource(error,PIPNC_RESOURCE_POS);
    return ok;
}
static bool append_ini(char *out,size_t capacity,size_t *used,const char *format,...) {
    if(*used>=capacity)return false;
    va_list ap;va_start(ap,format);int n=vsnprintf(out+*used,capacity-*used,format,ap);va_end(ap);
    if(n<0||(size_t)n>=capacity-*used)return false;
    *used+=(size_t)n;return *used<=P4_SETTINGS_MAX_BYTES;
}
static bool serialize_machine(const P4MachineSettings *s,char *out,size_t capacity,unsigned mode,PipNcDiagnostic *error) {
    pipnc_diagnostic_clear(error);pipnc_diagnostic_resource(error,mode==2?PIPNC_RESOURCE_POS:PIPNC_RESOURCE_MACHINE);
    if(out&&capacity)*out=0;
    if(!out||!capacity||!p4_machine_settings_valid(s))return machine_error(NULL,error,0,PIPNC_DIAG_SETTINGS_SERIALIZE_INVALID);
    size_t used=0;bool ok=true;
    if(mode)ok=append_ini(out,capacity,&used,mode==1?"[machine]\nversion=2\n\n":"[pos]\nversion=1\n");
    if(mode==2&&ok){unsigned mask=s->workspace.present?1U:0U;for(unsigned p=0;p<6;p++)if(s->position[p].present)mask|=2U<<p;ok=append_ini(out,capacity,&used,"sections=%u\n",mask);}
    if(mode!=2&&ok)ok=append_ini(out,capacity,&used,"[drive]\nrun_current_ma=%u\nhold_current_ma=%u\nsupply_voltage_mv=%u\nfull_steps_per_rev=%u\n",s->run_current_ma,s->hold_current_ma,s->supply_voltage_mv,s->full_steps_per_rev);
    for(unsigned i=0;mode!=2&&ok&&i<3;i++)if(s->motion_present&(1U<<i)){
        const P4AxisSettings *a=&s->axis[i];ok=append_ini(out,capacity,&used,"\n[axis.%c]\n",'X'+i);
        for(unsigned f=0;ok&&f<22;f++){
            const AxisField *field=&axis_fields[f];
            if(!field->kind){double v;memcpy(&v,(const unsigned char*)a+field->offset,sizeof(v));ok=append_ini(out,capacity,&used,"%s=%.17g\n",field->name,v);}
            else if(field->kind==1)ok=append_ini(out,capacity,&used,"home_seek_sign=%d\n",a->home_seek_sign);
            else ok=append_ini(out,capacity,&used,"home_debounce=%u\n",a->home_debounce);
        }
    }
    if(mode!=1&&ok&&s->workspace.present){ok=append_ini(out,capacity,&used,"\n[workspace]\n");for(unsigned f=0;ok&&f<11;f++){unsigned v=f<3?s->workspace.selected[f]:f<6?s->workspace.min_slot[f-3]:f<9?s->workspace.max_slot[f-6]:f==9?s->workspace.limits_enabled:s->workspace.z_guard;ok=append_ini(out,capacity,&used,"%s=%u\n",workspace_keys[f],v);}}
    for(unsigned p=0;mode!=1&&ok&&p<6;p++)if(s->position[p].present){ok=append_ini(out,capacity,&used,"\n[position.%c]\nx_mm=%.17g\ny_mm=%.17g\nz_mm=%.17g\n",'A'+p,s->position[p].requested_mm[0],s->position[p].requested_mm[1],s->position[p].requested_mm[2]);}
    P4MachineSettings check;
    if(!ok||!(mode==2?p4_pos_settings_parse(&check,s,out,used,error):p4_machine_settings_parse(&check,out,used,error))){*out=0;return machine_error(NULL,error,0,PIPNC_DIAG_SETTINGS_SERIALIZE_CAPACITY);}
    pipnc_diagnostic_clear(error);return true;
}

bool p4_machine_settings_serialize(const P4MachineSettings *s,char *out,size_t capacity,PipNcDiagnostic *error){return serialize_machine(s,out,capacity,0,error);}
bool p4_machine_settings_serialize_core(const P4MachineSettings *s,char *out,size_t capacity,PipNcDiagnostic *error){return serialize_machine(s,out,capacity,1,error);}
bool p4_pos_settings_serialize(const P4MachineSettings *s,char *out,size_t capacity,PipNcDiagnostic *error){return serialize_machine(s,out,capacity,2,error);}
