#define _POSIX_C_SOURCE 200809L
#include "programs.h"
#include "program_ir.h"
#include "diagnostic_json.h"
#include <ctype.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#ifndef OPENSSL_API_COMPAT
#define OPENSSL_API_COMPAT 0x10100000L
#endif
#include <openssl/sha.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NP_MAX_SOURCE 524288
#define NP_MAX_BLOCKS 8192
/* Drawing density only. Native defaults stay bounded as before; the browser
 * build may retain more display samples without changing analytic identity. */
#ifndef NP_MAX_SEGMENTS
#define NP_MAX_SEGMENTS 20000
#endif
#ifndef NP_LARGE_DRAWING_BUDGET
#define NP_LARGE_DRAWING_BUDGET 8192
#endif
#if NP_MAX_SEGMENTS < NP_MAX_BLOCKS || NP_MAX_SEGMENTS > INT_MAX || \
    NP_LARGE_DRAWING_BUDGET < NP_MAX_BLOCKS || NP_LARGE_DRAWING_BUDGET > NP_MAX_SEGMENTS
#error "Invalid native drawing budget"
#endif
#define NP_DEPTH 10
#define NP_PI 3.14159265358979323846
#define NP_TAU (2. * NP_PI)
#define NP_EPS 1e-8
#define HAS(b, c) (((b)->has & (1U << ((c) - 'A'))) != 0)
#define VAL(b, c) ((b)->v[(c) - 'A'])

static void (*program_yield_hook)(void);
void native_program_set_yield(void (*yield)(void)) { program_yield_hook=yield; }
static void program_cooperate(void) { if(program_yield_hook)program_yield_hook(); }

typedef struct {char *data;size_t size,capacity;bool (*sink)(void*,const char*,size_t);void *context;bool bounded;} JsonOutput;
typedef struct {const cJSON *container,*child;} JsonFrame;
/* Copies are chunked, including buffer growth: a large prepared document must
 * not monopolize CPU0 while its buffers are moved in external RAM. */
static void json_copy(char *out,const char *input,size_t size) {
    while(size){size_t n=size>512?512:size;memcpy(out,input,n);out+=n;input+=n;size-=n;if(n==512)program_cooperate();}
}
static bool json_append(JsonOutput *out,const char *bytes,size_t size) {
    if(size>(size_t)INT_MAX-1-out->size)return false;
    if(out->sink){if(!out->sink(out->context,bytes,size))return false;out->size+=size;return true;}
    size_t need=out->size+size+1;
    if(need>out->capacity){
        if(out->bounded)return false;
        size_t capacity=out->capacity?out->capacity:512;
        while(capacity<need)capacity=capacity>(size_t)INT_MAX/2?(size_t)INT_MAX:capacity*2;
        char *next=cJSON_malloc(capacity);if(!next)return false;
        if(out->size)json_copy(next,out->data,out->size);
        cJSON_free(out->data);out->data=next;out->capacity=capacity;
    }
    if(size)json_copy(out->data+out->size,bytes,size);
    out->size+=size;out->data[out->size]=0;return true;
}
static bool json_leaf(JsonOutput *out,const cJSON *value,bool precise) {
    if(out->sink&&cJSON_IsString(value)){
        if(!value->valuestring||!json_append(out,"\"",1))return false;
        const unsigned char *p=(const unsigned char*)value->valuestring,*first=p;
        for(;;p++){
            if(*p&&*p>=32&&*p!='"'&&*p!='\\'){
                if((size_t)(p-first)>=512){if(!json_append(out,(const char*)first,(size_t)(p-first)))return false;first=p;}
                continue;
            }
            if(p>first&&!json_append(out,(const char*)first,(size_t)(p-first)))return false;
            if(!*p)break;
            const char *escaped=*p=='"'?"\\\"":*p=='\\'?"\\\\":*p=='\b'?"\\b":*p=='\f'?"\\f":*p=='\n'?"\\n":*p=='\r'?"\\r":*p=='\t'?"\\t":NULL;
            char control[7];if(!escaped){snprintf(control,sizeof(control),"\\u%04x",(unsigned)*p);escaped=control;}
            if(!json_append(out,escaped,strlen(escaped)))return false;
            first=p+1;
        }
        return json_append(out,"\"",1);
    }
    if(out->sink&&cJSON_IsRaw(value))return value->valuestring&&json_append(out,value->valuestring,strlen(value->valuestring));
    if(precise&&cJSON_IsNumber(value)){
        /* Match native_json_precise_numbers without allocating/mutating one
         * raw node per number. The output buffer is the only number storage. */
        char token[32];
        int length=isfinite(value->valuedouble)?snprintf(token,sizeof(token),"%.17g",value->valuedouble):snprintf(token,sizeof(token),"null");
        return length>=0&&(size_t)length<sizeof(token)&&json_append(out,token,(size_t)length);
    }
    char small[512];
    if(cJSON_PrintPreallocated((cJSON*)value,small,(int)sizeof(small),false))return json_append(out,small,strlen(small));
    /* Only variable-length strings/raw tokens can exceed the stack scratch.
     * Delegate their escaping verbatim to the same cJSON implementation. */
    if(!cJSON_IsString(value)&&!cJSON_IsRaw(value))return false;
    char *large=cJSON_PrintUnformatted(value);if(!large)return false;
    bool ok=json_append(out,large,strlen(large));cJSON_free(large);return ok;
}
static bool json_key(JsonOutput *out,const cJSON *child) {
    cJSON key={0};key.type=cJSON_String;key.valuestring=child->string;
    return json_leaf(out,&key,false)&&json_append(out,":",1);
}
static bool json_walk(const cJSON *value,bool precise,JsonOutput *out) {
    if(!value)return false;
    JsonFrame *frames=NULL;size_t depth=0,capacity=0;
    const cJSON *node=value;
    for(;;){
        program_cooperate();
        bool object=cJSON_IsObject(node),array=cJSON_IsArray(node);
        if(object||array){
            if(!json_append(out,object?"{":"[",1))goto bad;
            if(node->child){
                if(depth==capacity){
                    size_t next=capacity?capacity*2:16;
                    if(next>(size_t)INT_MAX/sizeof(*frames))goto bad;
                    JsonFrame *grown=cJSON_malloc(next*sizeof(*frames));if(!grown)goto bad;
                    if(depth)json_copy((char*)grown,(const char*)frames,depth*sizeof(*frames));
                    cJSON_free(frames);frames=grown;capacity=next;
                }
                frames[depth++]=(JsonFrame){node,node->child};
                node=node->child;if(object&&!json_key(out,node))goto bad;
                continue;
            }
            if(!json_append(out,object?"}":"]",1))goto bad;
        }else if(!json_leaf(out,node,precise))goto bad;
        for(;;){
            if(!depth){cJSON_free(frames);return true;}
            JsonFrame *parent=&frames[depth-1];
            if(parent->child->next){
                node=parent->child=parent->child->next;
                if(!json_append(out,",",1)||(cJSON_IsObject(parent->container)&&!json_key(out,node)))goto bad;
                break;
            }
            if(!json_append(out,cJSON_IsObject(parent->container)?"}":"]",1))goto bad;
            depth--;program_cooperate();
        }
    }
bad:cJSON_free(frames);return false;
}
static char *json_print_iterative(const cJSON *value,bool precise) {
    JsonOutput out={0};if(json_walk(value,precise,&out))return out.data;
    cJSON_free(out.data);return NULL;
}
char *native_program_json_print(const cJSON *value) {
    if(!program_yield_hook)return cJSON_PrintUnformatted(value);
    return json_print_iterative(value,false);
}
char *native_program_json_print_precise(const cJSON *value) {
    return json_print_iterative(value,true);
}
bool native_program_json_write_precise(const cJSON *value,char *buffer,size_t capacity,size_t *written) {
    if(written)*written=0;
    if(!buffer||!capacity)return false;
    buffer[0]=0;
    JsonOutput out={.data=buffer,.capacity=capacity,.bounded=true};
    if(!json_walk(value,true,&out)){buffer[0]=0;return false;}
    if(written)*written=out.size;
    return true;
}

typedef struct {
    double x, y, z;
} Pt;
typedef struct {
    double x, y;
} V2;
enum { I_LINE, I_ARC, I_DWELL, I_SPINDLE, I_COOLANT, I_SELECT, I_TOOL, I_COMP, I_STOP };
typedef struct {
    int type, line, ncalls, calls[NP_DEPTH], tool, mode, plane;
    bool rapid, cw, enabled;
    Pt a, b;
    double cx, cy, feed, seconds, rpm, radius, blend_tolerance;
} Ins;
enum { G_MOTION, G_DWELL, G_PLANE, G_UNITS, G_COMP, G_OFFSET, G_DISTANCE, G_CENTRE, G_FEED, G_CONTROL, G_COUNT };
enum { M_END, M_SPINDLE, M_COOLANT, M_TOOL, M_CALL, M_RETURN, M_STOP, M_COUNT };
typedef struct {
    int line, section;
    uint32_t has;
    bool fractional_p;
    double v[26], g[G_COUNT], m[M_COUNT];
} Block;
typedef struct {
    int id, first, last, color;
    long cost;
    int height;
} Sub;
typedef struct {
    Block *blocks;
    int nb, main_last;
    Sub *subs;
    int ns;
    Ins *ins;
    int ni;
    double diameters[10000];
    const cJSON *rows[10000];
    Pt position;
    double scale, feed, rpm;
    bool absolute, spindle;
    int motion, selected, active, comp, plane;
    double blend_tolerance;
    bool exit_pending;
    Pt offset;
    int calls[NP_DEPTH], depth, expanded, source_count;
    char *error;
    size_t error_size;
    PipNcDiagnostic *diagnostic;
    /* One reusable diagnostic and line scratch per heap-owned compiler.
     * Returning this POD by value at every error site makes RV32 reserve many
     * hidden result slots, even on a successful parse. Never put it on RT. */
    PipNcDiagnostic failure_scratch;
    char source_line[4097];
    int line;
} Ctx;
struct NativeProgramIR {
    Ins *ins;
    unsigned *occurrence,*source_count;
    char *source;
    double tool_diameter;
    NativeProgramIRInfo info;
};
typedef struct {
    char *s;
    size_t n, cap;
    bool bad;
    PipNcDiagnostic *diagnostic;
    Ctx *context;
} Buf;

static void nc_early(PipNcDiagnostic *out,uint32_t id) {
    if(!out)return;
    memset(out,0,sizeof(*out));out->id=id;
    pipnc_diagnostic_resource(out,PIPNC_RESOURCE_NC);
}
static PipNcDiagnostic *nc_diag(Ctx *c,uint32_t id) {
    nc_early(&c->failure_scratch,id);return &c->failure_scratch;
}
/* Technical observations are attached at the failing predicate, never derived
 * from a localized legacy format string. Scratch belongs to the heap Ctx;
 * every failure copies its first cause to the explicit caller-owned output. */
