/* Offline actual CPU0 planning, no SDK, global runtime, execution or outputs.
 * Link p4_plan_benchmark.c + p4_program/config/control/settings.c + programs.c,
 * actual cJSON and OpenSSL as for test_program.c. Run from repository root. */
#include "../../src/firmware/main/p4_plan_benchmark.h"
#include "../../src/firmware/main/p4_program.h"
#include "../../src/firmware/main/p4_config.h"
#include "fixture_machine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks,clock_calls,clock_mode;
#define CHECK(v) do{checks++;if(!(v)){fprintf(stderr,"plan benchmark line%d: %s\n",__LINE__,#v);abort();}}while(0)
static int64_t fake_clock(void){unsigned n=clock_calls++;if(n>=9&&clock_mode==1)return (int64_t)n*100+11000000;if(n>=9&&clock_mode==2)return -1;return (int64_t)n*100;}
static unsigned successor_cooperations;
static void cooperate(void){if(clock_calls>=9)successor_cooperations++;}
/* Compile the actual helper again with only its producer boundary injected.
 * Initial compilation/preflight still call the unmodified actual program C. */
static unsigned producer_mode,probe_calls;
static int probe_produce(P4Program *program,unsigned budget){
 CHECK(budget==32);probe_calls++;
 if(producer_mode==1)return -1;
 if(producer_mode==2)return 1;
 return p4_program_produce_step(program,budget);
}
#define p4_program_produce_step probe_produce
#define p4_plan_benchmark_run fault_injected_benchmark_run
#include "../../src/firmware/main/p4_plan_benchmark.c"
#undef p4_plan_benchmark_run
#undef p4_program_produce_step
static unsigned allocated,freed,fail_at;
static void *json_alloc(size_t size){if(++allocated==fail_at)return NULL;void *p=malloc(size);return p;}
static void json_free(void *p){if(p){freed++;free(p);}}
static void fixture(P4MachineSettings *m,P4ControlConfig *c){
 char error[192];CHECK(p4_test_machine_fixture(m,"src/firmware/Machine.example.ini",error,sizeof(error))&&p4_config_control(m,c));
}
int main(void){
 CHECK(sizeof(P4PlanBenchmarkResult)<=512);
 P4MachineSettings m;P4ControlConfig c;fixture(&m,&c);P4MachineSettings saved=m;P4ControlConfig cfg=c;P4PlanBenchmarkResult r;
 const char *small="G1 X1 Y1 Z-1 F600\nM2\n";p4_program_set_clock(fake_clock);
 CHECK(p4_plan_benchmark_run(&r,small,&m,&c));
 CHECK(r.ready&&!r.error.id&&r.source_bytes==strlen(small)&&r.motion_count==1&&r.event_count==2&&r.rolling&&r.total_known&&r.planned_seconds>0.&&strlen(r.key)==64);
 CHECK(r.timing.clock_valid&&r.timing.compiler_us==100&&r.timing.resolved_us==100&&r.timing.lookahead_us==100&&r.timing.total_us==700);
 CHECK(r.successor_checked&&!r.successor_required&&!r.successor_ready&&!r.successor_batches&&!r.successor_clock_valid&&!r.successor_us&&!r.successor_message_id);
 CHECK(r.stream_bytes==p4_stream_size()&&r.stream_bytes<1024U*1024U&&r.event_bytes==sizeof(ProgramEventsState)&&r.buffer_bytes==r.stream_bytes+r.event_bytes);
 for(unsigned a=0;a<3;a++)CHECK(r.synthetic_start_count[a]==(int64_t)llround((a==2?62.5:200.)*c.counts_per_mm[a]));
 CHECK(!memcmp(&m,&saved,sizeof(m))&&!memcmp(&c,&cfg,sizeof(c)));
 CHECK(p4_plan_benchmark_run(&r,"G4 P0.01\nM0\nM2\n",&m,&c)&&!r.motion_count&&r.event_count>=4&&!r.stream_bytes&&r.planned_seconds==.01);
 CHECK(r.successor_checked&&!r.successor_required&&!r.successor_batches);
 CHECK(!p4_plan_benchmark_run(&r,"G1 X1000 F600\n",&m,&c)&&!r.ready&&(r.message_id||r.error.id)&&r.timing.lookahead_us==100);
 CHECK(!p4_plan_benchmark_run(&r,NULL,&m,&c)&&r.error.id);CHECK(!p4_plan_benchmark_run(NULL,small,&m,&c));
 m.motion_config_valid=false;CHECK(!p4_plan_benchmark_run(&r,small,&m,&c)&&r.error.id);m=saved;
 c.counts_per_mm[0]=0;CHECK(!p4_plan_benchmark_run(&r,small,&m,&c)&&r.error.id);c=cfg;
 c.min_count[0]=201*c.counts_per_mm[0];c.home[0].min_mm=201.;c.trajectory.min[0]=201.;
 CHECK(p4_control_config_valid(&c));CHECK(!p4_plan_benchmark_run(&r,small,&m,&c)&&r.error.id==PIPNC_DIAG_PLAN_CENTER);c=cfg;
 /* JSON allocation failures either reject preparation or leave an executable
  * geometry with only optional drawing metadata absent. Both must clean up. */
 for(unsigned failure=1;failure<=32;failure++){
  allocated=freed=0;fail_at=failure;cJSON_Hooks hooks={json_alloc,json_free};cJSON_InitHooks(&hooks);
  bool ok=p4_plan_benchmark_run(&r,small,&m,&c);
  if(ok){
   if(r.motion_count!=1||r.event_count!=2||!r.rolling||strlen(r.key)!=64)fprintf(stderr,"OOM accepted case%u: %u motions/%u events/%u pieces/key%zu\n",failure,r.motion_count,r.event_count,r.window_segments,strlen(r.key));
   CHECK(r.ready&&r.motion_count==1&&r.event_count==2&&r.rolling&&r.total_known&&strlen(r.key)==64);
  }
  else CHECK(!r.ready&&(r.message_id||r.error.id));
  if(freed+1!=allocated)fprintf(stderr,"OOM case%u: allocations%u/free%u/ready%d\n",failure,allocated,freed,ok);
  CHECK(freed+1==allocated);cJSON_InitHooks(NULL);
 }
 const char *long_source="G21 G90\nG64 P0.002\nG91\nM98 P10 L70\nM2\nO10\nG1 X0.02 F600\nM99\n";
 clock_calls=clock_mode=successor_cooperations=0;p4_program_set_clock(fake_clock);p4_program_set_yield(cooperate);CHECK(p4_program_clock()==fake_clock);
 CHECK(p4_plan_benchmark_run(&r,long_source,&m,&c));
 CHECK(r.ready&&r.motion_count==70&&r.successor_checked&&r.successor_required&&r.successor_ready&&r.successor_clock_valid&&r.successor_batches>0&&r.successor_batches<=128);
 CHECK(r.successor_us==100*r.successor_batches&&!r.successor_message_id);
 CHECK(successor_cooperations+1==r.successor_batches);
 CHECK(r.timing.compiler_us==100&&r.timing.resolved_us==100&&r.timing.lookahead_us==100&&r.timing.total_us==700);
 clock_calls=0;clock_mode=1;CHECK(!p4_plan_benchmark_run(&r,long_source,&m,&c));
 CHECK(r.ready&&r.successor_required&&!r.successor_ready&&r.successor_clock_valid&&r.successor_us>10000000&&r.successor_batches==1&&r.successor_message_id==PIPNC_DIAG_PLAN_SUCCESSOR_TIMEOUT);
 CHECK(r.timing.total_us==700&&!r.error.id);
 clock_calls=0;clock_mode=2;CHECK(!p4_plan_benchmark_run(&r,long_source,&m,&c));
 CHECK(r.ready&&r.successor_required&&!r.successor_ready&&!r.successor_clock_valid&&!r.successor_us&&r.successor_message_id==PIPNC_DIAG_PLAN_SUCCESSOR_CLOCK);
 clock_mode=0;p4_program_set_clock(NULL);CHECK(!p4_program_clock());
 CHECK(p4_plan_benchmark_run(&r,long_source,&m,&c)&&r.ready&&r.successor_ready&&!r.successor_clock_valid&&!r.successor_us);
 producer_mode=1;probe_calls=0;CHECK(!fault_injected_benchmark_run(&r,long_source,&m,&c));
 CHECK(r.ready&&r.successor_required&&!r.successor_ready&&r.successor_batches==1&&probe_calls==1&&r.successor_message_id==P4_MSG_STREAM_PREPARE);
 producer_mode=2;probe_calls=0;CHECK(!fault_injected_benchmark_run(&r,long_source,&m,&c));
 CHECK(r.ready&&r.successor_required&&!r.successor_ready&&r.successor_batches==128&&probe_calls==128&&r.successor_message_id==PIPNC_DIAG_PLAN_SUCCESSOR_BATCHES);
 producer_mode=0;p4_program_set_yield(NULL);
 /* A real source is fully prepared and then disposed, never executed. This
  * host pass does not promise that the same peak fits a 30-MiB MCU heap. */
 FILE *f=fopen("examples/haase-sphere-burnin-100mm-1mm.nc","rb");CHECK(f);char *source=malloc(P4_PROGRAM_SOURCE_MAX+1);CHECK(source);
 size_t n=fread(source,1,P4_PROGRAM_SOURCE_MAX,f);CHECK(!ferror(f)&&!fclose(f));source[n]=0;
 p4_program_set_clock(NULL);CHECK(p4_plan_benchmark_run(&r,source,&m,&c));
 CHECK(r.motion_count==7948&&r.event_count==6&&r.window_segments==P4_STREAM_WINDOW_SEGMENTS&&r.rolling&&!r.total_known&&isnan(r.planned_seconds)&&!r.timing.clock_valid&&!r.timing.total_us);
 CHECK(r.successor_checked&&r.successor_required&&r.successor_ready&&r.successor_batches>0&&!r.successor_clock_valid&&!r.successor_us);
 CHECK(!memcmp(&m,&saved,sizeof(m))&&!memcmp(&c,&cfg,sizeof(c)));
 printf("source %u bytes: %u motions/%u events, rolling%u segments, %u buffer bytes (excludesIR/peak), total_known%d\n",r.source_bytes,r.motion_count,r.event_count,r.window_segments,r.buffer_bytes,r.total_known);
 free(source);printf("P4 plan benchmark: %u checks passed; preparation only, no device\n",checks);return 0;
}
