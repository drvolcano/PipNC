#include "p4_benchmark.h"
#include "p4_portable_messages.h"
#include "../../backend/ethercat/homing.h"
#include "../../backend/ethercat/path.h"
#include "../../backend/ethercat/trajectory.h"
#include "../../backend/ethercat/program_events.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <limits.h>
#include <stddef.h>
#include <stdio.h>

#define BENCH_DT .001
#define BENCH_COUNTS 1280.
#define BENCH_RAW_SPEED 327.67
#define BENCH_TICK_LIMIT 24000U
#define BENCH_WALL_LIMIT_US INT64_C(30000000)
#define INTERNAL_CAPS (MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)
#define PLAN_CAPS (MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)

typedef struct {
    double actual[3], physical[3], queue[4][3], previous[3];
    int64_t counts[3];
    uint16_t raw[3];
    uint32_t cycles;
} BenchPlant;
typedef struct {
    MotionAxis axis[3];
    HomingCycle home;
    PathState path;
    BenchPlant plant;
} BenchSmall;

static P4BenchmarkHeap heap_sample(void) {
    return (P4BenchmarkHeap){
        .internal_free=(uint32_t)heap_caps_get_free_size(INTERNAL_CAPS),
        .internal_largest=(uint32_t)heap_caps_get_largest_free_block(INTERNAL_CAPS),
        .psram_free=(uint32_t)heap_caps_get_free_size(PLAN_CAPS),
        .psram_largest=(uint32_t)heap_caps_get_largest_free_block(PLAN_CAPS)};
}
static bool failure(P4BenchmarkResult *r,uint32_t code,const char *phase,uint32_t id) {
    r->error_code=code;r->error=pipnc_diagnostic(id);pipnc_diagnostic_context(&r->error,phase);return false;
}
static bool check(P4BenchmarkResult *r,bool valid,uint32_t code,const char *phase,uint32_t id) {
    r->checks++;return valid?true:failure(r,code,phase,id);
}
static bool check_portable(P4BenchmarkResult *r,bool valid,uint32_t code,const char *phase,uint32_t id,const char *reason) {
    if(check(r,valid,code,phase,id))return true;
    P4Message child=p4_message_from_portable(reason);
    if(child.id){r->error.child_id=child.id;r->error.fields|=PIPNC_DIAG_HAS_CHILD;}
    return false;
}
static bool timing_add(P4BenchmarkResult *r,P4BenchmarkTiming *t,int64_t start) {
    int64_t elapsed=esp_timer_get_time()-start;
    if(elapsed<0||elapsed>UINT32_MAX)return failure(r,8,"timer",PIPNC_DIAG_BENCH_ELAPSED);
    uint32_t us=(uint32_t)elapsed;t->calls++;if(us>t->max_us)t->max_us=us;
    if(us>=1000U)t->calls_at_or_over_1ms++;
    t->mean_us+=(double)us;t->rms_us+=(double)us*(double)us;return true;
}
static void timing_finish(P4BenchmarkTiming *t) {
    if(t->calls){t->mean_us/=t->calls;t->rms_us=sqrt(t->rms_us/t->calls);}
}
static bool keep_running(P4BenchmarkResult *r,uint32_t cycle,int64_t began,const char *phase) {
    if(cycle>=BENCH_TICK_LIMIT)return failure(r,9,phase,PIPNC_DIAG_BENCH_TICK_LIMIT);
    if((cycle&63U)==0){
        if(esp_timer_get_time()-began>BENCH_WALL_LIMIT_US)return failure(r,8,phase,PIPNC_DIAG_BENCH_WALL_LIMIT);
        /* Deliberately not a periodic/real-time task: give idle/network tasks
         * time outside the measured core call. Master must be stopped. */
        vTaskDelay(1);
    }
    return true;
}
static void plant_init(BenchPlant *p,const double start[3]) {
    memset(p,0,sizeof(*p));
    for(unsigned i=0;i<3;i++){
        p->counts[i]=(int64_t)llround(start[i]*BENCH_COUNTS);p->raw[i]=(uint16_t)p->counts[i];
        p->actual[i]=p->physical[i]=(double)p->counts[i]/BENCH_COUNTS;
    }
}
static void plant_step(BenchPlant *p,const double output[3]) {
    unsigned slot=p->cycles&3U;
    for(unsigned i=0;i<3;i++){
        p->physical[i]+=p->queue[slot][i]*BENCH_DT;
        p->queue[slot][i]=round(output[i]*BENCH_RAW_SPEED)/BENCH_RAW_SPEED;
        uint16_t raw=(uint16_t)(int64_t)llround(p->physical[i]*BENCH_COUNTS);
        int32_t delta=(int32_t)(uint16_t)(raw-p->raw[i]);if(delta>=32768)delta-=65536;
        p->counts[i]+=delta;p->raw[i]=raw;p->actual[i]=(double)p->counts[i]/BENCH_COUNTS;
    }
    p->cycles++;
}
static bool outputs_valid(P4BenchmarkResult *r,BenchPlant *plant,const double output[3],
                          const double cap[3],double acceleration,bool vector,const char *phase) {
    double squares=0.;
    for(unsigned i=0;i<3;i++){
        if(!check(r,isfinite(output[i])&&fabs(output[i])<=cap[i]+1e-8,6,phase,PIPNC_DIAG_BENCH_OUTPUT_CAP))return false;
        double change=output[i]-plant->previous[i];squares+=change*change;
        if(!vector&&!check(r,fabs(change)<=acceleration*BENCH_DT+1e-8,7,phase,PIPNC_DIAG_BENCH_AXIS_ACCELERATION))return false;
        plant->previous[i]=output[i];
    }
    return !vector||check(r,sqrt(squares)<=acceleration*BENCH_DT+1e-8,7,phase,PIPNC_DIAG_BENCH_VECTOR_ACCELERATION);
}
static MotionConfig motion_config(unsigned i) {
    return (MotionConfig){.max_speed=i==2?30.:100.,.acceleration=100.,.deceleration=100.,.kv=5.,.max_error=2.,.tolerance=.01,
        .limits_enabled=true,.min_mm=0.,.max_mm=i==2?125.:i==1?650.:400.,.limit_epsilon=2./BENCH_COUNTS,
        .work_limits_enabled=true,.work_min_mm=0.,.work_max_mm=i==2?125.:i==1?650.:400.,.work_epsilon=2./BENCH_COUNTS};
}
static TrajectoryConfig trajectory_config(void) {
    TrajectoryConfig c={0};
    for(unsigned i=0;i<3;i++){
        c.max[i]=i==2?125.:i==1?650.:400.;c.max_speed[i]=i==2?30.:100.;c.kv[i]=i==2?5.:10.;c.max_error[i]=2.;
        c.tracking_tolerance[i]=i==2?.01:.001;c.tolerance[i]=i==2?.01:.002;
        c.acceleration[i]=c.deceleration[i]=i==2?125.:250.;c.position_epsilon[i]=2./BENCH_COUNTS;
    }
    return c;
}
static bool motion_bench(P4BenchmarkResult *r,BenchSmall *small,int64_t began) {
    const double start[3]={200.,200.,75.},distance[3]={5.,-5.,2.},speed[3]={20.,20.,10.},cap[3]={100.,100.,30.};
    plant_init(&small->plant,start);
    for(unsigned i=0;i<3;i++){
        motion_init(&small->axis[i],motion_config(i));
        if(!check(r,motion_relative(&small->axis[i],1,distance[i],speed[i],start[i],100.,100.)==0,3,"motion3",PIPNC_DIAG_BENCH_MOTION_ADMISSION))return false;
    }
    bool complete=false;
    for(uint32_t cycle=0;!complete;cycle++){
        if(!keep_running(r,cycle,began,"motion3"))return false;
        int64_t before=esp_timer_get_time();
        for(unsigned i=0;i<3;i++)motion_step(&small->axis[i],small->plant.actual[i],BENCH_DT,true);
        if(!timing_add(r,&r->motion3,before))return false;
        r->motion_ticks++;
        complete=true;double output[3];
        for(unsigned i=0;i<3;i++){
            MotionAxis *m=&small->axis[i];
            if(!check(r,!m->fault,4,"motion3",PIPNC_DIAG_BENCH_MOTION_FAULT))return false;
            r->maximum_following_mm=fmax(r->maximum_following_mm,fabs(m->error_mm));
            output[i]=m->output_velocity;complete=complete&&m->finished;
        }
        if(!outputs_valid(r,&small->plant,output,cap,100.,false,"motion3"))return false;
        plant_step(&small->plant,output);
    }
    for(unsigned i=0;i<3;i++)if(!check(r,fabs(small->plant.actual[i]-start[i]-distance[i])<=.01,10,"motion3",PIPNC_DIAG_BENCH_MOTION_ENDPOINT))return false;
    /* A real core fault-path check, never a synthetic pass/fail placeholder. */
    motion_step(&small->axis[0],small->plant.actual[0],.011,true);
    return check(r,small->axis[0].fault&&small->axis[0].output_velocity==0.&&small->axis[0].fault_kind==MOTION_FAULT_CYCLE,10,"motion3",PIPNC_DIAG_BENCH_CYCLE_GAP);
}
static bool path_bench(P4BenchmarkResult *r,BenchSmall *small,int64_t began) {
    const double start[3]={205.,200.,75.},cap[3]={100.,100.,30.};plant_init(&small->plant,start);
    PathConfig c={0};
    for(unsigned i=0;i<2;i++){
        c.max[i]=i==1?650.:400.;c.max_speed[i]=100.;c.kv[i]=10.;c.max_error[i]=2.;c.tolerance[i]=.002;c.tracking_tolerance[i]=.001;
        c.acceleration[i]=c.deceleration[i]=250.;c.position_epsilon[i]=2./BENCH_COUNTS;
    }
    PathSpec spec={.id=1,.kind=2,.sx=205.,.sy=200.,.ex=205.,.ey=200.,.cx=200.,.cy=200.,.sweep=2.*PATH_PI,.feed=5.,.accel=100.,.decel=100.};
    if(!check(r,path_start(&small->path,spec,c,small->plant.actual)==0,3,"path",PIPNC_DIAG_BENCH_PATH_ADMISSION))return false;
    for(uint32_t cycle=0;small->path.active;cycle++){
        if(!keep_running(r,cycle,began,"path"))return false;
        int64_t before=esp_timer_get_time();int result=path_step(&small->path,small->plant.actual,BENCH_DT,true);
        if(!timing_add(r,&r->path,before))return false;
        r->path_ticks++;
        if(!check_portable(r,result==0,4,"path",PIPNC_DIAG_BENCH_PATH_FAULT,small->path.error))return false;
        const double output[3]={small->path.output[0],small->path.output[1],0.};
        if(!outputs_valid(r,&small->plant,output,cap,100.,true,"path"))return false;
        plant_step(&small->plant,output);
    }
    return check(r,small->path.finished&&hypot(small->plant.actual[0]-205.,small->plant.actual[1]-200.)<=sqrt(2.)*.002,10,"path",PIPNC_DIAG_BENCH_PATH_ENDPOINT);
}
static bool trajectory_bench(P4BenchmarkResult *r,BenchSmall *small,TrajectoryState *p,int64_t began) {
    const TrajectorySegment segments[]={
        {.kind=1,.plane=17,.source_line=1,.start={200,200,75},.end={210,200,76},.feed=10,.blend_tolerance_mm=.002},
        {.kind=1,.plane=17,.source_line=2,.start={210,200,76},.end={210,210,76},.feed=10,.blend_tolerance_mm=.002},
        {.kind=2,.plane=17,.source_line=3,.start={210,210,76},.end={210,210,77},.center={205,210,76},.sweep=2.*TRAJECTORY_PI,.feed=5,.blend_tolerance_mm=.002},
        {.kind=1,.plane=17,.source_line=4,.start={210,210,77},.end={200,200,75},.feed=10}};
    const double start[3]={200,200,75},cap[3]={100,100,30};
    if(!check(r,trajectory_begin(p,1,4,trajectory_config(),100.,100.)==0,3,"trajectory",PIPNC_DIAG_BENCH_TRAJECTORY_BEGIN))return false;
    for(unsigned i=0;i<4;i++)if(!check(r,trajectory_append(p,1,i,segments[i])==0,3,"trajectory",PIPNC_DIAG_BENCH_TRAJECTORY_APPEND))return false;
    if(!check(r,trajectory_commit(p,1)==0,3,"trajectory",PIPNC_DIAG_BENCH_TRAJECTORY_COMMIT))return false;
    r->prepare_budget=4;
    while(p->preparing){
        if(!keep_running(r,r->prepare.calls,began,"prepare"))return false;
        if(r->prepare.calls>=128)return failure(r,9,"prepare",PIPNC_DIAG_BENCH_PREPARE_LIMIT);
        int64_t before=esp_timer_get_time();int result=trajectory_prepare_step(p,4);
        if(!timing_add(r,&r->prepare,before))return false;
        if(!check_portable(r,result>=0,3,"prepare",PIPNC_DIAG_BENCH_PREPARE_FAULT,p->error))return false;
    }
    r->segments=p->count;r->pieces=p->piece_count;r->planned_seconds=p->total;
    if(!check(r,p->ready&&p->piece_count>4,10,"prepare",PIPNC_DIAG_BENCH_BLEND_REQUIRED))return false;
    plant_init(&small->plant,start);
    if(!check(r,trajectory_start(p,1,small->plant.actual)==0,3,"trajectory",PIPNC_DIAG_BENCH_TRAJECTORY_START))return false;
    for(uint32_t cycle=0;p->active;cycle++){
        if(!keep_running(r,cycle,began,"trajectory"))return false;
        int64_t before=esp_timer_get_time();int result=trajectory_step(p,small->plant.actual,BENCH_DT,true);
        if(!timing_add(r,&r->trajectory,before))return false;
        r->trajectory_ticks++;
        if(!check_portable(r,result==0,4,"trajectory",PIPNC_DIAG_BENCH_TRAJECTORY_FAULT,p->error))return false;
        if(!outputs_valid(r,&small->plant,p->output,cap,100.,true,"trajectory"))return false;
        r->maximum_following_mm=fmax(r->maximum_following_mm,trajectory_norm(p->following));
        plant_step(&small->plant,p->output);
    }
    double delta[3];for(unsigned i=0;i<3;i++)delta[i]=small->plant.actual[i]-start[i];
    r->final_endpoint_error_mm=trajectory_norm(delta);
    if(!check(r,p->finished&&p->quality_invalid==0&&r->final_endpoint_error_mm<=.011,10,"trajectory",PIPNC_DIAG_BENCH_TRAJECTORY_ENDPOINT))return false;
    for(unsigned sample=0;sample<20;sample++){
        const double zero[3]={0,0,0};plant_step(&small->plant,zero);
        for(unsigned i=0;i<3;i++)if(!check(r,small->plant.actual[i]==p->previous_actual[i],10,"trajectory",PIPNC_DIAG_BENCH_DELAYED_TAIL))return false;
    }
    return true;
}
void p4_benchmark_run(P4BenchmarkResult *r) {
    if(!r)return;
    memset(r,0,sizeof(*r));r->version=1;
    int64_t began=esp_timer_get_time();r->before=heap_sample();
    r->pointer_bytes=sizeof(void *);r->double_bytes=sizeof(double);r->motion_axis_bytes=sizeof(MotionAxis);r->homing_cycle_bytes=sizeof(HomingCycle);
    r->path_state_bytes=sizeof(PathState);r->trajectory_state_bytes=sizeof(TrajectoryState);r->events_state_bytes=sizeof(ProgramEventsState);
    r->trajectory_hot_prefix_bytes=offsetof(TrajectoryState,node);r->events_hot_prefix_bytes=offsetof(ProgramEventsState,events);
    r->small_internal_bytes=sizeof(BenchSmall);r->plan_alloc_bytes=sizeof(TrajectoryState);
    BenchSmall *small=heap_caps_calloc(1,sizeof(*small),INTERNAL_CAPS);
    TrajectoryState *plan=NULL;
    if(!small){failure(r,1,"allocate",PIPNC_DIAG_BENCH_INTERNAL_MEMORY);goto done;}
    for(unsigned i=0;i<64;i++){int64_t before=esp_timer_get_time();if(!timing_add(r,&r->timer_empty,before))goto done;}
    if(!motion_bench(r,small,began)||!path_bench(r,small,began))goto done;
    plan=heap_caps_calloc(1,sizeof(*plan),PLAN_CAPS);
    if(!plan){failure(r,2,"allocate",PIPNC_DIAG_BENCH_PLAN_MEMORY);goto done;}
    if(!trajectory_bench(r,small,plan,began))goto done;
    r->passed=1;
done:
    heap_caps_free(plan);heap_caps_free(small);r->after=heap_sample();
    timing_finish(&r->timer_empty);timing_finish(&r->motion3);timing_finish(&r->path);timing_finish(&r->prepare);timing_finish(&r->trajectory);
    int64_t elapsed=esp_timer_get_time()-began;
    if(elapsed>=0&&elapsed<=UINT32_MAX)r->total_us=(uint32_t)elapsed;
    else {r->passed=0;failure(r,8,"timer",PIPNC_DIAG_BENCH_TOTAL_DURATION);}
}