static PipNcDiagnostic *nc_token(Ctx *c,uint32_t id,const char *token) {
    PipNcDiagnostic *d=nc_diag(c,id);pipnc_diagnostic_token(d,token);return d;
}
static PipNcDiagnostic *nc_context(Ctx *c,uint32_t id,const char *context) {
    PipNcDiagnostic *d=nc_diag(c,id);pipnc_diagnostic_context(d,context);return d;
}
static PipNcDiagnostic *nc_word(Ctx *c,uint32_t id,unsigned word) {
    PipNcDiagnostic *d=nc_diag(c,id);d->word=word;d->fields|=PIPNC_DIAG_HAS_WORD;return d;
}
static PipNcDiagnostic *nc_value(Ctx *c,uint32_t id,const char *token,double actual) {
    PipNcDiagnostic *d=nc_token(c,id,token);d->payload=PIPNC_PAYLOAD_RANGE;
    d->fields|=PIPNC_DIAG_HAS_ACTUAL;d->data.range.actual=actual;return d;
}
static PipNcDiagnostic *nc_range(Ctx *c,uint32_t id,const char *token,double actual,double low,double high) {
    PipNcDiagnostic *d=nc_value(c,id,token,actual);d->fields|=PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM;
    d->data.range.minimum=low;d->data.range.maximum=high;return d;
}
static PipNcDiagnostic *nc_json_range(Ctx *c,uint32_t id,const char *token,const cJSON *value,double low,double high) {
    PipNcDiagnostic *d=nc_range(c,id,token,0.,low,high);
    if(cJSON_IsNumber(value))d->data.range.actual=value->valuedouble;
    else d->fields&=~PIPNC_DIAG_HAS_ACTUAL;
    return d;
}
static PipNcDiagnostic *nc_limit(Ctx *c,uint32_t id,int64_t actual,int64_t limit) {
    PipNcDiagnostic *d=nc_diag(c,id);d->payload=PIPNC_PAYLOAD_INTEGER;d->fields|=PIPNC_DIAG_HAS_ACTUAL|PIPNC_DIAG_HAS_LIMIT;
    d->data.integer.actual=actual;d->data.integer.limit=limit;return d;
}
static PipNcDiagnostic *nc_at_line(Ctx *c,uint32_t id,int line) {
    PipNcDiagnostic *d=nc_diag(c,id);if(line>0)pipnc_diagnostic_line(d,(uint32_t)line);return d;
}
static int fail(Ctx *c,PipNcDiagnostic *diagnostic,const char *fmt,...) {
    if(c->diagnostic&&!c->diagnostic->id){
        if(!(diagnostic->fields&PIPNC_DIAG_HAS_LINE)&&c->line>0)pipnc_diagnostic_line(diagnostic,(uint32_t)c->line);
        *c->diagnostic=*diagnostic;
    }
    if (c->error_size && c->error[0] == 0) {
        size_t n = 0;
        if (c->line > 0)
            n = (size_t)snprintf(c->error, c->error_size, "Zeile %d: ", c->line);
        if (n < c->error_size) {
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(c->error + n, c->error_size - n, fmt, ap);
            va_end(ap);
        }
    }
    return -1;
}
static const cJSON *get(const cJSON *o, const char *name) {
    return cJSON_GetObjectItemCaseSensitive(o, name);
}
static bool validnum(const cJSON *v) {
    return cJSON_IsNumber(v) && isfinite(v->valuedouble);
}
static double num(const cJSON *o, const char *name, double fallback) {
    const cJSON *v = get(o, name);
    return validnum(v) ? v->valuedouble : fallback;
}
static const char *str(const cJSON *o, const char *name) {
    const cJSON *v = get(o, name);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static bool key_in(const char *key, const char *keys) {
    size_t n = strlen(key);
    const char *p = keys;
    while (p && *p) {
        const char *e = strchr(p, '|');
        size_t m = e ? (size_t)(e - p) : strlen(p);
        if (m == n && !memcmp(p, key, n))
            return true;
        p = e ? e + 1 : NULL;
    }
    return false;
}
static int object(Ctx *c, const cJSON *o, const char *keys, const char *name,const char *context) {
    if (!cJSON_IsObject(o))
        return fail(c, nc_context(c,PIPNC_DIAG_NC_OBJECT_REQUIRED,context), "%s: Objekt erforderlich.", name);
    const cJSON *v;
    cJSON_ArrayForEach(v,o) if(!key_in(v->string,keys)) {
        PipNcDiagnostic *d=nc_token(c,PIPNC_DIAG_NC_UNKNOWN_PARAMETER,v->string);
        pipnc_diagnostic_context(d,context);
        return fail(c,d,"%s: unbekannter Parameter %s.",name,v->string);
    }
    return 0;
}
static bool ir_put(cJSON *o,const char *key,cJSON *v){
    if(!v)return false;
    if(!(key?cJSON_AddItemToObjectCS(o,key,v):cJSON_AddItemToArray(o,v))){cJSON_Delete(v);return false;}
    return true;
}
static bool ir_reference(cJSON *object,const char *key,const cJSON *value) {
    cJSON *reference=cJSON_CreateNull();if(!reference)return false;
    *reference=*value;reference->next=reference->prev=NULL;reference->string=NULL;
    reference->type|=cJSON_IsReference;
    return ir_put(object,key,reference);
}
static cJSON *point(Pt p) {
    cJSON *a=cJSON_CreateArray();if(!a)return NULL;
    if(ir_put(a,NULL,cJSON_CreateNumber(p.x))&&ir_put(a,NULL,cJSON_CreateNumber(p.y))&&ir_put(a,NULL,cJSON_CreateNumber(p.z)))return a;
    cJSON_Delete(a);return NULL;
}
static bool addnum(cJSON *o,const char *k,double v) {
    return ir_put(o,k,isfinite(v)?cJSON_CreateNumber(v):cJSON_CreateNull());
}
static bool addbool(cJSON *o,const char *k,bool b) {return ir_put(o,k,cJSON_CreateBool(b));}
static Pt pt(double x, double y, double z) {
    return (Pt){x, y, z};
}
static V2 xy(Pt p) {
    return (V2){p.x, p.y};
}
static V2 sub2(V2 a, V2 b) {
    return (V2){a.x - b.x, a.y - b.y};
}
static double dot(V2 a, V2 b) {
    return a.x * b.x + a.y * b.y;
}
static double cross(V2 a, V2 b) {
    return a.x * b.y - a.y * b.x;
}
static double dist2(V2 a, V2 b) {
    return hypot(a.x - b.x, a.y - b.y);
}
static double distance(Pt a, Pt b) {
    return hypot(hypot(a.x - b.x, a.y - b.y), a.z - b.z);
}
static double positive_mod(double a, double m) {
    double r = fmod(a, m);
    return r < 0 ? r + m : r;
}
/* Right-handed RS274 plane order: XY, ZX, YZ. The remaining coordinate
 * advances linearly along a circular helix. Legacy arcs default to G17. */
static int plane_axis(int plane, int which) {
    static const int order[3][3]={{0,1,2},{2,0,1},{1,2,0}};
    return order[plane==18?1:plane==19?2:0][which];
}
static double coordinate(Pt p,int axis) {return axis==0?p.x:axis==1?p.y:p.z;}
static void coordinate_set(Pt *p,int axis,double value) {
    if(axis==0)p->x=value;else if(axis==1)p->y=value;else p->z=value;
}
static double radius(const Ins *i) {
    return hypot(coordinate(i->a,plane_axis(i->plane,0))-i->cx,
                 coordinate(i->a,plane_axis(i->plane,1))-i->cy);
}
static double angle(const Ins *i) {
    return atan2(coordinate(i->a,plane_axis(i->plane,1))-i->cy,
                 coordinate(i->a,plane_axis(i->plane,0))-i->cx);
}
static double sweep(const Ins *i) {
    const int u=plane_axis(i->plane,0),v=plane_axis(i->plane,1);
    double end = atan2(coordinate(i->b,v)-i->cy,coordinate(i->b,u)-i->cx);
    double travel = positive_mod(i->cw ? angle(i) - end : end - angle(i), NP_TAU);
    if (hypot(coordinate(i->a,u)-coordinate(i->b,u),coordinate(i->a,v)-coordinate(i->b,v)) < 1e-9)
        travel = NP_TAU;
    return i->cw ? -travel : travel;
}
static double length(const Ins *i) {
    return i->type == I_ARC ? hypot(fabs(sweep(i)) * radius(i),
        coordinate(i->b,plane_axis(i->plane,2))-coordinate(i->a,plane_axis(i->plane,2))) : distance(i->a, i->b);
}
static bool ismove(const Ins *i) {
    return i->type == I_LINE || i->type == I_ARC;
}
static Pt curve_point(const Ins *i, double t) {
    if (t <= 0)
        return i->a;
    if (t >= 1)
        return i->b;
    if (i->type == I_LINE)
        return pt(i->a.x + (i->b.x - i->a.x) * t, i->a.y + (i->b.y - i->a.y) * t,
                  i->a.z + (i->b.z - i->a.z) * t);
    double a = angle(i) + sweep(i) * t, r = radius(i);
    Pt result=pt(i->a.x+(i->b.x-i->a.x)*t,i->a.y+(i->b.y-i->a.y)*t,i->a.z+(i->b.z-i->a.z)*t);
    coordinate_set(&result,plane_axis(i->plane,0),i->cx+r*cos(a));
    coordinate_set(&result,plane_axis(i->plane,1),i->cy+r*sin(a));
    return result;
}
static int push(Ctx *c, Ins i) {
    program_cooperate();
    if (c->ni >= NP_MAX_BLOCKS)
        return fail(c, nc_limit(c,PIPNC_DIAG_NC_INSTRUCTION_LIMIT,c->ni+1,NP_MAX_BLOCKS), "Mehr als %d Anweisungen.", NP_MAX_BLOCKS);
    if (ismove(&i)) {
        if (!isfinite(i.a.x) || !isfinite(i.a.y) || !isfinite(i.a.z) || !isfinite(i.b.x) ||
            !isfinite(i.b.y) || !isfinite(i.b.z))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COORDINATE_NONFINITE), "Koordinate ist nicht endlich.");
        if (i.type == I_ARC) {
            double r = radius(&i);
            if (!isfinite(i.cx) || !isfinite(i.cy) || !isfinite(r) || r <= 1e-9)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_ARC_RADIUS_INVALID), "Kreisradius muss größer als null sein.");
            if (fabs(r - hypot(coordinate(i.b,plane_axis(i.plane,0))-i.cx,
                               coordinate(i.b,plane_axis(i.plane,1))-i.cy)) > 1e-6)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_ARC_RADIUS_MISMATCH), "Kreisbogen: Start- und Endradius stimmen nicht überein.");
        }
    }
    c->ins[c->ni++] = i;
    return 0;
}
static Ins instruction(Ctx *c, int type, const Block *b) {
    Ins i = {0};
    i.type = type;
    i.plane = c->plane;
    i.blend_tolerance = c->blend_tolerance;
    i.line = b->line;
    i.ncalls = c->depth;
    memcpy(i.calls, c->calls, (size_t)c->depth * sizeof(int));
    i.feed = NAN;
    i.rpm = NAN;
    return i;
}

static int ggroup(double v) {
    if (v == 0 || v == 1 || v == 2 || v == 3)
        return G_MOTION;
    if (v == 4)
        return G_DWELL;
    if (v == 17 || v == 18 || v == 19)
        return G_PLANE;
    if (v == 61 || v == 64)
        return G_CONTROL;
    if (v == 20 || v == 21)
        return G_UNITS;
    if (v == 40 || v == 41 || v == 42)
        return G_COMP;
    if (v == 52)
        return G_OFFSET;
    if (v == 90 || v == 91)
        return G_DISTANCE;
    if (v == 91.1)
        return G_CENTRE;
    if (v == 94)
        return G_FEED;
    return -1;
}
static int mgroup(double v) {
    if (v == 0)
        return M_STOP;
    if (v == 2 || v == 30)
        return M_END;
    if (v == 3 || v == 5)
        return M_SPINDLE;
    if (v == 8 || v == 9)
        return M_COOLANT;
    if (v == 6)
        return M_TOOL;
    if (v == 98)
        return M_CALL;
    if (v == 99)
        return M_RETURN;
    return -1;
}
static int integer(Ctx *c, double v, const char *n,const char *token, int low, int high) {
    if (!isfinite(v) || floor(v) != v || v < low || v > high)
        return fail(c, nc_range(c,PIPNC_DIAG_NC_INTEGER_REQUIRED,token,v,low,high), "%s: ganze Zahl zwischen %d und %d erforderlich.", n, low, high);
    return (int)v;
}
static int parse_block(Ctx *c, const char *line, Block *b) {
    for (int j = 0; j < G_COUNT; j++)
        b->g[j] = NAN;
    for (int j = 0; j < M_COUNT; j++)
        b->m[j] = NAN;
    int words = 0;
    const char *p = line;
    while (*p) {
        while (isspace((unsigned char)*p))
            p++;
        if (!*p)
            break;
        if (!isalpha((unsigned char)*p))
            return fail(c, nc_token(c,PIPNC_DIAG_NC_SYNTAX_UNSUPPORTED,p), "Nicht unterstützte Syntax ab %.24s.", p);
        int letter = toupper((unsigned char)*p++);
        while (isspace((unsigned char)*p))
            p++;
        const char *start = p;
        if (*p == '+' || *p == '-')
            p++;
        int digits = 0;
        while (isdigit((unsigned char)*p)) {
            p++;
            digits++;
        }
        if (*p == '.') {
            p++;
            while (isdigit((unsigned char)*p)) {
                p++;
                digits++;
            }
        }
        if (!digits)
            return fail(c, nc_word(c,PIPNC_DIAG_NC_WORD_NUMBER_MISSING,(unsigned)letter), "Zahl nach %c fehlt.", letter);
        char token[128];
        size_t n = (size_t)(p - start);
        if (n >= sizeof(token))
            return fail(c, nc_word(c,PIPNC_DIAG_NC_NUMBER_TOO_LONG,(unsigned)letter), "Zahl zu lang.");
        memcpy(token, start, n);
        token[n] = 0;
        double v = strtod(token, NULL);
        if (!isfinite(v))
            return fail(c, nc_word(c,PIPNC_DIAG_NC_NUMBER_NONFINITE,(unsigned)letter), "Zahl liegt außerhalb des endlichen Bereichs.");
        if (letter == 'P') {
            const char *fractional = strchr(token, '.');
            if (fractional)
                for (fractional++; *fractional; fractional++)
                    b->fractional_p |= *fractional != '0';
        }
        if (strchr("GMONLTD", letter)) {
            const char *dotp = strchr(token, '.');
            if (dotp) {
                const char *q = dotp + 1;
                if (letter == 'G' && v == 91.1 && *q == '1')
                    q++;
                while (*q == '0')
                    q++;
                if (*q)
                    return fail(c, nc_word(c,PIPNC_DIAG_NC_CODE_NOT_EXACT,(unsigned)letter), "Code-/Kennungszahl kann nicht exakt zugeordnet werden.");
            }
        }
        if (!strchr("NOGMXYZIJKFPLSTD", letter))
            return fail(c, nc_word(c,PIPNC_DIAG_NC_WORD_UNSUPPORTED,(unsigned)letter), "Wort %c wird nicht unterstützt.", letter);
        if (letter == 'G') {
            int g = ggroup(v);
            if (g < 0)
                return fail(c, nc_value(c,PIPNC_DIAG_NC_G_CODE_UNSUPPORTED,"G",v), "G%g wird nicht unterstützt.", v);
            if (isfinite(b->g[g]))
                return fail(c, nc_value(c,PIPNC_DIAG_NC_G_GROUP_DUPLICATE,"G",v), "Mehrere G-Codes derselben Gruppe.");
            b->g[g] = v;
        } else if (letter == 'M') {
            int m = mgroup(v);
            if (m < 0)
                return fail(c, nc_value(c,PIPNC_DIAG_NC_M_CODE_UNSUPPORTED,"M",v), "M%g wird nicht unterstützt.", v);
            if (isfinite(b->m[m]))
                return fail(c, nc_value(c,PIPNC_DIAG_NC_M_GROUP_DUPLICATE,"M",v), "Mehrere M-Codes derselben Gruppe.");
            b->m[m] = v;
        } else {
            if (HAS(b, letter))
                return fail(c, nc_word(c,PIPNC_DIAG_NC_WORD_DUPLICATE,(unsigned)letter), "%c wurde doppelt angegeben.", letter);
            if (letter == 'N' && (words || v < 0 || floor(v) != v))
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_LINE_NUMBER_POSITION), "N muss als Zeilennummer am Anfang stehen.");
            b->has |= 1U << (letter - 'A');
            VAL(b, letter) = v;
        }
        words++;
    }
    uint32_t args = b->has & ~(1U << ('N' - 'A'));
    bool anyg = false;
    int nm = 0;
    for (int j = 0; j < G_COUNT; j++)
        anyg |= isfinite(b->g[j]);
    for (int j = 0; j < M_COUNT; j++)
        nm += isfinite(b->m[j]);
    if (HAS(b, 'T') && integer(c, VAL(b, 'T'), "T","T", 1, 9999) < 0)
        return -1;
    if (HAS(b, 'D') &&
        (integer(c, VAL(b, 'D'), "D","D", 1, 9999) < 0 || (b->g[G_COMP] != 41 && b->g[G_COMP] != 42)))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_WORD_CONTEXT), "D ist nur zusammen mit G41/G42 erlaubt.");
    if (isfinite(b->m[M_TOOL]) && (anyg || nm != 1 || (args & ~(1U << ('T' - 'A')))))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_CHANGE_LINE), "M6 benötigt eine eigene Zeile, optional mit T.");
    if (isfinite(b->m[M_STOP]) && (anyg || nm != 1 || args))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_PROGRAM_STOP_LINE), "M0 benötigt eine eigene Zeile ohne weitere Befehle.");
    if (HAS(b, 'O') && (words != 1 || integer(c, VAL(b, 'O'), "O","O", 1, 9999) < 0))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_PROGRAM_ID_LINE), "O-Programmkennung muss allein stehen.");
    if (isfinite(b->m[M_CALL])) {
        if (b->fractional_p)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_CALL_ID_INTEGER), "M98 P benötigt eine exakt ganzzahlige Programmkennung.");
        uint32_t allowed = (1U << ('P' - 'A')) | (1U << ('L' - 'A'));
        if (anyg || nm != 1 || !HAS(b, 'P') || (args & ~allowed))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_CALL_WORDS), "M98 benötigt P und optional L, ohne weitere Befehle.");
        if (integer(c, VAL(b, 'P'), "M98 P","M98.P", 1, 9999) < 0)
            return -1;
        if (!HAS(b, 'L')) {
            b->has |= 1U << ('L' - 'A');
            VAL(b, 'L') = 1;
        }
        if (integer(c, VAL(b, 'L'), "M98 L","M98.L", 0, 1000) < 0)
            return -1;
    } else if (HAS(b, 'L'))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_REPEAT_WORD_CONTEXT), "L ist nur bei M98 erlaubt.");
    if (isfinite(b->m[M_RETURN]) && (anyg || nm != 1 || args))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_RETURN_LINE), "M99 muss allein stehen.");
    if (isfinite(b->g[G_OFFSET])) {
        int ng = 0;
        for (int j = 0; j < G_COUNT; j++)
            ng += isfinite(b->g[j]);
        if (ng != 1 || nm || !args || (args & ~((1U << ('X' - 'A')) | (1U << ('Y' - 'A')) | (1U << ('Z' - 'A')))))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_OFFSET_LINE), "G52 benötigt nur X/Y/Z in einer eigenen Zeile.");
    }
    if (isfinite(b->g[G_CONTROL])) {
        int ng=0;for(int j=0;j<G_COUNT;j++)ng+=isfinite(b->g[j]);
        if(ng!=1 || nm || (args & ~(1U<<('P'-'A'))))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_PATH_CONTROL_LINE),"G61/G64 benötigt eine eigene Zeile; G64 mit expliziter P-Toleranz.");
        if(b->g[G_CONTROL]==64 && (!HAS(b,'P') || VAL(b,'P')<=0))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_BLEND_TOLERANCE_POSITIVE),"G64 benötigt eine endliche positive P-Konturtoleranz.");
        if(b->g[G_CONTROL]==61 && HAS(b,'P'))return fail(c, nc_diag(c,PIPNC_DIAG_NC_EXACT_STOP_TOLERANCE),"G61 akzeptiert keine P-Toleranz.");
    }
    return 0;
}
static int sub_index(Ctx *c, int id) {
    for (int s = 0; s < c->ns; s++) {
        if((s&63)==0)program_cooperate();
        if (c->subs[s].id == id)
            return s;
    }
    return -1;
}
static int read_source(Ctx *c, const char *source) {
    const char *p = source;
    int lineno = 0, section = 0, header = 0;
    bool ended = false, seen = false, percent = false, closed = false;
    while (*p) {
        program_cooperate();
        lineno++;
        c->line = lineno;
        const char *end = strpbrk(p, "\r\n");
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n > 4096)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_LINE_TOO_LONG), "Zeile ist länger als 4096 Zeichen.");
        char *line=c->source_line;
        int used = 0;
        bool comment = false;
        for (size_t k = 0; k < n; k++) {
            if((k&255U)==0)program_cooperate();
            char ch = p[k];
            if (ch == '(' && !comment)
                comment = true;
            else if (ch == '(' || (ch == ')' && !comment))
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMMENT_INVALID), "Ungültiger oder verschachtelter Kommentar.");
            else if (ch == ')')
                comment = false;
            else if (!comment) {
                if (ch == ';')
                    break;
                line[used++] = ch;
            }
        }
        if (comment)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMMENT_UNCLOSED), "Kommentar nicht geschlossen.");
        line[used] = 0;
        char *s = line;
        while (isspace((unsigned char)*s))
            s++;
        char *tail = s + strlen(s);
        while (tail > s && isspace((unsigned char)tail[-1]))
            *--tail = 0;
        if (*s) {
            if (closed)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_AFTER_PERCENT_END), "Anweisungen nach schließendem %%.");
            if (!strcmp(s, "%")) {
                if (!percent) {
                    if (seen)
                        return fail(c, nc_diag(c,PIPNC_DIAG_NC_PERCENT_START_POSITION), "Öffnendes %% nur vor dem Programm erlaubt.");
                    percent = true;
                } else {
                    if (section)
                        return fail(c, nc_diag(c,PIPNC_DIAG_NC_RETURN_BEFORE_PERCENT), "M99 vor schließendem %% fehlt.");
                    closed = true;
                }
            } else {
                if (++c->source_count > NP_MAX_BLOCKS)
                    return fail(c, nc_limit(c,PIPNC_DIAG_NC_SOURCE_BLOCK_LIMIT,c->source_count,NP_MAX_BLOCKS), "Quelldatei überschreitet %d Blöcke.", NP_MAX_BLOCKS);
                Block b = {.line = lineno, .section = section};
                if (parse_block(c, s, &b))
                    return -1;
                if (HAS(&b, 'O')) {
                    int id = (int)VAL(&b, 'O');
                    if (section)
                        return fail(c, nc_diag(c,PIPNC_DIAG_NC_RETURN_BEFORE_DEFINITION), "M99 fehlt vor der nächsten Definition.");
                    if (!seen && !ended)
                        header = id;
                    else if (!ended)
                        return fail(c, nc_diag(c,PIPNC_DIAG_NC_SUBPROGRAM_AFTER_END), "Unterprogramme müssen nach M2/M30 stehen.");
                    else {
                        if (id == header || sub_index(c, id) >= 0)
                            return fail(c, nc_value(c,PIPNC_DIAG_NC_PROGRAM_ID_DUPLICATE,"O",id), "Programmkennung O%d ist doppelt vergeben.", id);
                        section = id;
                        c->subs[c->ns++] = (Sub){.id = id, .first = c->nb, .last = -1};
                    }
                } else if (isfinite(b.m[M_RETURN])) {
                    if (!section)
                        return fail(c, nc_diag(c,PIPNC_DIAG_NC_RETURN_WITHOUT_SUBPROGRAM), "M99 ohne aktives Unterprogramm.");
                    c->subs[sub_index(c, section)].last = c->nb;
                    section = 0;
                } else if (section) {
                    if (isfinite(b.m[M_END]))
                        return fail(c, nc_diag(c,PIPNC_DIAG_NC_SUBPROGRAM_RETURN_REQUIRED), "Unterprogramm mit M99 beenden.");
                    b.section = section;
                    c->blocks[c->nb++] = b;
                } else if (ended)
                    return fail(c, nc_diag(c,PIPNC_DIAG_NC_AFTER_PROGRAM_END), "Anweisungen nach Programmende.");
                else {
                    c->blocks[c->nb++] = b;
                    c->main_last = c->nb;
                    if (isfinite(b.m[M_END]))
                        ended = true;
                }
                seen = true;
            }
        }
        p = end ? end + ((end[0] == '\r' && end[1] == '\n') ? 2 : 1) : p + n;
    }
    if (section)
        return fail(c, nc_value(c,PIPNC_DIAG_NC_SUBPROGRAM_RETURN_MISSING,"O",section), "O%d: M99 fehlt.", section);
    if (percent && !closed)
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_PERCENT_END_MISSING), "Schließendes %% fehlt.");
    return 0;
}
static int cost_range(Ctx *c, int first, int last, int depth, long *total, int *height) {
    *total = 0;
    *height = 0;
    for (int j = first; j < last; j++) {
        program_cooperate();
        Block *b = &c->blocks[j];
        c->line = b->line;
        if (isfinite(b->m[M_CALL])) {
            int s = sub_index(c, (int)VAL(b, 'P'));
            if (s < 0)
                return fail(c, nc_value(c,PIPNC_DIAG_NC_SUBPROGRAM_MISSING,"O",VAL(b,'P')), "Unterprogramm O%d fehlt.", (int)VAL(b, 'P'));
            Sub *sub = &c->subs[s];
            if (sub->color == 1)
                return fail(c, nc_value(c,PIPNC_DIAG_NC_SUBPROGRAM_RECURSION,"O",sub->id), "Rekursiver Aufruf von O%d.", sub->id);
            if (depth >= NP_DEPTH)
                return fail(c, nc_limit(c,PIPNC_DIAG_NC_CALL_DEPTH,depth+1,NP_DEPTH), "Aufruftiefe überschreitet %d.", NP_DEPTH);
            if (sub->color != 2) {
                sub->color = 1;
                if (cost_range(c, sub->first, sub->last, depth + 1, &sub->cost, &sub->height))
                    return -1;
                sub->color = 2;
            }
            if (depth + 1 + sub->height > NP_DEPTH)
                return fail(c, nc_limit(c,PIPNC_DIAG_NC_CALL_DEPTH,depth+1+sub->height,NP_DEPTH), "Aufruftiefe überschreitet %d.", NP_DEPTH);
            if (1 + sub->height > *height)
                *height = 1 + sub->height;
            *total += 1 + (long)VAL(b, 'L') * (1 + sub->cost);
        } else
            (*total)++;
        if (*total > NP_MAX_BLOCKS)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_EXPANDED_BLOCK_LIMIT), "Aufgelöstes Programm überschreitet %d Blöcke.", NP_MAX_BLOCKS);
    }
    return 0;
}
static int compile_block(Ctx *c, const Block *b) {
    c->line = b->line;
    bool guarded = c->comp != 40 || c->exit_pending;
    if(isfinite(b->g[G_PLANE])) {
        if(guarded && b->g[G_PLANE]!=17)
            return fail(c, nc_value(c,PIPNC_DIAG_NC_COMPENSATION_PLANE,"plane",c->plane),"Radiuskorrektur und Abfahrt unterstützen ausschließlich G17.");
        c->plane=(int)b->g[G_PLANE];
    }
    if(isfinite(b->g[G_CONTROL])) {
        c->blend_tolerance=b->g[G_CONTROL]==64?VAL(b,'P')*c->scale:0.;
        if(!isfinite(c->blend_tolerance))return fail(c, nc_diag(c,PIPNC_DIAG_NC_BLEND_TOLERANCE_NONFINITE),"G64-Konturtoleranz ist nicht endlich.");
        return 0;
    }
    if (guarded && isfinite(b->m[M_TOOL]))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_TOOL_CHANGE), "Werkzeugwechsel erst nach G40 und gültiger Abfahrt.");
    if (guarded && (isfinite(b->g[G_UNITS]) || isfinite(b->g[G_OFFSET])))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_UNITS_OFFSET), "Einheiten und G52 erst nach G40 und gültiger Abfahrt ändern.");
    if (isfinite(b->g[G_COMP])) {
        int mode = (int)b->g[G_COMP];
        Ins i = instruction(c, I_COMP, b);
        i.mode = mode;
        if (mode == 41 || mode == 42) {
            if(c->plane!=17)return fail(c, nc_value(c,PIPNC_DIAG_NC_COMPENSATION_PLANE,"plane",c->plane),"Radiuskorrektur unterstützt ausschließlich G17.");
            if (guarded)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_REENABLE), "G41/G42 erst nach G40 und gültiger Abfahrt erneut einschalten.");
            int reg = HAS(b, 'D') ? (int)VAL(b, 'D') : c->active;
            if (reg < 1 || !c->diameters[reg])
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_DIAMETER), "G41/G42 benötigt einen bekannten Werkzeugdurchmesser.");
            i.tool = reg;
            i.radius = c->diameters[reg] / 2;
            c->comp = mode;
        } else {
            if (c->comp != 40)
                c->exit_pending = true;
            c->comp = 40;
        }
        if (push(c, i))
            return -1;
    }
    if (HAS(b, 'T')) {
        c->selected = (int)VAL(b, 'T');
        Ins i = instruction(c, I_SELECT, b);
        i.tool = c->selected;
        if (push(c, i))
            return -1;
    }
    if (isfinite(b->m[M_TOOL])) {
        if (!c->selected)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_SELECTION_REQUIRED), "M6 benötigt zuvor eine Werkzeugwahl T.");
        c->active = c->selected;
        Ins i = instruction(c, I_TOOL, b);
        i.tool = c->selected;
        if (push(c, i))
            return -1;
    }
    if (isfinite(b->m[M_STOP])) {
        Ins i = instruction(c, I_STOP, b);
        if (push(c, i))
            return -1;
    }
    if (isfinite(b->g[G_UNITS]))
        c->scale = b->g[G_UNITS] == 20 ? 25.4 : 1.;
    if (isfinite(b->g[G_DISTANCE]))
        c->absolute = b->g[G_DISTANCE] == 90;
    if (isfinite(b->g[G_MOTION]))
        c->motion = (int)b->g[G_MOTION];
    if (isfinite(b->g[G_OFFSET])) {
        if (HAS(b, 'X'))
            c->offset.x = VAL(b, 'X') * c->scale;
        if (HAS(b, 'Y'))
            c->offset.y = VAL(b, 'Y') * c->scale;
        if (HAS(b, 'Z'))
            c->offset.z = VAL(b, 'Z') * c->scale;
        if (!isfinite(c->offset.x) || !isfinite(c->offset.y) || !isfinite(c->offset.z))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_OFFSET_NONFINITE), "Lokaler Versatz ist nicht endlich.");
        return 0;
    }
    if (HAS(b, 'F')) {
        if (VAL(b, 'F') <= 0 || !isfinite(VAL(b, 'F') * c->scale))
            return fail(c, nc_value(c,PIPNC_DIAG_NC_FEED_POSITIVE,"F",VAL(b,'F')), "F muss eine endliche positive Zahl sein.");
        c->feed = VAL(b, 'F') * c->scale;
    }
    if (HAS(b, 'S')) {
        if (VAL(b, 'S') < 0)
            return fail(c, nc_value(c,PIPNC_DIAG_NC_SPINDLE_NONNEGATIVE,"S",VAL(b,'S')), "S darf nicht negativ sein.");
        c->rpm = VAL(b, 'S');
    }
    if (isfinite(b->m[M_SPINDLE]) || (HAS(b, 'S') && c->spindle)) {
        c->spindle = !isfinite(b->m[M_SPINDLE]) || b->m[M_SPINDLE] == 3;
        Ins i = instruction(c, I_SPINDLE, b);
        i.enabled = c->spindle;
        i.rpm = c->rpm;
        if (push(c, i))
            return -1;
    }
    if (isfinite(b->m[M_COOLANT])) {
        Ins i = instruction(c, I_COOLANT, b);
        i.enabled = b->m[M_COOLANT] == 8;
        if (push(c, i))
            return -1;
    }
    bool axes = HAS(b, 'X') || HAS(b, 'Y') || HAS(b, 'Z'), centre = HAS(b, 'I') || HAS(b, 'J') || HAS(b, 'K');
    if (isfinite(b->g[G_DWELL])) {
        if (isfinite(b->g[G_MOTION]) || axes || centre || !HAS(b, 'P') || VAL(b, 'P') < 0)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_DWELL_FORMAT), "G4 benötigt nichtnegative P-Sekunden ohne Fahrbefehl.");
        Ins i = instruction(c, I_DWELL, b);
        i.seconds = VAL(b, 'P');
        if (push(c, i))
            return -1;
    } else if (HAS(b, 'P'))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_DWELL_WORD_CONTEXT), "P ist nur mit G4 erlaubt.");
    else if (axes || centre) {
        if (c->motion < 0)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_MOTION_MODE_REQUIRED), "Vor Koordinaten muss G0/G1/G2/G3 festgelegt sein.");
        if (c->motion != 0 && !isfinite(c->feed))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_FEED_REQUIRED), "Vorschub F fehlt vor der Bearbeitung.");
        Pt target = c->position;
        double *dst[] = {&target.x, &target.y, &target.z};
        double shifts[] = {c->offset.x, c->offset.y, c->offset.z};
        double old[] = {target.x, target.y, target.z};
        for (int k = 0; k < 3; k++)
            if (HAS(b, 'X' + k))
                *dst[k] = VAL(b, 'X' + k) * c->scale + (c->absolute ? shifts[k] : old[k]);
        bool xy_move = dist2(xy(target), xy(c->position)) > 1e-10;
        if (c->comp != 40 && target.z != c->position.z && (xy_move || c->motion >= 2))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_HELIX), "Radiuskorrektur unterstützt keine schrägen XYZ-Bahnen/Helix.");
        if (c->comp == 40 && c->exit_pending && xy_move) {
            if (c->motion >= 2 || target.z != c->position.z)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_DEPARTURE_PLANE), "Nach G40 ebene lineare X/Y-Abfahrt programmieren.");
            c->exit_pending = false;
        }
        Ins i = instruction(c, c->motion >= 2 ? I_ARC : I_LINE, b);
        i.a = c->position;
        i.b = target;
        i.rapid = c->motion == 0;
        i.feed = i.rapid ? NAN : c->feed;
        if (c->motion < 2) {
            if (centre)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_CENTER_WORD_CONTEXT), "I/J/K sind nur bei G2/G3 erlaubt.");
            if (distance(i.a, i.b) > 0 && push(c, i))
                return -1;
        } else {
            if (!centre)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_ARC_CENTER_REQUIRED), "G2/G3 benötigen eine inkrementelle Kreismitte in der gewählten Ebene.");
            int u=plane_axis(c->plane,0),v=plane_axis(c->plane,1),w=plane_axis(c->plane,2);
            if(HAS(b,'I'+w))return fail(c, nc_word(c,PIPNC_DIAG_NC_ARC_CENTER_PLANE,(unsigned)('I'+w)),"Kreismittenwort außerhalb der gewählten G17/G18/G19-Ebene.");
            i.cx = coordinate(i.a,u) + (HAS(b,'I'+u)?VAL(b,'I'+u)*c->scale:0);
            i.cy = coordinate(i.a,v) + (HAS(b,'I'+v)?VAL(b,'I'+v)*c->scale:0);
            i.cw = c->motion == 2;
            if (push(c, i))
                return -1;
        }
        c->position = target;
    }
    if (isfinite(b->m[M_END])) {
        Ins i = instruction(c, I_SPINDLE, b);
        i.enabled = false;
        i.rpm = c->rpm;
        if (push(c, i))
            return -1;
        i = instruction(c, I_COOLANT, b);
        i.enabled = false;
        if (push(c, i))
            return -1;
    }
    return 0;
}
static int expand(Ctx *c, int first, int last) {
    for (int j = first; j < last; j++) {
        program_cooperate();
        Block *b = &c->blocks[j];
        if (++c->expanded > NP_MAX_BLOCKS)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_EXPANDED_BLOCK_LIMIT), "Aufgelöstes Programm zu groß.");
        if (isfinite(b->m[M_CALL])) {
            int s = sub_index(c, (int)VAL(b, 'P'));
            if (s < 0 || c->depth >= NP_DEPTH)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_SUBPROGRAM_CALL_INVALID), "Ungültiger Unterprogrammaufruf.");
            for (int k = 0; k < (int)VAL(b, 'L'); k++) {
                if (++c->expanded > NP_MAX_BLOCKS)
                    return fail(c, nc_diag(c,PIPNC_DIAG_NC_EXPANDED_BLOCK_LIMIT), "Aufgelöstes Programm zu groß.");
                c->calls[c->depth++] = b->line;
                if (expand(c, c->subs[s].first, c->subs[s].last))
                    return -1;
                c->depth--;
            }
        } else if (compile_block(c, b))
            return -1;
    }
    return 0;
}

/* Cutter compensation is resolved below before any preview is returned. */
static int compensate(Ctx *c);
static int compile(Ctx *c, const char *source, int initial_tool) {
    c->nb = c->ns = c->ni = c->expanded = c->depth = c->source_count = 0;
    c->position = pt(0, 0, 0);
    c->offset = pt(0,0,0);
    c->scale = 1;
    c->feed = c->rpm = NAN;
    c->motion = -1;
    c->plane = 17;
    c->blend_tolerance = 0.;
    c->absolute = true;
    c->spindle = false;
    c->selected = 0;
    c->active = initial_tool;
    c->comp = 40;
    c->exit_pending = false;
    if (read_source(c, source))
        return -1;
    long total;
    int height;
    for (int j = 0; j < c->ns; j++)
        if (c->subs[j].color != 2) {
            c->subs[j].color = 1;
            if (cost_range(c, c->subs[j].first, c->subs[j].last, 1, &c->subs[j].cost, &c->subs[j].height))
                return -1;
            c->subs[j].color = 2;
        }
    if (cost_range(c, 0, c->main_last, 0, &total, &height) || expand(c, 0, c->main_last))
        return -1;
    return compensate(c);
}
static V2 tangent(const Ins *i, bool end) {
    V2 v;
    if (i->type == I_LINE)
        v = sub2(xy(i->b), xy(i->a));
    else {
        Pt p = end ? i->b : i->a;
        v = (V2){-(p.y - i->cy), p.x - i->cx};
        if (i->cw) {
            v.x = -v.x;
            v.y = -v.y;
        }
    }
    double n = hypot(v.x, v.y);
    return (V2){v.x / n, v.y / n};
}
static double fraction(const Ins *i, V2 p, bool end) {
    double u;
    if (i->type == I_LINE) {
        V2 a = xy(i->a), v = sub2(xy(i->b), a), w = sub2(p, a);
        double n = dot(v, v);
        if (n <= 0)
            return NAN;
        u = dot(w, v) / n;
        if (fabs(cross(w, v)) > NP_EPS * fmax(1., sqrt(n)))
            return NAN;
    } else {
        double r = radius(i);
        if (fabs(hypot(p.x - i->cx, p.y - i->cy) - r) > NP_EPS * fmax(1., r))
            return NAN;
        if (dist2(p, xy(end ? i->b : i->a)) < NP_EPS)
            return end ? 1. : 0.;
        double a = atan2(p.y - i->cy, p.x - i->cx);
        u = positive_mod(i->cw ? angle(i) - a : a - angle(i), NP_TAU) / fabs(sweep(i));
    }
    return u >= -NP_EPS && u <= 1 + NP_EPS ? fmin(1., fmax(0., u)) : NAN;
}
static int circle_line(const Ins *circle, const Ins *line, V2 out[2]) {
    V2 a = xy(line->a), v = sub2(xy(line->b), a);
    double len = hypot(v.x, v.y);
    if (len <= NP_EPS)
        return 0;
    V2 u = {v.x / len, v.y / len};
    double along = (circle->cx - a.x) * u.x + (circle->cy - a.y) * u.y;
    V2 near = {a.x + along * u.x, a.y + along * u.y};
    double r = radius(circle), remaining = r * r - (near.x - circle->cx) * (near.x - circle->cx) -
                                           (near.y - circle->cy) * (near.y - circle->cy);
    if (remaining < -NP_EPS * fmax(1., r * r))
        return 0;
    double h = sqrt(fmax(0., remaining));
    out[0] = (V2){near.x - h * u.x, near.y - h * u.y};
    out[1] = (V2){near.x + h * u.x, near.y + h * u.y};
    return 2;
}
static int intersections(const Ins *a, const Ins *b, V2 out[2]) {
    if (a->type == I_LINE && b->type == I_LINE) {
        V2 p = xy(a->a), q = xy(b->a), u = sub2(xy(a->b), p), v = sub2(xy(b->b), q);
        double den = cross(u, v);
        if (fabs(den) <= NP_EPS * hypot(u.x, u.y) * hypot(v.x, v.y))
            return 0;
        double t = cross(sub2(q, p), v) / den;
        out[0] = (V2){p.x + t * u.x, p.y + t * u.y};
        return 1;
    }
    if (a->type == I_ARC && b->type == I_LINE)
        return circle_line(a, b, out);
    if (a->type == I_LINE && b->type == I_ARC)
        return circle_line(b, a, out);
    double dx = b->cx - a->cx, dy = b->cy - a->cy, d = hypot(dx, dy), ra = radius(a), rb = radius(b);
    if (d <= NP_EPS || d > ra + rb + NP_EPS || d < fabs(ra - rb) - NP_EPS)
        return 0;
    double along = (ra * ra - rb * rb + d * d) / (2 * d), h2 = ra * ra - along * along;
    if (h2 < -NP_EPS * fmax(1., ra * ra))
        return 0;
    double h = sqrt(fmax(0., h2)), ux = dx / d, uy = dy / d;
    V2 base = {a->cx + along * ux, a->cy + along * uy};
    out[0] = (V2){base.x + uy * h, base.y - ux * h};
    out[1] = (V2){base.x - uy * h, base.y + ux * h};
    return 2;
}
static double point_distance(V2 p, const Ins *i) {
    if (i->type == I_LINE) {
        V2 a = xy(i->a), v = sub2(xy(i->b), a);
        double n = dot(v, v);
        if (n <= NP_EPS * NP_EPS)
            return dist2(p, a);
        double t = fmin(1., fmax(0., dot(sub2(p, a), v) / n));
        return dist2(p, (V2){a.x + t * v.x, a.y + t * v.y});
    }
    double len = hypot(p.x - i->cx, p.y - i->cy), r = radius(i);
    if (len > NP_EPS) {
        V2 radial = {i->cx + (p.x - i->cx) * r / len, i->cy + (p.y - i->cy) * r / len};
        if (isfinite(fraction(i, radial, false)))
            return fabs(len - r);
    }
    return fmin(dist2(p, xy(i->a)), dist2(p, xy(i->b)));
}
static double curve_distance(const Ins *a, const Ins *b) {
    V2 pts[2];
    int n = intersections(a, b, pts);
    for (int k = 0; k < n; k++)
        if (isfinite(fraction(a, pts[k], false)) && isfinite(fraction(b, pts[k], false)))
            return 0.;
    double r = fmin(fmin(point_distance(xy(a->a), b), point_distance(xy(a->b), b)),
                    fmin(point_distance(xy(b->a), a), point_distance(xy(b->b), a)));
    if (a->type == I_LINE && b->type == I_LINE)
        return r;
    if (a->type == I_LINE || b->type == I_LINE) {
        const Ins *line = a->type == I_LINE ? a : b, *circle = a->type == I_ARC ? a : b;
        V2 t = tangent(line, false);
        for (int s = -1; s <= 1; s += 2) {
            V2 p = {circle->cx - s * t.y * radius(circle), circle->cy + s * t.x * radius(circle)};
            if (isfinite(fraction(circle, p, false)))
                r = fmin(r, point_distance(p, line));
        }
    } else {
        double dx = b->cx - a->cx, dy = b->cy - a->cy, d = hypot(dx, dy);
        if (d > NP_EPS)
            for (int sa = -1; sa <= 1; sa += 2) {
                V2 pa = {a->cx + sa * dx * radius(a) / d, a->cy + sa * dy * radius(a) / d};
                for (int sb = -1; sb <= 1; sb += 2) {
                    V2 pb = {b->cx + sb * dx * radius(b) / d, b->cy + sb * dy * radius(b) / d};
                    if (isfinite(fraction(a, pa, false)) && isfinite(fraction(b, pb, false)))
                        r = fmin(r, dist2(pa, pb));
                }
            }
    }
    return r;
}
static int clear_curve(Ctx *c, const Ins *a, const Ins *nominal, double r) {
    if (curve_distance(a, nominal) < r - fmax(1e-7, r * 1e-8))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_CONTOUR_GOUGE), "Radiuskorrektur würde die benachbarte Kontur verletzen; Anfahrt/Kontur ändern.");
    return 0;
}
static int offset_curve(Ctx *c, const Ins *nom, int side, double r, Ins *out) {
    *out = *nom;
    if (nom->type == I_LINE) {
        V2 t = tangent(nom, false);
        double dx = -side * r * t.y, dy = side * r * t.x;
        out->a.x += dx;
        out->a.y += dy;
        out->b.x += dx;
        out->b.y += dy;
    } else {
        double old = radius(nom), corrected = old + side * r * (nom->cw ? 1 : -1);
        if (corrected <= NP_EPS)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_RADIUS_SMALL), "Kreisradius ist für den gewählten Fräser zu klein.");
        double f = corrected / old;
        out->a.x = nom->cx + (nom->a.x - nom->cx) * f;
        out->a.y = nom->cy + (nom->a.y - nom->cy) * f;
        out->b.x = nom->cx + (nom->b.x - nom->cx) * f;
        out->b.y = nom->cy + (nom->b.y - nom->cy) * f;
    }
    return 0;
}
static void trim_start(Ins *i, V2 p) {
    i->a.x = p.x;
    i->a.y = p.y;
}
static void trim_end(Ins *i, V2 p) {
    i->b.x = p.x;
    i->b.y = p.y;
}
static int join_curve(Ctx *c, Ins *a, Ins *b, const Ins *na, const Ins *nb, int side, double r, bool entry,
                      Ins *connector, bool *has) {
    *has = false;
    c->line = nb->line;
    V2 pa = xy(a->b), pb = xy(b->a), t1 = tangent(a, true), t2 = tangent(b, false);
    double turn = atan2(cross(t1, t2), dot(t1, t2));
    if (fabs(fabs(turn) - NP_PI) < 1e-7)
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_REVERSAL), "Richtungsumkehr bei aktiver Radiuskorrektur ist nicht zulässig.");
    if (fabs(turn) < NP_EPS) {
        if (dist2(pa, pb) > 1e-6)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_TANGENT_AMBIGUOUS), "Tangentiale Konturen lassen sich nicht eindeutig verbinden.");
        trim_start(b, pa);
    } else if (side * turn > 0) {
        V2 pts[2], best = {0, 0};
        int n = intersections(a, b, pts), found = 0;
        double cost = DBL_MAX;
        for (int k = 0; k < n; k++) {
            double u = fraction(a, pts[k], true), v = fraction(b, pts[k], false);
            if (isfinite(u) && isfinite(v) && u > NP_EPS && v < 1 - NP_EPS) {
                double candidate = (1 - u) * length(a) + v * length(b);
                if (found && fabs(candidate - cost) < NP_EPS && dist2(best, pts[k]) > NP_EPS)
                    return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_INNER_AMBIGUOUS), "Innenecke besitzt mehrere gleichwertige Schnittpunkte.");
                if (candidate < cost) {
                    best = pts[k];
                    cost = candidate;
                    found = 1;
                }
            }
        }
        if (!found)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_INNER_TOO_TIGHT), "Innenecke ist für den Fräser zu eng oder eine Konturstrecke zu kurz.");
        trim_end(a, best);
        trim_start(b, best);
    } else {
        Pt vertex = nb->a;
        if (fabs(hypot(pa.x - vertex.x, pa.y - vertex.y) - r) > 1e-6 ||
            fabs(hypot(pb.x - vertex.x, pb.y - vertex.y) - r) > 1e-6)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_OUTER_JOIN), "Außenecke lässt sich nicht als Fräserradiusbogen verbinden.");
        if (dist2(pa, pb) <= NP_EPS)
            trim_start(b, pa);
        else {
            *connector = entry ? *na : *nb;
            connector->type = I_ARC;
            connector->a = pt(pa.x, pa.y, b->a.z);
            connector->b = b->a;
            connector->cx = vertex.x;
            connector->cy = vertex.y;
            connector->cw = turn < 0;
            *has = true;
        }
    }
    if (clear_curve(c, a, nb, r) || (*has && clear_curve(c, connector, nb, r)))
        return -1;
    if (!entry && (clear_curve(c, b, na, r) || (*has && clear_curve(c, connector, na, r))))
        return -1;
    return 0;
}
static int arc_entry(Ctx *c, const Ins *entry, Ins *following, const Ins *nom, double radius_value,
                     Ins *actual, Ins *prefix, bool *has) {
    *has = false;
    *actual = *entry;
    actual->b = pt(following->a.x, following->a.y, entry->b.z);
    double d = hypot(entry->a.x - following->cx, entry->a.y - following->cy), r = radius(following),
           tol = fmax(NP_EPS, r * 1e-10);
    c->line = entry->line;
    if (r < radius(nom)) {
        if (d > r + tol)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_INNER_ENTRY), "Anfahrt zum Innenkreis muss innerhalb des korrigierten Kreises beginnen.");
    } else {
        if (d < r - tol)
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_OUTER_ENTRY), "Anfahrt zum Außenkreis beginnt innerhalb der korrigierten Kreisbahn.");
        if (point_distance((V2){following->cx, following->cy}, actual) < r - tol) {
            if (d <= r + tol)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_TANGENT_SHORT), "Tangentiale Anfahrt zum Außenkreis ist zu kurz.");
            double alpha = atan2(entry->a.y - following->cy, entry->a.x - following->cx),
                   beta = acos(fmin(1., r / d)), best = DBL_MAX;
            bool found = false;
            for (int s = -1; s <= 1; s += 2) {
                double ang = alpha + s * beta;
                Pt p = pt(following->cx + r * cos(ang), following->cy + r * sin(ang), entry->b.z);
                Ins line = *entry;
                line.b = p;
                V2 t = {-sin(ang), cos(ang)};
                if (following->cw) {
                    t.x = -t.x;
                    t.y = -t.y;
                }
                if (dot(tangent(&line, false), t) < 1 - 1e-7)
                    continue;
                Ins arc = *entry;
                arc.type = I_ARC;
                arc.a = pt(p.x, p.y, following->a.z);
                arc.b = following->a;
                arc.cx = following->cx;
                arc.cy = following->cy;
                arc.cw = following->cw;
                double sw = fabs(sweep(&arc));
                if (sw < NP_PI - NP_EPS && sw < best) {
                    *actual = line;
                    *prefix = arc;
                    best = sw;
                    found = true;
                }
            }
            if (!found)
                return fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_ENTRY_AMBIGUOUS), "Keine eindeutige kurze tangentiale Anfahrt zum Außenkreis.");
            *has = true;
        }
    }
    if (clear_curve(c, actual, nom, radius_value) || (*has && clear_curve(c, prefix, nom, radius_value)))
        return -1;
    return 0;
}
static int append_out(Ctx *c, Ins *out, int *n, Ins i) {
    if (*n >= NP_MAX_BLOCKS)
        return fail(c, nc_limit(c,PIPNC_DIAG_NC_COMPENSATED_INSTRUCTION_LIMIT,*n+1,NP_MAX_BLOCKS), "Mehr als %d Anweisungen nach Radiuskorrektur.", NP_MAX_BLOCKS);
    out[(*n)++] = i;
    return 0;
}
static int active_run(Ctx *c, const Ins *items, int count, const Ins *mode, Pt *current, Ins *out, int *no) {
    Ins *actual = calloc((size_t)count, sizeof(Ins)), *before = calloc((size_t)count, sizeof(Ins));
    bool *used = calloc((size_t)count, sizeof(bool)), *prefix = calloc((size_t)count, sizeof(bool));
    int *indices = calloc((size_t)count, sizeof(int));
    int result = -1, nxy = 0;
    if (!actual || !before || !used || !prefix || !indices) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY), "Nicht genügend Speicher.");
        goto done;
    }
    for (int j = 0; j < count; j++) {
        program_cooperate();
        const Ins *i = &items[j];
        c->line = i->line;
        if (i->type == I_TOOL) {
            fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_TOOL_CHANGE), "Werkzeugwechsel erfordert zuvor G40 und gültige Abfahrt.");
            goto done;
        }
        if (!ismove(i))
            continue;
        if (fmax(fmax(fabs(i->a.x), fabs(i->a.y)), fmax(fabs(i->b.x), fabs(i->b.y))) > 1e9 ||
            fmax(fabs(i->a.z), fabs(i->b.z)) > 1e9 ||
            (i->type == I_ARC && fmax(radius(i), fmax(fabs(i->cx), fabs(i->cy))) > 1e9)) {
            fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_COORDINATE_RANGE), "Koordinatenbereich für Radiuskorrektur überschritten.");
            goto done;
        }
        if (i->type == I_ARC || dist2(xy(i->a), xy(i->b)) > NP_EPS) {
            if (fabs(i->a.z - i->b.z) > NP_EPS) {
                fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_PLANAR_CONTOUR), "Aktive Radiuskorrektur unterstützt ebene X/Y-Konturen und separate Z-Fahrten.");
                goto done;
            }
            indices[nxy++] = j;
        }
    }
    c->line = mode->line;
    if (nxy < 2) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_ENTRY_REQUIRED), "G41/G42 benötigt eine lineare X/Y-Anfahrt und folgende Konturbewegung.");
        goto done;
    }
    int first = indices[0];
    const Ins *entry = &items[first];
    c->line = entry->line;
    if (entry->type != I_LINE) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_ENTRY_LINEAR), "Erste Bewegung mit G41/G42 muss eine lineare X/Y-Anfahrt sein.");
        goto done;
    }
    double len = dist2(xy(entry->a), xy(entry->b)), r = mode->radius;
    if (len <= r + NP_EPS) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_ENTRY_SHORT), "Lineare Anfahrt muss länger als der Fräserradius sein.");
        goto done;
    }
    int side = mode->mode == 41 ? 1 : -1;
    V2 t = {(entry->b.x - entry->a.x) / len, (entry->b.y - entry->a.y) / len},
       normal = {-t.y * side, t.x * side};
    double along = r * r / len, sideways = r * sqrt(fmax(0., len * len - r * r)) / len;
    actual[first] = *entry;
    actual[first].a = pt(current->x, current->y, entry->a.z);
    actual[first].b = pt(entry->b.x - t.x * along + normal.x * sideways,
                         entry->b.y - t.y * along + normal.y * sideways, entry->b.z);
    used[first] = true;
    for (int k = 1; k < nxy; k++) {
        program_cooperate();
        int j = indices[k];
        if (offset_curve(c, &items[j], side, r, &actual[j]))
            goto done;
        used[j] = true;
    }
    int next = indices[1];
    if (items[next].type == I_ARC) {
        Ins adapted = *entry;
        adapted.a = pt(current->x, current->y, entry->a.z);
        if (arc_entry(c, &adapted, &actual[next], &items[next], r, &actual[first], &before[next],
                      &prefix[next]))
            goto done;
    } else if (join_curve(c, &actual[first], &actual[next], entry, &items[next], side, r, true, &before[next],
                          &prefix[next]))
        goto done;
    for (int k = 1; k < nxy - 1; k++) {
        program_cooperate();
        int a = indices[k], b = indices[k + 1];
        if (join_curve(c, &actual[a], &actual[b], &items[a], &items[b], side, r, false, &before[b],
                       &prefix[b]))
            goto done;
    }
    for (int j = 0; j < count; j++) {
        program_cooperate();
        if (used[j]) {
            if (prefix[j] && append_out(c, out, no, before[j]))
                goto done;
            if (append_out(c, out, no, actual[j]))
                goto done;
            *current = actual[j].b;
        } else if (items[j].type == I_LINE) {
            Ins z = items[j];
            z.a = *current;
            z.b = pt(current->x, current->y, z.b.z);
            if (append_out(c, out, no, z))
                goto done;
            *current = z.b;
        } else if (append_out(c, out, no, items[j]))
            goto done;
    }
    result = 0;
done:
    free(actual);
    free(before);
    free(used);
    free(prefix);
    free(indices);
    return result;
}
static int compensate(Ctx *c) {
    bool needed = false;
    for (int j = 0; j < c->ni; j++) {
        program_cooperate();
        needed |= c->ins[j].type == I_COMP && c->ins[j].mode != 40;
    }
    if (!needed)
        return 0;
    Ins *out = calloc(NP_MAX_BLOCKS, sizeof(Ins));
    if (!out)
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY), "Nicht genügend Speicher.");
    int n = 0, start = 0;
    bool active = false, departure = false;
    Ins mode = {0};
    double depart_radius = 0;
    Pt current = pt(0, 0, 0);
    int result = -1;
    for (int j = 0; j < c->ni; j++) {
        program_cooperate();
        Ins i = c->ins[j];
        c->line = i.line;
        if (i.type == I_COMP) {
            if (i.mode == 41 || i.mode == 42) {
                if (active || departure) {
                    fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_ACTIVE_AT_END), "Radiuskorrektur ist aktiv oder G40-Abfahrt fehlt.");
                    goto done;
                }
                active = true;
                mode = i;
                start = j + 1;
                if (append_out(c, out, &n, i))
                    goto done;
            } else {
                if (active) {
                    if (active_run(c, c->ins + start, j - start, &mode, &current, out, &n))
                        goto done;
                    departure = true;
                    depart_radius = mode.radius;
                    active = false;
                }
                if (append_out(c, out, &n, i))
                    goto done;
            }
        } else if (active)
            continue;
        else if (departure && ismove(&i)) {
            double d = dist2(xy(i.a), xy(i.b));
            if (i.type == I_LINE && d <= NP_EPS) {
                i.a = current;
                i.b = pt(current.x, current.y, i.b.z);
            } else {
                if (i.type != I_LINE || fabs(i.a.z - i.b.z) > NP_EPS || d <= 2 * depart_radius + NP_EPS ||
                    dist2(xy(current), xy(i.b)) <= 2 * depart_radius + NP_EPS) {
                    fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_DEPARTURE_SHORT), "Nach G40 ist eine lineare X/Y-Abfahrt länger als der Fräserdurchmesser "
                            "erforderlich.");
                    goto done;
                }
                i.a = current;
                departure = false;
            }
            if (append_out(c, out, &n, i))
                goto done;
            current = i.b;
        } else {
            if (departure && i.type == I_TOOL) {
                fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_TOOL_CHANGE), "Werkzeugwechsel erst nach gültiger G40-Abfahrt.");
                goto done;
            }
            if (append_out(c, out, &n, i))
                goto done;
            if (ismove(&i))
                current = i.b;
        }
    }
    if (active && active_run(c, c->ins + start, c->ni - start, &mode, &current, out, &n))
        goto done;
    if (departure) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_EXIT_REQUIRED), "G40 benötigt vor Programmende eine lineare X/Y-Abfahrt.");
        goto done;
    }
    current = pt(0, 0, 0);
    for (int j = 0; j < n; j++) {
        program_cooperate();
        if (ismove(&out[j])) {
            if (distance(current, out[j].a) > 1e-6) {
                c->line = out[j].line;
                fail(c, nc_diag(c,PIPNC_DIAG_NC_COMPENSATION_DISCONTINUOUS), "Radiuskorrektur würde eine unstetige Werkzeugbahn erzeugen.");
                goto done;
            }
            current = out[j].b;
        }
    }
    memcpy(c->ins, out, (size_t)n * sizeof(Ins));
    c->ni = n;
    result = 0;
done:
    free(out);
    return result;
}
static cJSON *tool_row(Ctx *c, int number) {
    const cJSON *r = number > 0 && number < 10000 ? c->rows[number] : NULL;
    if (!r)
        return NULL;
    cJSON *out = cJSON_CreateObject();
    if(!out||!cJSON_AddNumberToObject(out,"number",number)){cJSON_Delete(out);return NULL;}
    const char *name = str(r, "name");
    char n[321];
    size_t used = 0;
    unsigned characters = 0;
    if (name) {
        while (name[used] && used < sizeof(n) - 1) {
            if (((unsigned char)name[used] & 0xc0) != 0x80 && characters++ == 80)
                break;
            n[used] = name[used];
            used++;
        }
    }
    n[used] = 0;
    if(!cJSON_AddStringToObject(out,"name",n)||
       !cJSON_AddNumberToObject(out,"diameter",num(r,"diameter",0))||
       !cJSON_AddNumberToObject(out,"diameter_correction",num(r,"diameter_correction",0))||
       !cJSON_AddNumberToObject(out,"effective_diameter",c->diameters[number])){cJSON_Delete(out);return NULL;}
    return out;
}
static int load_tools(Ctx *c, const cJSON *table) {
    if (!table)
        return 0;
    const cJSON *rows = get(table, "tools");
    if (!cJSON_IsObject(table) || !cJSON_IsArray(rows) || cJSON_GetArraySize(rows) > 200)
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOLS_SNAPSHOT_INVALID), "Ungültiger Werkzeugtabellen-Snapshot.");
    const cJSON *r;
    cJSON_ArrayForEach(r, rows) {
        program_cooperate();
        if (!cJSON_IsObject(r) || !validnum(get(r, "number")))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_ENTRY_INVALID), "Ungültiger Werkzeugeintrag.");
        int n = integer(c, num(r, "number", NAN), "Werkzeugnummer","tool.number", 1, 9999);
        if (n < 0)
            return -1;
        if (c->rows[n])
            return fail(c, nc_value(c,PIPNC_DIAG_NC_TOOL_NUMBER_DUPLICATE,"tool.number",n), "Doppelte Werkzeugnummer.");
        double d = num(r, "diameter", NAN), corr = num(r, "diameter_correction", NAN), eff = d + corr;
        if (!isfinite(d) || !isfinite(corr) || !isfinite(eff) || eff < .001 || eff > 1000)
            return fail(c, nc_range(c,PIPNC_DIAG_NC_TOOL_DIAMETER_RANGE,"tool.effective_diameter",eff,.001,1000), "Wirksamer Werkzeugdurchmesser außerhalb 0,001…1000 mm.");
        c->diameters[n] = eff;
        c->rows[n] = r;
    }
    return 0;
}
static int selected_tool(Ctx *c, const cJSON *data, const cJSON *table) {
    const cJSON *v = get(data, "tool_number");
    if (!v) {
        if (get(data, "tool_revision"))
            return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_REVISION_REQUIRES_NUMBER), "Werkzeugrevision benötigt eine Werkzeugnummer.");
        return 0;
    }
    if (!validnum(v))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_NUMBER_INTEGER), "Werkzeugnummer muss ganzzahlig sein.");
    int n = integer(c, v->valuedouble, "Werkzeugnummer","tool_number", 1, 9999);
    if (n < 0)
        return -1;
    const char *rev = str(data, "tool_revision"), *saved = str(table, "revision");
    if (!table || !rev || !saved || strcmp(rev, saved))
        return fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_REVISION_CHANGED), "Werkzeugtabelle wurde geändert. Bitte neu laden und Bahn erneut prüfen.");
    if (!c->rows[n])
        return fail(c, nc_value(c,PIPNC_DIAG_NC_TOOL_MISSING,"tool_number",n), "Werkzeug T%d ist nicht in der Tabelle vorhanden.", n);
    return n;
}
static cJSON *calls_json(const Ins *i) {
    cJSON *a=cJSON_CreateArray();if(!a)return NULL;
    for(int k=0;k<i->ncalls;k++)if(!ir_put(a,NULL,cJSON_CreateNumber(i->calls[k]))){cJSON_Delete(a);return NULL;}
    return a;
}
/* One encoder owns the legacy analytic identity and the optional JSON export.
 * Literal keys avoid detached-child leaks if a key-copy allocation fails. */
static bool ir_number(cJSON *o,const char *key,double v){return ir_put(o,key,isfinite(v)?cJSON_CreateNumber(v):cJSON_CreateNull());}
static cJSON *ir_point(Pt p){
    cJSON *o=cJSON_CreateArray();if(!o)return NULL;
    if(ir_number(o,NULL,p.x)&&ir_number(o,NULL,p.y)&&ir_number(o,NULL,p.z))return o;
    cJSON_Delete(o);return NULL;
}
static cJSON *analytic_block(Ctx *c,const Ins *i,unsigned index,unsigned occurrence,unsigned count){
    cJSON *b=cJSON_CreateObject(),*calls=cJSON_CreateArray();
    if(!b||!calls){cJSON_Delete(b);cJSON_Delete(calls);return NULL;}
    for(int n=0;n<i->ncalls;n++)if(!ir_number(calls,NULL,i->calls[n])){cJSON_Delete(calls);cJSON_Delete(b);return NULL;}
    if(!ir_number(b,"index",index)||!ir_number(b,"source_line",i->line)){cJSON_Delete(calls);goto bad;}
    if(!ir_put(b,"source_calls",calls))goto bad;
    if(!ir_number(b,"source_occurrence",occurrence)||!ir_number(b,"source_count",count))goto bad;
    const char *type=i->type==I_LINE?"line":i->type==I_ARC?"arc":i->type==I_DWELL?"dwell":
        i->type==I_SPINDLE?"spindle":i->type==I_COOLANT?"coolant":i->type==I_STOP?"program_stop":
        i->type==I_COMP?"compensation":i->type==I_TOOL?"tool_change":"tool_select";
    if(!ir_put(b,"type",cJSON_CreateString(type)))goto bad;
    if(ismove(i)){
        if(!ir_put(b,"start",ir_point(i->a))||!ir_put(b,"end",ir_point(i->b))||
           !ir_put(b,"rapid",cJSON_CreateBool(i->rapid))||!ir_number(b,"feed",i->feed))goto bad;
        if(i->blend_tolerance>0&&!ir_number(b,"blend_tolerance_mm",i->blend_tolerance))goto bad;
        if(i->type==I_ARC){
            cJSON *centre=cJSON_CreateArray();if(!centre)goto bad;
            if(!ir_number(centre,NULL,i->cx)||!ir_number(centre,NULL,i->cy)){cJSON_Delete(centre);goto bad;}
            if(!ir_put(b,"centre",centre))goto bad;
            if((i->plane==18||i->plane==19)&&!ir_number(b,"plane",i->plane))goto bad;
            if(!ir_put(b,"clockwise",cJSON_CreateBool(i->cw)))goto bad;
        }
    }else if(i->type==I_DWELL){if(!ir_number(b,"seconds",i->seconds))goto bad;}
    else if(i->type==I_SPINDLE){if(!ir_put(b,"enabled",cJSON_CreateBool(i->enabled))||!ir_number(b,"rpm",i->rpm))goto bad;}
    else if(i->type==I_COOLANT){if(!ir_put(b,"enabled",cJSON_CreateBool(i->enabled)))goto bad;}
    else if(i->type==I_STOP){if(!ir_number(b,"code",0))goto bad;}
    else if(i->type==I_COMP){
        if(!ir_number(b,"mode",i->mode)||!ir_number(b,"radius",i->radius)||
           !ir_put(b,"tool_number",i->tool?cJSON_CreateNumber(i->tool):cJSON_CreateNull()))goto bad;
    }else{
        if(!ir_number(b,"tool_number",i->tool))goto bad;
        if(i->type==I_TOOL){
            cJSON *tool=c->rows[i->tool]?tool_row(c,i->tool):cJSON_CreateNull();
            if(tool&&cJSON_IsObject(tool)&&cJSON_GetArraySize(tool)!=5){cJSON_Delete(tool);goto bad;}
            if(!ir_put(b,"tool",tool))goto bad;
        }
    }
    return b;
bad:cJSON_Delete(b);return NULL;
}
static bool duration_note(Ctx *c,cJSON *notes,cJSON *codes,uint32_t id,const char *legacy) {
    if(!c->diagnostic)return ir_put(notes,NULL,cJSON_CreateString(legacy));
    PipNcDiagnostic *d=nc_diag(c,id);return ir_put(codes,NULL,pipnc_diagnostic_json(d));
}
static cJSON *duration_json(Ctx *c, const cJSON *profile) {
    double maximum = num(profile, "max_speed", NAN), accel = num(profile, "acceleration", NAN);
    if (maximum <= 0)
        maximum = NAN;
    if (accel <= 0)
        accel = NAN;
    double feed = 0, rapid = 0, dwell = 0, stop = 0;
    int unknownf = 0, unknownr = 0, changes = 0, manual_stops = 0, limited = 0, moves = 0;
    for (int j = 0; j < c->ni; j++) {
        program_cooperate();
        Ins *i = &c->ins[j];
        if (i->type == I_TOOL)
            changes++;
        else if (i->type == I_STOP)
            manual_stops++;
        else if (i->type == I_DWELL)
            dwell += i->seconds;
        else if (ismove(i)) {
            double len = length(i);
            if (len == 0)
                continue;
            moves++;
            double speed = i->rapid ? maximum : i->feed / 60.;
            if (!i->rapid && isfinite(maximum) && speed > maximum) {
                speed = maximum;
                limited++;
            }
            double seconds = len / speed;
            if (!isfinite(speed) || speed <= 0 || !isfinite(seconds)) {
                if (i->rapid)
                    unknownr++;
                else
                    unknownf++;
                continue;
            }
            if (i->rapid)
                rapid += seconds;
            else
                feed += seconds;
            if (isfinite(accel)) {
                double rd = speed * speed / accel;
                stop += len < rd ? 2 * sqrt(len / accel) : seconds + speed / accel;
            }
        }
    }
    int unknown = unknownf + unknownr;
    cJSON *out = cJSON_CreateObject();
    if(!out||!cJSON_AddStringToObject(out,"model","constant_speed"))goto bad;
    if(!addnum(out, "total_seconds", unknown ? NAN : feed + rapid + dwell))goto bad;
    if(!addnum(out, "known_seconds", feed + rapid + dwell))goto bad;
    if(!addnum(out, "feed_seconds", unknownf ? NAN : feed))goto bad;
    if(!addnum(out, "rapid_seconds", unknownr ? NAN : rapid))goto bad;
    if(!addnum(out, "dwell_seconds", dwell))goto bad;
    if(!addnum(out, "unknown_motion_count", unknown))goto bad;
    if(!addnum(out, "manual_tool_changes", changes))goto bad;
    if (manual_stops)
        if(!addnum(out, "manual_stops", manual_stops))goto bad;
    if(!addnum(out, "feed_limited_count", limited))goto bad;
    if(!addnum(out, "machine_speed_limit_mm_s", maximum))goto bad;
    if(!addnum(out, "rapid_speed_mm_s", maximum))goto bad;
    if(!addnum(out, "acceleration_mm_s2", accel))goto bad;
    if(!addnum(out, "exact_stop_seconds", !unknown && (isfinite(accel) || !moves) ? stop + dwell : NAN))goto bad;
    cJSON *notes=cJSON_AddArrayToObject(out,"notes"),*codes=NULL;
    if(!notes)goto bad;
    if(c->diagnostic){codes=cJSON_AddArrayToObject(out,"note_codes");if(!codes)goto bad;}
    if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_NOMINAL_TIME,"Nominelle Fahr- und Verweilzeit ohne Rampen und Bedienpausen; keine gemessene Laufzeit."))goto bad;
    if(!isfinite(maximum) && moves)if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_SPEED_UNKNOWN,"Aktives Maximaltempo fehlt; Eilgangzeiten sind gegebenenfalls unbekannt, Vorschübe nicht begrenzt."))goto bad;
    if(limited)if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_FEED_LIMITED,"Vorschübe oberhalb des aktiven Maximaltempos sind für die Schätzung begrenzt."))goto bad;
    if(unknown)if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_TIME_INCOMPLETE,"Bewegungen mit unbekanntem Tempo oder nicht darstellbarer Zeit fehlen in der Teilzeit."))goto bad;
    if(changes)if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_TOOL_CHANGE_TIME,"Manuelle Werkzeugwechsel haben keine bekannte Dauer und sind nicht eingerechnet."))goto bad;
    if(manual_stops)if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_PROGRAM_STOP_TIME,"M0-Bedienpausen haben keine bekannte Dauer und sind nicht eingerechnet."))goto bad;
    if(!unknown && (isfinite(accel) || !moves) && moves)if(!duration_note(c,notes,codes,PIPNC_DIAG_NC_NOTE_EXACT_STOP_MODEL,"Zusatzmodell: Halt an jeder Bahnanweisung mit aktiver Beschleunigung; ohne Kurven- und Übergangsplanung."))goto bad;
    return out;
bad:cJSON_Delete(out);return NULL;
}
static void include_point(Pt p, Pt *lo, Pt *hi) {
    lo->x = fmin(lo->x, p.x);
    lo->y = fmin(lo->y, p.y);
    lo->z = fmin(lo->z, p.z);
    hi->x = fmax(hi->x, p.x);
    hi->y = fmax(hi->y, p.y);
    hi->z = fmax(hi->z, p.z);
}
static double drawing_parts(const Ins *i) {
    double parts=fmax(1.,ceil(length(i)/2.));
    if(i->type==I_ARC) {
        const double step=4.*asin(sqrt(fmin(1.,.05/(2.*radius(i)))));
        if(!isfinite(step) || step<=0.)return NAN;
        parts=fmax(parts,ceil(fabs(sweep(i))/step));
    }
    return parts;
}
static cJSON *preview(Ctx *c, const char *source, int tool, double diameter, const cJSON *table,
                      const cJSON *profile, cJSON *centres) {
    cJSON *result = cJSON_CreateObject(), *p = cJSON_CreateObject(), *blocks = cJSON_CreateArray(),
          *segments = cJSON_CreateArray(), *diams = cJSON_CreateArray(), *indices = cJSON_CreateArray();
    cJSON *selected = tool ? tool_row(c, tool) : cJSON_CreateNull();
    if (!centres)
        centres = cJSON_CreateArray();
    if (!result || !p || !blocks || !segments || !diams || !indices || !selected || !centres ||
        !cJSON_AddStringToObject(result, "source", source)) {
        cJSON_Delete(result);
        cJSON_Delete(p);
        cJSON_Delete(blocks);
        cJSON_Delete(segments);
        cJSON_Delete(diams);
        cJSON_Delete(indices);
        cJSON_Delete(selected);
        cJSON_Delete(centres);
        fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY), "Nicht genügend Speicher.");
        return NULL;
    }
    /* Every node exists before ownership transfer. These literal keys need no
     * allocation: a key-copy OOM must never orphan a detached preview subtree. */
    cJSON_AddItemToObjectCS(result, "tool", selected);
    cJSON_AddItemToObjectCS(result, "preview", p);
    cJSON_AddItemToObjectCS(p, "blocks", blocks);
    cJSON_AddItemToObjectCS(p, "segments", segments);
    cJSON_AddItemToObjectCS(p, "segment_tool_diameters", diams);
    cJSON_AddItemToObjectCS(p, "segment_instruction_indices", indices);
    cJSON_AddItemToObjectCS(p, "centres", centres);
    Pt low = pt(0, 0, 0), high = low, end = low;
    int moves = 0, ns = 0;
    int drawing_moves=0,max_line=0;
    double requested_parts=0.;
    int *line_counts=NULL,*line_seen=NULL;
    for(int j=0;j<c->ni;j++) {
        program_cooperate();
        max_line=max_line>c->ins[j].line?max_line:c->ins[j].line;
        if(ismove(&c->ins[j])) {
            double parts=drawing_parts(&c->ins[j]);
            if(!isfinite(parts) || parts<1. || !isfinite(requested_parts+parts)) {
                fail(c, nc_diag(c,PIPNC_DIAG_NC_DRAWING_NONFINITE),"Darstellungsgeometrie ist nicht endlich.");goto bad;
            }
            requested_parts+=parts;drawing_moves++;
        }
    }
    if(drawing_moves>NP_MAX_SEGMENTS || max_line<0 || max_line>NP_MAX_SOURCE) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_DRAWING_INSTRUCTION_LIMIT),"Vorschau überschreitet das begrenzte Anweisungslimit.");goto bad;
    }
    line_counts=calloc((size_t)max_line+1,sizeof(*line_counts));
    line_seen=calloc((size_t)max_line+1,sizeof(*line_seen));
    if(!line_counts || !line_seen) {fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY),"Nicht genügend Speicher.");goto bad;}
    for(int j=0;j<c->ni;j++){program_cooperate();line_counts[c->ins[j].line]++;}
    /* Dense long NC files retain every analytical block. Reserve transport
     * space for those exact blocks instead of spending it on drawing chords. */
    const int drawing_budget=drawing_moves>4096?NP_LARGE_DRAWING_BUDGET:NP_MAX_SEGMENTS;
    const bool simplified=requested_parts>drawing_budget;
    const double drawing_scale=simplified?(drawing_budget-drawing_moves)/(requested_parts-drawing_moves):1.;
    double total_length = 0, active_diameter = tool ? c->diameters[tool] : diameter,
           initial_diameter = active_diameter;
    for (int j = 0; j < c->ni; j++) {
        program_cooperate();
        Ins *i = &c->ins[j];
        c->line = i->line;
        cJSON *b = analytic_block(c,i,(unsigned)j+1,(unsigned)++line_seen[i->line],(unsigned)line_counts[i->line]);
        if (!b) {fail(c, nc_diag(c,PIPNC_DIAG_NC_ANALYTIC_BLOCK_MEMORY),"Nicht genügend Speicher für den analytischen Programmblock.");goto bad;}
        if(!ir_put(blocks,NULL,b))goto oom;
        if (ismove(i)) {
            moves++;
            double len = length(i);
            total_length += len;
            end = i->b;
            include_point(i->a, &low, &high);
            include_point(i->b, &low, &high);
            const double ideal=drawing_parts(i);
            int n=simplified?1+(int)floor((ideal-1.)*drawing_scale):(int)ideal;
            if (i->type == I_ARC) {
                double sw = fabs(sweep(i));
                for (int k = 0; k < 4; k++) {
                    double ang = k * NP_PI / 2.,
                           travel = positive_mod(i->cw ? angle(i) - ang : ang - angle(i), NP_TAU),
                           t = travel / sw;
                    if (t > 0 && t < 1)
                        include_point(curve_point(i, t), &low, &high);
                }
            }
            if (ns + n > NP_MAX_SEGMENTS) {
                fail(c, nc_limit(c,PIPNC_DIAG_NC_DRAWING_SEGMENT_LIMIT,ns+n,NP_MAX_SEGMENTS), "Bahn überschreitet das Limit von %d Segmenten.", NP_MAX_SEGMENTS);
                goto bad;
            }
            Pt previous = i->a;
            for (int k = 1; k <= n; k++) {
                program_cooperate();
                Pt next = curve_point(i, (double)k / n);
                cJSON *s = cJSON_CreateArray();
                if(!s||!ir_put(segments,NULL,s))goto oom;
                double values[] = {previous.x, previous.y, previous.z, next.x, next.y, next.z};
                for (int a = 0; a < 6; a++)
                    if(!ir_put(s,NULL,cJSON_CreateNumber(values[a])))goto oom;
                if(!ir_put(s,NULL,cJSON_CreateBool(i->rapid)))goto oom;
                if(!ir_put(s,NULL,cJSON_CreateNumber(i->line)))goto oom;
                if(!ir_put(s,NULL,calls_json(i)))goto oom;
                if(!ir_put(diams,NULL,isfinite(active_diameter)?cJSON_CreateNumber(active_diameter):cJSON_CreateNull())||
                   !ir_put(indices,NULL,cJSON_CreateNumber(j+1)))goto oom;
                previous = next;
                ns++;
            }
        } else if(i->type==I_TOOL)active_diameter=c->diameters[i->tool]>0?c->diameters[i->tool]:NAN;
    }
    if(!ir_put(p,"start",point(pt(0,0,0)))||!ir_put(p,"end",point(end)))goto oom;
    cJSON *bounds=cJSON_AddObjectToObject(p,"bounds");
    if(!bounds||!ir_put(bounds,"low",point(low))||!ir_put(bounds,"high",point(high)))goto oom;
    if(!addnum(p, "tool_diameter", initial_diameter))goto oom;
    if(!addbool(p, "call_source_mapping", true))goto oom;
    if(!addnum(p, "move_count", moves))goto oom;
    if(!addnum(p, "segment_count", ns))goto oom;
    if(!addnum(p, "event_count", c->ni - moves))goto oom;
    if(!addnum(p, "instruction_count", c->ni))goto oom;
    if(!addnum(p, "length_mm", total_length))goto oom;
    if(simplified) {
        if(!addbool(p,"drawing_simplified",true))goto oom;
        if(!addnum(p,"drawing_requested_segments",requested_parts))goto oom;
        if(c->diagnostic){
            PipNcDiagnostic *d=nc_diag(c,PIPNC_DIAG_NC_NOTE_DRAWING_SIMPLIFIED);
            if(!ir_put(p,"drawing_message",pipnc_diagnostic_json(d)))goto oom;
        }else if(!cJSON_AddStringToObject(p,"drawing_note","Vereinfachte Darstellung; analytische G-Code-Bahnen unverändert."))goto oom;
    }
    if(!ir_put(p,"duration_estimate",duration_json(c,profile)))goto oom;
    cJSON *identity = cJSON_CreateObject();
    bool identity_ok=identity&&cJSON_AddStringToObject(identity,"source",source);
    /* Hash the same canonical values without a second complete block tree.
     * References retain ownership in the result and bound MCU peak memory. */
    identity_ok=identity_ok&&ir_reference(identity,"resolved_blocks",blocks);
    if (table)
        identity_ok=identity_ok&&ir_reference(identity,"tools",table);
    if (profile)
        identity_ok=identity_ok&&ir_reference(identity,"profile",profile);
    identity_ok=identity_ok&&cJSON_AddNumberToObject(identity,"initial_tool",tool)&&addnum(identity,"preview_tool_diameter",diameter);
    char *raw=identity_ok?native_program_json_print(identity):NULL;
    cJSON_Delete(identity);
    if (!raw) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY), "Nicht genügend Speicher.");
        goto bad;
    }
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256((const unsigned char *)raw, strlen(raw), digest);
    cJSON_free(raw);
    char hash[65];
    for (int k = 0; k < SHA256_DIGEST_LENGTH; k++)
        snprintf(hash + k * 2, 3, "%02x", digest[k]);
    hash[64] = 0;
    if(!cJSON_AddStringToObject(p,"document_key",hash))goto oom;
    free(line_counts);free(line_seen);
    return result;
oom:
    fail(c,nc_diag(c,PIPNC_DIAG_NC_MEMORY),"Nicht genügend Speicher.");
bad:
    free(line_counts);free(line_seen);
    cJSON_Delete(result);
    return NULL;
}
static int buf_add(Buf *b, const char *fmt, ...) {
    program_cooperate();
    if (b->bad)
        return -1;
    va_list ap, copy;
    va_start(ap, fmt);
    va_copy(copy, ap);
    int count = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (count < 0 || b->n + (size_t)count > NP_MAX_SOURCE) {
        va_end(ap);
        b->bad = true;
        if(b->diagnostic&&!b->diagnostic->id)*b->diagnostic=*(count<0?nc_diag(b->context,PIPNC_DIAG_NC_GENERATED_FORMAT):nc_limit(b->context,PIPNC_DIAG_NC_GENERATED_SOURCE_LIMIT,(int64_t)b->n+count,NP_MAX_SOURCE));
        return -1;
    }
    size_t need = b->n + (size_t)count + 1;
    if (need > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        while (cap < need)
            cap *= 2;
        char *p = realloc(b->s, cap);
        if (!p) {
            va_end(ap);
            b->bad = true;
            if(b->diagnostic&&!b->diagnostic->id)*b->diagnostic=*nc_diag(b->context,PIPNC_DIAG_NC_MEMORY);
            return -1;
        }
        b->s = p;
        b->cap = cap;
    }
    vsnprintf(b->s + b->n, b->cap - b->n, fmt, ap);
    va_end(ap);
    b->n += (size_t)count;
    return 0;
}
static void fmt_coord(char out[384], double v) {
    if (v == 0) {
        strcpy(out, "0");
        return;
    }
    snprintf(out, 384, "%.9f", v);
    char *p = out + strlen(out) - 1;
    while (p > out && *p == '0')
        *p-- = 0;
    if (p > out && *p == '.')
        *p = 0;
}
typedef struct {
    Buf body;
    double co, si;
    V2 current;
} Generator;
static V2 world(Generator *g, V2 p) {
    return (V2){p.x * g->co - p.y * g->si, p.x * g->si + p.y * g->co};
}
static int go(Generator *g, V2 p, double z, double feed, bool arc, V2 centre) {
    V2 xy0 = world(g, p);
    char x[384], y[384], zs[384], f[384], is[384], js[384];
    fmt_coord(x, xy0.x);
    fmt_coord(y, xy0.y);
    fmt_coord(zs, z);
    fmt_coord(f, feed);
    if (buf_add(&g->body, "G%d X%s Y%s Z%s F%s", arc ? 2 : 1, x, y, zs, f))
        return -1;
    if (arc) {
        V2 c = world(g, centre);
        fmt_coord(is, c.x - g->current.x);
        fmt_coord(js, c.y - g->current.y);
        if (buf_add(&g->body, " I%s J%s", is, js))
            return -1;
    }
    if (buf_add(&g->body, "\n"))
        return -1;
    g->current = xy0;
    return 0;
}
static int outline(Generator *g, double a, double b, double r, double z0, double z1, double feed) {
    V2 first = {a - r, -b}, ends[] = {{-a + r, -b}, {-a, -b + r}, {-a, b - r}, {-a + r, b},
                                      {a - r, b},   {a, b - r},   {a, -b + r}, {a - r, -b}},
       centres[] = {{0, 0}, {-a + r, -b + r}, {0, 0}, {-a + r, b - r},
                    {0, 0}, {a - r, b - r},   {0, 0}, {a - r, -b + r}};
    double lengths[8], total = 0, done = 0;
    V2 previous = first;
    for (int k = 0; k < 8; k++) {
        lengths[k] = (k % 2 && r > 0) ? NP_PI * r / 2 : dist2(previous, ends[k]);
        total += lengths[k];
        previous = ends[k];
    }
    if (go(g, first, z0, feed, false, (V2){0, 0}))
        return -1;
    for (int k = 0; k < 8; k++) {
        if (lengths[k] == 0)
            continue;
        done += lengths[k];
        if (go(g, ends[k], z0 + (z1 - z0) * done / total, feed, k % 2 && r > 0, centres[k]))
            return -1;
    }
    return 0;
}
static int finite_field(Ctx *c, const cJSON *o, const char *key, double *value, double fallback,
                        bool required) {
    const cJSON *v = get(o, key);
    if (!v && !required) {
        *value = fallback;
        return 0;
    }
    if (!validnum(v))
        return fail(c, nc_token(c,PIPNC_DIAG_NC_FIELD_FINITE_REQUIRED,key), "%s: endliche Zahl erforderlich.", key);
    *value = v->valuedouble;
    return 0;
}
static char *generate(Ctx *c, const cJSON *data, int tool, cJSON **centres_out, double *diameter_out) {
    const cJSON *shape = get(data, "shape"), *cut = get(data, "cut"), *repeat = get(data, "repeat");
    if (object(c, data, "shape|cut|repeat|tool_number|tool_revision", "Programm","program") ||
        object(c, shape, "length|width|corner_radius|angle", "Form","shape") ||
        object(c, cut, "tool_diameter|depth|stepdown|stepover|feed|entry_feed|safe_z|mode", "Fräsen","cut") ||
        (repeat && object(c, repeat, "count_x|count_y|delta_x|delta_y", "Muster","repeat")))
        return NULL;
    double l, w, r, angle_value, diam, depth, stepdown, stepover, feed, entry, safe, nxv, nyv, dx, dy;
    if (finite_field(c, shape, "length", &l, 0, true) || finite_field(c, shape, "width", &w, 0, true) ||
        finite_field(c, shape, "corner_radius", &r, 0, true) ||
        finite_field(c, shape, "angle", &angle_value, 0, false) ||
        finite_field(c, cut, "depth", &depth, 0, true) ||
        finite_field(c, cut, "stepdown", &stepdown, 0, true) ||
        finite_field(c, cut, "stepover", &stepover, 0, true) ||
        finite_field(c, cut, "feed", &feed, 0, true) || finite_field(c, cut, "entry_feed", &entry, 0, true) ||
        finite_field(c, cut, "safe_z", &safe, 0, true) ||
        finite_field(c, repeat, "count_x", &nxv, 1, false) ||
        finite_field(c, repeat, "count_y", &nyv, 1, false) ||
        finite_field(c, repeat, "delta_x", &dx, 0, false) ||
        finite_field(c, repeat, "delta_y", &dy, 0, false))
        return NULL;
    if (tool)
        diam = c->diameters[tool];
    else if (finite_field(c, cut, "tool_diameter", &diam, 0, true))
        return NULL;
    const char *mode = str(cut, "mode");
    if (get(cut, "mode") && !mode) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_CUT_MODE), "Bearbeitungsart muss clear oder contour sein.");
        return NULL;
    }
    if (!mode)
        mode = "clear";
    bool clear = !strcmp(mode, "clear");
    if (!clear && strcmp(mode, "contour")) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_CUT_MODE), "Bearbeitungsart muss clear oder contour sein.");
        return NULL;
    }
    int nx = integer(c, nxv, "count_x","repeat.count_x", 1, 100), ny = integer(c, nyv, "count_y","repeat.count_y", 1, 100);
    if (nx < 0 || ny < 0)
        return NULL;
    if (l <= 0 || w <= 0 || r < 0 || r > fmin(l, w) / 2) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_SHAPE_DIMENSIONS), "Ungültige Formabmessungen oder Eckenradius.");
        return NULL;
    }
    if (diam <= 0 || depth <= 0 || stepdown <= 0 || stepover <= 0 || feed <= 0 || entry <= 0 || safe <= 0) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_CUT_PARAMETERS_POSITIVE), "Fräsparameter müssen größer als null sein.");
        return NULL;
    }
    if (diam >= fmin(l, w) || r < diam / 2) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_TOOL_SHAPE_FIT), "Fräser passt nicht in die Form oder deren Eckenradius.");
        return NULL;
    }
    if (clear && stepover > diam / 2) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_STEPOVER_LIMIT), "Ausräumen: seitliche Zustellung darf höchstens halben Fräserdurchmesser betragen.");
        return NULL;
    }
    if (nx * ny > 100 || (nx > 1 && dx == 0) || (ny > 1 && dy == 0)) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_REPEAT_SPACING), "Höchstens 100 Bearbeitungen mit gültigem Wiederholungsabstand.");
        return NULL;
    }
    double layers_value = depth / stepdown, rings_guard = fmax(1., fmin(l, w) / (2 * stepover));
    if (!isfinite(layers_value) || layers_value > 100 ||
        (clear && rings_guard * ceil(layers_value) * nx * ny > 2000)) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_GENERATOR_PREVIEW_LIMIT), "Web-Vorschau zu groß: weniger Wiederholungen/Zustellungen wählen.");
        return NULL;
    }
    int layers = (int)ceil(layers_value);
    Generator g = {.body={.diagnostic=c->diagnostic,.context=c},.co = cos(angle_value * (NP_PI / 180.)), .si = sin(angle_value * (NP_PI / 180.))};
    double a = l / 2 - diam / 2, b = w / 2 - diam / 2, corner = r - diam / 2,
           entry_r = fmin(diam / 4, fmin(a, b));
    V2 first = clear ? (V2){entry_r, 0} : (V2){a - corner, -b};
    V2 initial = world(&g, first);
    char xs[384], ys[384], zs[384];
    fmt_coord(xs, initial.x);
    fmt_coord(ys, initial.y);
    fmt_coord(zs, safe);
    buf_add(&g.body, "G21 G90 G17 G91.1 G94\nG0 Z%s\nG0 X%s Y%s\n", zs, xs, ys);
    g.current = initial;
    if (go(&g, first, 0, entry, false, (V2){0, 0}) ||
        buf_add(&g.body, "G64 P0.002\n"))
        goto bad;
    double previous = 0;
    for (int k = 1; k <= layers; k++) {
        double z = -fmin(k * stepdown, depth);
        if (clear) {
            if (go(&g, first, previous, feed, false, (V2){0, 0}) ||
                go(&g, first, z, entry, true, (V2){0, 0}) || go(&g, first, z, feed, true, (V2){0, 0}))
                goto bad;
            double inset = fmin(a, b) - entry_r, ring_count = inset / stepover;
            if (!isfinite(ring_count) || ring_count > 10000) {
                fail(c, nc_diag(c,PIPNC_DIAG_NC_STEPOVER_COUNT), "Zu viele seitliche Zustellungen.");
                goto bad;
            }
            int rings = (int)fmax(1., ceil(ring_count));
            for (int q = 0; q <= rings; q++) {
                double in = inset * (1 - (double)q / rings);
                if (outline(&g, a - in, b - in, fmax(0, corner - in), z, z, feed))
                    goto bad;
            }
        } else if (outline(&g, a, b, corner, previous, z, entry) || outline(&g, a, b, corner, z, z, feed))
            goto bad;
        previous = z;
    }
    if (buf_add(&g.body, "G61\nG0 Z%s\n", zs))
        goto bad;
    Buf source = {.diagnostic=c->diagnostic,.context=c};
    if (tool)
        buf_add(&source, "T%d M6\n", tool);
    buf_add(&source, "G21 G90 G17 G91.1 G94\nG0 Z%s\n", zs);
    cJSON *centres = cJSON_CreateArray();
    if(!centres){free(source.s);fail(c,nc_diag(c,PIPNC_DIAG_NC_MEMORY),"Nicht genügend Speicher.");goto bad;}
    for (int y = 0, index = 1; y < ny; y++)
        for (int x = 0; x < nx; x++, index++) {
            double cx = x * dx, cy = y * dy;
            fmt_coord(xs, cx);
            fmt_coord(ys, cy);
            if (buf_add(&source, "(Position %d)\nG52 X%s Y%s\nM98 P100\n", index, xs, ys)) {
                cJSON_Delete(centres);
                free(source.s);
                goto bad;
            }
            cJSON *p = cJSON_CreateArray();
            if(!ir_put(centres,NULL,p)||!ir_put(p,NULL,cJSON_CreateNumber(cx))||!ir_put(p,NULL,cJSON_CreateNumber(cy))){
                cJSON_Delete(centres);free(source.s);
                fail(c,nc_diag(c,PIPNC_DIAG_NC_MEMORY),"Nicht genügend Speicher.");goto bad;
            }
        }
    if (buf_add(&source, "G52 X0 Y0\nM2\n\nO100 (Bearbeitung relativ zum Formmittelpunkt)\n%sM99\n",
                g.body.s)) {
        cJSON_Delete(centres);
        free(source.s);
        goto bad;
    }
    free(g.body.s);
    *centres_out = centres;
    *diameter_out = diam;
    return source.s;
bad:
    free(g.body.s);
    if (!c->error_size || !c->error[0])
        fail(c, nc_diag(c,PIPNC_DIAG_NC_GENERATED_SOURCE_LIMIT), "G-Code überschreitet 128 KiB.");
    return NULL;
}

static cJSON *program_request(const char *action,const cJSON *data,const cJSON *tool_table,
    const cJSON *profile,char *error,size_t error_size,PipNcDiagnostic *diagnostic) {
    pipnc_diagnostic_clear(diagnostic);
    if (!error)
        error_size = 0;
    if (error_size)
        error[0] = 0;
    Ctx *c = calloc(1, sizeof(Ctx));
    if (!c) {
        nc_early(diagnostic,PIPNC_DIAG_NC_MEMORY);
        if (error_size)
            snprintf(error, error_size, "Nicht genügend Speicher.");
        return NULL;
    }
    c->error = error;
    c->error_size = error_size;c->diagnostic=diagnostic;
    c->blocks = calloc(NP_MAX_BLOCKS, sizeof(Block));
    c->subs = calloc(NP_MAX_BLOCKS, sizeof(Sub));
    c->ins = calloc(NP_MAX_BLOCKS, sizeof(Ins));
    cJSON *result = NULL, *centres = NULL;
    char *generated = NULL;
    if (!c->blocks || !c->subs || !c->ins) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY), "Nicht genügend Speicher.");
        goto done;
    }
    if (!action || !cJSON_IsObject(data)) {
        fail(c, nc_context(c,PIPNC_DIAG_NC_OBJECT_REQUIRED,"program"), "Programmdaten: Objekt erforderlich.");
        goto done;
    }
    if (load_tools(c, tool_table))
        goto done;
    int tool = selected_tool(c, data, tool_table);
    if (tool < 0)
        goto done;
    const char *source = NULL;
    double diameter = NAN;
    if (!strcmp(action, "program_generate")) {
        generated = generate(c, data, tool, &centres, &diameter);
        if (!generated)
            goto done;
        source = generated;
    } else if (!strcmp(action, "program_compile")) {
        if (object(c, data, "source|preview_tool_diameter|tool_number|tool_revision", "G-Code","gcode"))
            goto done;
        source = str(data, "source");
        if (!source) {
            fail(c, nc_diag(c,PIPNC_DIAG_NC_SOURCE_EMPTY), "Bitte G-Code eingeben oder eine Datei öffnen.");
            goto done;
        }
        const cJSON *d = get(data, "preview_tool_diameter");
        if (d && !cJSON_IsNull(d)) {
            if (!validnum(d) || d->valuedouble < .001 || d->valuedouble > 1000) {
                fail(c, nc_json_range(c,PIPNC_DIAG_NC_PREVIEW_DIAMETER_RANGE,"preview_tool_diameter",d,.001,1000), "Vorschau-Fräserdurchmesser muss zwischen 0,001 und 1000 mm liegen.");
                goto done;
            }
            diameter = d->valuedouble;
        }
    } else {
        fail(c, nc_token(c,PIPNC_DIAG_NC_ACTION_UNKNOWN,action), "Unbekannte Programmfunktion.");
        goto done;
    }
    if (strlen(source) > NP_MAX_SOURCE) {
        fail(c, nc_limit(c,PIPNC_DIAG_NC_GENERATED_SOURCE_LIMIT,(int64_t)strlen(source),NP_MAX_SOURCE), "G-Code überschreitet 128 KiB.");
        goto done;
    }
    while (!strncmp(source, "\xef\xbb\xbf", 3))
        source += 3;
    const char *check = source;
    while (isspace((unsigned char)*check))
        check++;
    if (!*check) {
        fail(c, nc_diag(c,PIPNC_DIAG_NC_SOURCE_EMPTY), "Bitte G-Code eingeben oder eine Datei öffnen.");
        goto done;
    }
    if (compile(c, source, tool))
        goto done;
    result = preview(c, source, tool, diameter, tool_table, profile, centres);
    centres = NULL;
done:
    free(generated);
    cJSON_Delete(centres);
    free(c->blocks);
    free(c->subs);
    free(c->ins);
    free(c);
    return result;
}

cJSON *native_program_request(const char *action,const cJSON *data,const cJSON *tools,
    const cJSON *profile,char *error,size_t error_size) {
    return program_request(action,data,tools,profile,error,error_size,NULL);
}
cJSON *native_program_request_diagnostic(const char *action,const cJSON *data,const cJSON *tools,
    const cJSON *profile,PipNcDiagnostic *diagnostic) {
    PipNcDiagnostic ignored;return program_request(action,data,tools,profile,NULL,0,diagnostic?diagnostic:&ignored);
}

typedef struct {unsigned line,index;} IRLine;
static int ir_line_compare(const void *left,const void *right){
    const IRLine *a=left,*b=right;
    if(a->line!=b->line)return a->line<b->line?-1:1;
    return a->index<b->index?-1:a->index>b->index;
}
static bool ir_indices(NativeProgramIR *ir){
    size_t n=ir->info.instruction_count;
    if(!n)return true;
    IRLine *lines=malloc(n*sizeof(*lines));
    ir->occurrence=calloc(n,sizeof(*ir->occurrence));ir->source_count=calloc(n,sizeof(*ir->source_count));
    if(!lines||!ir->occurrence||!ir->source_count){free(lines);return false;}
    for(unsigned i=0;i<n;i++)lines[i]=(IRLine){(unsigned)ir->ins[i].line,i};
    qsort(lines,n,sizeof(*lines),ir_line_compare);
    for(unsigned first=0;first<n;){
        unsigned last=first+1;while(last<n&&lines[last].line==lines[first].line)last++;
        for(unsigned j=first;j<last;j++){ir->occurrence[lines[j].index]=j-first+1;ir->source_count[lines[j].index]=last-first;}
        first=last;program_cooperate();
    }
    free(lines);return true;
}
static bool ir_digest_bytes(void *context,const char *bytes,size_t size){
    SHA256_CTX *digest=context;
    while(size){size_t n=size>512?512:size;if(!SHA256_Update(digest,bytes,n))return false;bytes+=n;size-=n;program_cooperate();}
    return true;
}
static bool ir_digest_leaf(JsonOutput *out,const char *value){cJSON node={0};node.type=cJSON_String;node.valuestring=(char*)value;return json_leaf(out,&node,false);}
static bool ir_identity(NativeProgramIR *ir,Ctx *c,int tool,double diameter,const cJSON *table,const cJSON *profile){
    SHA256_CTX digest;if(!SHA256_Init(&digest))return false;
    JsonOutput out={.sink=ir_digest_bytes,.context=&digest};
    bool ok=json_append(&out,"{\"source\":",10)&&ir_digest_leaf(&out,ir->source)&&json_append(&out,",\"resolved_blocks\":[",20);
    for(unsigned i=0;ok&&i<ir->info.instruction_count;i++){
        cJSON *block=analytic_block(c,&ir->ins[i],i+1,ir->occurrence[i],ir->source_count[i]);
        ok=block&&(!i||json_append(&out,",",1))&&json_walk(block,false,&out);cJSON_Delete(block);program_cooperate();
    }
    ok=ok&&json_append(&out,"]",1);
    if(ok&&table)ok=json_append(&out,",\"tools\":",9)&&json_walk(table,false,&out);
    if(ok&&profile)ok=json_append(&out,",\"profile\":",11)&&json_walk(profile,false,&out);
    cJSON initial={0},preview_diameter={0};initial.type=cJSON_Number;initial.valueint=tool;initial.valuedouble=tool;
    preview_diameter.type=isfinite(diameter)?cJSON_Number:cJSON_NULL;preview_diameter.valuedouble=diameter;
    if(isfinite(diameter))preview_diameter.valueint=diameter>INT_MAX?INT_MAX:diameter<INT_MIN?INT_MIN:(int)diameter;
    ok=ok&&json_append(&out,",\"initial_tool\":",16)&&json_leaf(&out,&initial,false)&&
        json_append(&out,",\"preview_tool_diameter\":",25)&&json_leaf(&out,&preview_diameter,false)&&json_append(&out,"}",1);
    unsigned char hash[SHA256_DIGEST_LENGTH];int finished=SHA256_Final(hash,&digest);
    if(!ok||!finished)return false;
    for(unsigned i=0;i<sizeof(hash);i++)snprintf(ir->info.document_key+2*i,3,"%02x",hash[i]);
    return true;
}
void native_program_ir_free(NativeProgramIR *ir){
    if(ir){free(ir->ins);free(ir->occurrence);free(ir->source_count);free(ir->source);free(ir);}
}
bool native_program_ir_info(const NativeProgramIR *ir,NativeProgramIRInfo *out){if(!ir||!out)return false;*out=ir->info;return true;}
const char *native_program_ir_source(const NativeProgramIR *ir){return ir?ir->source:NULL;}
bool native_program_ir_frame(const NativeProgramIR *ir,size_t index,NativeProgramFrame *out){
    if(!ir||!out||index>=ir->info.instruction_count)return false;
    const Ins *i=&ir->ins[index];NativeProgramFrame f={0};
    f.kind=(unsigned)i->type+1;f.instruction_index=(unsigned)index+1;f.source_line=(unsigned)i->line;
    f.source_occurrence=ir->occurrence[index];f.source_count=ir->source_count[index];f.source_call_count=(unsigned)i->ncalls;
    for(unsigned n=0;n<f.source_call_count;n++)f.source_calls[n]=(unsigned)i->calls[n];
    f.plane=i->plane;f.tool_number=i->tool;f.compensation_mode=i->mode;f.rapid=i->rapid;f.clockwise=i->cw;f.enabled=i->enabled;
    f.start[0]=i->a.x;f.start[1]=i->a.y;f.start[2]=i->a.z;f.end[0]=i->b.x;f.end[1]=i->b.y;f.end[2]=i->b.z;
    if(i->type==I_ARC){
        f.centre[plane_axis(i->plane,0)]=i->cx;f.centre[plane_axis(i->plane,1)]=i->cy;
        f.centre[plane_axis(i->plane,2)]=coordinate(i->a,plane_axis(i->plane,2));f.sweep_radians=sweep(i);
    }
    f.feed_mm_min=i->feed;f.seconds=i->seconds;f.rpm=i->rpm;f.radius_mm=i->type==I_ARC?radius(i):i->radius;f.blend_tolerance_mm=i->blend_tolerance;
    *out=f;return true;
}
static NativeProgramIR *program_ir_compile(const cJSON *data,const cJSON *table,const cJSON *profile,char *error,size_t error_size,PipNcDiagnostic *diagnostic){
    pipnc_diagnostic_clear(diagnostic);
    if(!error)error_size=0;
    if(error_size)*error=0;
    Ctx *c=calloc(1,sizeof(*c));NativeProgramIR *ir=calloc(1,sizeof(*ir));
    if(!c||!ir){nc_early(diagnostic,PIPNC_DIAG_NC_MEMORY);if(error_size)snprintf(error,error_size,"Nicht genügend Speicher.");free(c);free(ir);return NULL;}
    c->error=error;c->error_size=error_size;c->diagnostic=diagnostic;
    c->blocks=calloc(NP_MAX_BLOCKS,sizeof(Block));c->subs=calloc(NP_MAX_BLOCKS,sizeof(Sub));c->ins=calloc(NP_MAX_BLOCKS,sizeof(Ins));
    bool ok=false;int tool=0;double diameter=NAN;
    if(!c->blocks||!c->subs||!c->ins){fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY),"Nicht genügend Speicher.");goto done;}
    if(object(c,data,"source|preview_tool_diameter|tool_number|tool_revision","G-Code","gcode")||load_tools(c,table))goto done;
    tool=selected_tool(c,data,table);if(tool<0)goto done;
    const char *source=str(data,"source");if(!source){fail(c, nc_diag(c,PIPNC_DIAG_NC_SOURCE_EMPTY),"Bitte G-Code eingeben oder eine Datei öffnen.");goto done;}
    if(strlen(source)>NP_MAX_SOURCE){fail(c, nc_limit(c,PIPNC_DIAG_NC_SOURCE_BYTES_LIMIT,(int64_t)strlen(source),NP_MAX_SOURCE),"G-Code überschreitet512KiB.");goto done;}
    while(!strncmp(source,"\xef\xbb\xbf",3))source+=3;
    const char *check=source;while(isspace((unsigned char)*check))check++;
    if(!*check){fail(c, nc_diag(c,PIPNC_DIAG_NC_SOURCE_EMPTY),"Bitte G-Code eingeben oder eine Datei öffnen.");goto done;}
    const cJSON *d=get(data,"preview_tool_diameter");
    if(d&&!cJSON_IsNull(d)){if(!validnum(d)||d->valuedouble<.001||d->valuedouble>1000){fail(c, nc_json_range(c,PIPNC_DIAG_NC_PREVIEW_DIAMETER_RANGE,"preview_tool_diameter",d,.001,1000),"Vorschau-Fräserdurchmesser muss zwischen0,001 und1000mm liegen.");goto done;}diameter=d->valuedouble;}
    if(compile(c,source,tool))goto done;
    ir->source=strdup(source);if(!ir->source){fail(c, nc_diag(c,PIPNC_DIAG_NC_MEMORY),"Nicht genügend Speicher.");goto done;}
    ir->info.version=NATIVE_PROGRAM_IR_VERSION;ir->info.instruction_count=(unsigned)c->ni;
    ir->info.initial_tool=tool;ir->info.preview_tool_diameter=diameter;ir->ins=c->ins;
    ir->tool_diameter=tool?c->diameters[tool]:diameter;
    if(!ir_indices(ir)){fail(c, nc_diag(c,PIPNC_DIAG_NC_SOURCE_MAP_MEMORY),"Nicht genügend Speicher für Quellzuordnung.");goto done;}
    if(!ir_identity(ir,c,tool,diameter,table,profile)){fail(c, nc_diag(c,PIPNC_DIAG_NC_DOCUMENT_KEY_MEMORY),"Analytische Programmkennung konnte nicht erstellt werden.");goto done;}
    Pt low=pt(0,0,0),high=low,end=low;
    for(unsigned n=0;n<ir->info.instruction_count;n++){
        const Ins *i=&ir->ins[n];if(!ismove(i))continue;
        const double len=length(i);
        if(!isfinite(len)||!isfinite(ir->info.length_mm+len)){fail(c, nc_at_line(c,PIPNC_DIAG_NC_LENGTH_NONFINITE,i->line),"Analytische Bahnlaenge ist nicht endlich.");goto done;}
        ir->info.motion_count++;ir->info.length_mm+=len;end=i->b;include_point(i->a,&low,&high);include_point(i->b,&low,&high);
        if(i->type==I_ARC)for(unsigned k=0;k<4;k++){
            double ang=k*NP_PI/2.,travel=positive_mod(i->cw?angle(i)-ang:ang-angle(i),NP_TAU),t=travel/fabs(sweep(i));
            if(t>0&&t<1)include_point(curve_point(i,t),&low,&high);
        }
        program_cooperate();
    }
    ir->info.non_motion_count=ir->info.instruction_count-ir->info.motion_count;
    for(unsigned a=0;a<3;a++){ir->info.end[a]=coordinate(end,a);ir->info.bounds_min[a]=coordinate(low,a);ir->info.bounds_max[a]=coordinate(high,a);}
    ok=true;
done:
    if(ir->ins==c->ins)c->ins=NULL;
    free(c->blocks);free(c->subs);free(c->ins);free(c);
    if(!ok){native_program_ir_free(ir);return NULL;}return ir;
}
NativeProgramIR *native_program_ir_compile(const cJSON *data,const cJSON *tools,const cJSON *profile,char *error,size_t error_size){
    return program_ir_compile(data,tools,profile,error,error_size,NULL);
}
NativeProgramIR *native_program_ir_compile_diagnostic(const cJSON *data,const cJSON *tools,const cJSON *profile,PipNcDiagnostic *diagnostic){
    PipNcDiagnostic ignored;return program_ir_compile(data,tools,profile,NULL,0,diagnostic?diagnostic:&ignored);
}
cJSON *native_program_ir_document(const NativeProgramIR *ir){
    if(!ir)return NULL;
    const NativeProgramIRInfo *i=&ir->info;cJSON *out=cJSON_CreateObject(),*p=cJSON_CreateObject(),*b=cJSON_CreateObject();
    if(!out||!p||!b){cJSON_Delete(out);cJSON_Delete(p);cJSON_Delete(b);return NULL;}
    if(!ir_put(out,"source",cJSON_CreateString(ir->source))){cJSON_Delete(p);cJSON_Delete(b);goto bad;}
    if(!ir_put(out,"preview",p)){cJSON_Delete(b);goto bad;}
    if(!ir_put(p,"bounds",b))goto bad;
    if(!ir_put(p,"document_key",cJSON_CreateString(i->document_key))||!ir_number(p,"ir_version",i->version)||
       !ir_put(p,"segments",cJSON_CreateArray())||!ir_put(p,"segment_tool_diameters",cJSON_CreateArray())||
       !ir_put(p,"segment_instruction_indices",cJSON_CreateArray())||!ir_put(p,"drawing_available",cJSON_CreateFalse())||
       !ir_put(p,"drawing_simplified",cJSON_CreateFalse())||!ir_number(p,"tool_diameter",ir->tool_diameter)||
       !ir_number(p,"move_count",i->motion_count)||!ir_number(p,"event_count",i->non_motion_count)||
       !ir_number(p,"instruction_count",i->instruction_count)||!ir_number(p,"length_mm",i->length_mm)||
       !ir_put(p,"start",ir_point(pt(i->start[0],i->start[1],i->start[2])))||
       !ir_put(p,"end",ir_point(pt(i->end[0],i->end[1],i->end[2])))||
       !ir_put(b,"low",ir_point(pt(i->bounds_min[0],i->bounds_min[1],i->bounds_min[2])))||
       !ir_put(b,"high",ir_point(pt(i->bounds_max[0],i->bounds_max[1],i->bounds_max[2]))))goto bad;
    return out;
bad:cJSON_Delete(out);return NULL;
}

typedef struct {
    Ins curve;
    double duration, length, peak, acceleration, ramp_time, cruise_time, ramp_distance;
    bool movement;
} SegmentPlan;

static bool point_from_json(const cJSON *value, Pt *out) {
    if (!cJSON_IsArray(value) || cJSON_GetArraySize(value) != 3)
        return false;
    const cJSON *x = cJSON_GetArrayItem(value, 0), *y = cJSON_GetArrayItem(value, 1),
                *z = cJSON_GetArrayItem(value, 2);
    if (!validnum(x) || !validnum(y) || !validnum(z))
        return false;
    *out = pt(x->valuedouble, y->valuedouble, z->valuedouble);
    return true;
}

static bool segment_plan(const cJSON *block, const cJSON *profile, SegmentPlan *plan) {
    memset(plan, 0, sizeof(*plan));
    const char *type = str(block, "type");
    if (!type)
        return false;
    if (!strcmp(type, "dwell")) {
        plan->duration = num(block, "seconds", NAN);
        return isfinite(plan->duration) && plan->duration >= 0.;
    }
    if (strcmp(type, "line") && strcmp(type, "arc"))
        return true; /* Instantaneous, nonmoving event. */
    plan->movement = true;
    Ins *curve = &plan->curve;
    curve->type = !strcmp(type, "arc") ? I_ARC : I_LINE;
    if (!point_from_json(get(block, "start"), &curve->a) || !point_from_json(get(block, "end"), &curve->b))
        return false;
    curve->rapid = cJSON_IsTrue(get(block, "rapid"));
    if (curve->type == I_ARC) {
        double plane=num(block,"plane",17);
        if(plane!=17 && plane!=18 && plane!=19)return false;
        curve->plane=(int)plane;
        const cJSON *centre = get(block, "centre");
        if (!cJSON_IsArray(centre) || cJSON_GetArraySize(centre) != 2 ||
            !validnum(cJSON_GetArrayItem(centre, 0)) || !validnum(cJSON_GetArrayItem(centre, 1)))
            return false;
        curve->cx = cJSON_GetArrayItem(centre, 0)->valuedouble;
        curve->cy = cJSON_GetArrayItem(centre, 1)->valuedouble;
        curve->cw = cJSON_IsTrue(get(block, "clockwise"));
        const double r = radius(curve);
        if (!isfinite(r) || r <= 1e-9 ||
            fabs(r - hypot(coordinate(curve->b,plane_axis(curve->plane,0))-curve->cx,
                           coordinate(curve->b,plane_axis(curve->plane,1))-curve->cy)) > 1e-6)
            return false;
    }
    plan->length = length(curve);
    const double maximum = num(profile, "max_speed", NAN);
    plan->acceleration = num(profile, "acceleration", NAN);
    double speed = curve->rapid ? maximum : num(block, "feed", NAN) / 60.;
    if (!isfinite(plan->length) || plan->length < 0. || !isfinite(maximum) || maximum <= 0. ||
        !isfinite(plan->acceleration) || plan->acceleration <= 0. || !isfinite(speed) || speed <= 0.)
        return false;
    speed = fmin(speed, maximum);
    if (!plan->length)
        return true;
    plan->peak = fmin(speed, sqrt(plan->acceleration) * sqrt(plan->length));
    plan->ramp_time = plan->peak / plan->acceleration;
    plan->ramp_distance = fmin(plan->length / 2., (.5 * plan->peak) * plan->ramp_time);
    plan->cruise_time = fmax(0., plan->length - 2. * plan->ramp_distance) / plan->peak;
    plan->duration = 2. * plan->ramp_time + plan->cruise_time;
    return isfinite(plan->duration) && plan->duration > 0. && plan->ramp_time > 0. &&
           plan->ramp_distance > 0.;
}

double native_segment_duration(const cJSON *block, const cJSON *profile) {
    SegmentPlan plan;
    return segment_plan(block, profile, &plan) ? plan.duration : NAN;
}

static double segment_fraction(const SegmentPlan *value,double elapsed) {
    const SegmentPlan plan=*value;
    if(!plan.movement)return plan.duration>0.?fmin(1.,fmax(0.,elapsed/plan.duration)):1.;
    double fraction = 1.;
    if (plan.duration > 0.) {
        if (elapsed <= 0.)
            fraction = 0.;
        else if (elapsed < plan.duration) {
            double travel;
            if (elapsed < plan.ramp_time)
                travel = .5 * plan.acceleration * elapsed * elapsed;
            else if (elapsed < plan.ramp_time + plan.cruise_time)
                travel = plan.ramp_distance + plan.peak * (elapsed - plan.ramp_time);
            else {
                double remaining = plan.duration - elapsed;
                travel = plan.length - .5 * plan.acceleration * remaining * remaining;
            }
            fraction = fmin(1., fmax(0., travel / plan.length));
        }
    }
    return fraction;
}
double native_segment_fraction(const cJSON *block,const cJSON *profile,double elapsed) {
    SegmentPlan plan;
    return isfinite(elapsed)&&segment_plan(block,profile,&plan)?segment_fraction(&plan,elapsed):NAN;
}
void native_segment_position(const cJSON *block, const cJSON *profile, double elapsed, double xyz[3]) {
    SegmentPlan plan;
    if (!xyz || !isfinite(elapsed) || !segment_plan(block, profile, &plan) || !plan.movement)
        return;
    const double fraction=segment_fraction(&plan,elapsed);
    const Pt at = curve_point(&plan.curve, fraction);
    xyz[0] = at.x;
    xyz[1] = at.y;
    xyz[2] = at.z;
}
