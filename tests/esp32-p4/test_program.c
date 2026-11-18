/* Pure CPU0 preparation using the actual compiler/planner/config/control.
 * No SDK, I/O transport, Pi, or machine commands. Run from the repository root.
 * See Root's host runner for cJSON/OpenSSL include/library paths. */
#include "../../src/firmware/main/p4_program.h"
#include "../../src/firmware/main/p4_config.h"
#include "fixture_machine.h"
#include "../../src/backend/programs.h"
#include "../../src/backend/json.h"
#include <math.h>
#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"program check line%d: %s\n",__LINE__,#x);abort();}}while(0)
static TrajectorySegment prepared_segment(const P4Program *p,unsigned index){TrajectorySegment s;CHECK(p4_program_segment(p,index,&s));return s;}
static P4StreamSnapshot prepared_view(const P4Program *p){P4StreamSnapshot s;CHECK(p->stream);p4_stream_snapshot(p->stream,&s);return s;}
static P4MachineSettings machine;
static P4ControlConfig config;
static P4ControlSnapshot snapshot;
static unsigned cooperation_calls;
static void cooperate(void){cooperation_calls++;}
static int64_t timing_values[8];
static unsigned timing_calls,timing_length;
static const P4Program *timing_program;
static int64_t timing_clock(void){
 CHECK(timing_calls<timing_length);
 if(timing_program){
  if(timing_calls==1)CHECK(!timing_program->document&&!timing_program->ready);
  if(timing_calls==2)CHECK(timing_program->source&&!timing_program->stream);
  if(timing_calls==4||timing_calls==5)CHECK(timing_program->events&&timing_program->events->ready&&!timing_program->stream&&!timing_program->ready);
  if(timing_calls==6)CHECK(!timing_program->ready&&prepared_view(timing_program).ready);
  if(timing_calls==7)CHECK(!cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(timing_program->document,"preview"),"blocks"));
 }
 return timing_values[timing_calls++];
}
static void timing_script(const int64_t *values,unsigned length){CHECK(length<=8);memcpy(timing_values,values,length*sizeof(*values));timing_calls=0;timing_length=length;p4_program_set_clock(timing_clock);}
#ifdef P4_TEST_REFERENCE_COMPILER
extern cJSON *reference_native_program_request(const char*,const cJSON*,const cJSON*,const cJSON*,char*,size_t);
#endif
static const cJSON *field(const cJSON *j,const char *key){return cJSON_GetObjectItemCaseSensitive(j,key);}
static const char *string(const cJSON *j,const char *key){const cJSON *s=field(j,key);CHECK(cJSON_IsString(s));return s->valuestring;}
static void fixture(void){
 char error[192];CHECK(p4_test_machine_fixture(&machine,"src/firmware/Machine.example.ini",error,sizeof(error)));CHECK(p4_config_control(&machine,&config));
 memset(&snapshot,0,sizeof(snapshot));snapshot.configured=true;snapshot.epoch=17;snapshot.limits_revision=3;
 snapshot.reference_mask=snapshot.enable_mask=7;snapshot.mode=P4_CONTROL_HOLD;snapshot.finished=true;snapshot.sample_us=10000;
 for(unsigned i=0;i<3;i++)snapshot.output.control[i]=5;
}
static cJSON *tools(double diameter){
 cJSON *j=cJSON_Parse("{\"revision\":\"synthetic-tools-v1\",\"tools\":[{\"number\":1,\"name\":\"fixture\",\"diameter\":4,\"diameter_correction\":0}]}");CHECK(j);
 cJSON *row=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j,"tools"),0);
 cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(row,"diameter"),diameter);return j;
}
static cJSON *compiled_context(const char *source,const cJSON *table,int initial,const cJSON *context){
 cJSON *request=cJSON_CreateObject(),*profile=cJSON_CreateObject();CHECK(request&&profile);
 cJSON_AddStringToObject(request,"source",source);cJSON_AddNumberToObject(profile,"max_speed",100);cJSON_AddNumberToObject(profile,"acceleration",machine.axis[0].acceleration);
 if(context){for(const cJSON *v=context->child;v;v=v->next)CHECK(cJSON_AddItemToObject(request,v->string,cJSON_Duplicate(v,true)));}
 else if(initial){cJSON_AddNumberToObject(request,"tool_number",initial);cJSON_AddStringToObject(request,"tool_revision",string(table,"revision"));}
 char error[192];cJSON *doc=native_program_request("program_compile",request,table,profile,error,sizeof(error));
 if(!doc)fprintf(stderr,"compiler fixture: %s\n",error);
 CHECK(doc);
#ifdef P4_TEST_REFERENCE_COMPILER
 cJSON *reference=reference_native_program_request("program_compile",request,table,profile,error,sizeof(error));CHECK(reference);
 CHECK(!strcmp(string(field(doc,"preview"),"document_key"),string(field(reference,"preview"),"document_key")));
 char *a=cJSON_PrintUnformatted(doc),*b=cJSON_PrintUnformatted(reference);CHECK(a&&b&&!strcmp(a,b));free(a);free(b);cJSON_Delete(reference);
#endif
 cJSON_Delete(request);cJSON_Delete(profile);return doc;
}
static cJSON *compiled(const char *source,const cJSON *table,int initial){return compiled_context(source,table,initial,NULL);}
static void assert_key(const P4Program *p,const char *source,const cJSON *table,int initial){
 cJSON *doc=compiled(source,table,initial);CHECK(!strcmp(p->key,string(field(doc,"preview"),"document_key")));
 CHECK(!strcmp(p4_program_source(p),source));cJSON_Delete(doc);
}
static void lines_and_override(void){
 fixture();P4Program p={0};const char source[]="G90\nG0 X1\nG1 X21 F1200\nM2\n";
 CHECK(p4_program_prepare(&p,source,"line",100,&machine,&config,&snapshot,true,100));
 CHECK(p.ready&&p.motion_count==2&&p.event_count==2);CHECK(prepared_view(&p).ready&&!prepared_view(&p).active&&!prepared_view(&p).fault);
 CHECK(prepared_segment(&p,0).rapid&&prepared_segment(&p,0).feed==0.);
 CHECK(!prepared_segment(&p,1).rapid&&prepared_segment(&p,1).feed==20.);
 CHECK(prepared_segment(&p,1).end[0]==21.);CHECK(p.epoch==17&&p.limits_revision==3);
 assert_key(&p,source,NULL,0);double original_total=p.estimated_seconds;
 /* Own-source reprepare previously freed this source before the compile. */
 const char *owned=p4_program_source(&p);
 CHECK(p4_program_prepare(&p,owned,p.name,101,&machine,&config,&snapshot,true,50));
 CHECK(p.ready&&!prepared_view(&p).override_preparing&&prepared_view(&p).override_percent==50.);
 CHECK(prepared_segment(&p,0).feed==0.&&prepared_segment(&p,1).feed==20.);CHECK(p.estimated_seconds>original_total);
 p4_program_dispose(&p);CHECK(!p.stream&&!p.events&&!p.document&&!p.ready);
}
static void planes_and_helices(void){
 const char *source[]={
  "G90\nG0 X10 Y10 Z10\nG17 G3 X20 Y20 Z12 I0 J10 F600\nM2\n",
  "G90\nG0 X10 Y10 Z10\nG18 G2 X20 Y12 Z20 I0 K10 F600\nM2\n",
  "G90\nG0 X10 Y10 Z10\nG19 G3 X12 Y20 Z20 J0 K10 F600\nM2\n"};
 for(unsigned i=0;i<3;i++){
  fixture();P4Program p={0};CHECK(p4_program_prepare(&p,source[i],"helix",110+i,&machine,&config,&snapshot,true,100));
  CHECK(p.motion_count==2&&p.ready);TrajectorySegment segment=prepared_segment(&p,1);const TrajectorySegment *s=&segment;
  CHECK(s->kind==2&&s->plane==(int)(17+i));CHECK(fabs(fabs(s->sweep)-TRAJECTORY_PI/2)<1e-12);
  unsigned axes[3];trajectory_axes(s->plane,axes);CHECK(s->end[axes[2]]-s->start[axes[2]]==2.);
  CHECK(fabs(hypot(s->start[axes[0]]-s->center[axes[0]],s->start[axes[1]]-s->center[axes[1]])-10.)<1e-12);
  assert_key(&p,source[i],NULL,0);p4_program_dispose(&p);
 }
 fixture();P4Program p={0};const char *full="G90\nG0 X10 Y10 Z10\nG17 G3 Z15 I0 J10 F600\nM2\n";
 CHECK(p4_program_prepare(&p,full,"fullhelix",120,&machine,&config,&snapshot,true,100));
 CHECK(fabs(prepared_segment(&p,1).sweep-2*TRAJECTORY_PI)<1e-12);CHECK(prepared_segment(&p,1).end[2]==15.);
 CHECK(fabs(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p.document,"preview"),"length_mm")->valuedouble-(sqrt(300.)+hypot(20.*TRAJECTORY_PI,5.)))<1e-7);p4_program_dispose(&p);
}
static void events_and_barriers(void){
 fixture();P4Program p={0};const char *source="G90\nG64 P0.1\nM3\nG1 X10 F600\nG4 P0.01\nG1 Y10\nM0\nM8\nG1 X20\nM5\nM9\nM2\n";
 CHECK(p4_program_prepare(&p,source,"events",130,&machine,&config,&snapshot,true,100));CHECK(p.motion_count==3&&p.event_count==8);
 CHECK(p.events->ready&&!p.events->active&&p.events->loaded==8);CHECK(p.events->events[0].boundary==0&&p.events->events[0].aux_mask==1);
 CHECK(p.events->events[1].kind==PROGRAM_EVENT_DWELL&&p.events->events[1].boundary==1&&p.events->events[1].seconds==.01);
 CHECK(p.events->events[2].kind==PROGRAM_EVENT_WAIT&&p.events->events[2].boundary==2);
 CHECK(p.events->events[3].aux_mask==3&&p.events->events[4].aux_mask==2&&p.events->events[5].aux_mask==0);
 CHECK(prepared_segment(&p,0).barrier_after&&prepared_segment(&p,1).barrier_after&&prepared_segment(&p,2).barrier_after);
 /* Event boundaries retain their required native stop semantics. */CHECK(p.events->total_dwell_seconds==.01);
 p4_program_dispose(&p);
 const char *only="M3\nG4 P0.01\nM0\nM5\nM2\n";
 CHECK(p4_program_prepare(&p,only,"onlyevents",131,&machine,&config,&snapshot,true,50));
 CHECK(p.ready&&p.motion_count==0&&p.events->motion_count==0&&p.events->ready&&p.event_count==6);
 CHECK(p.estimated_seconds==.01);CHECK(program_events_start(p.events,p.id,true,0)==0);
 CHECK(program_events_step(p.events,p.id,0,.001,true,0,false)==0);CHECK(p.events->aux_mask==1&&!p.events->waiting);
 CHECK(program_events_step(p.events,p.id,0,.001,true,1,false)==0);
 unsigned cycles=0;while(!p.events->waiting&&cycles++<100)CHECK(program_events_step(p.events,p.id,0,.001,true,1,false)==0);
 CHECK(p.events->waiting&&p.events->wait_nonce);unsigned event=p.events->index;uint64_t nonce=p.events->wait_nonce;
 CHECK(program_events_start(p.events,p.id,true,1)==0);CHECK(p.events->waiting&&p.events->index==event); /* RUN never ACKs M0 */
 CHECK(program_events_ack(p.events,p.id,event,nonce+1)<0&&p.events->waiting);
 CHECK(program_events_ack(p.events,p.id,event,nonce)==0);CHECK(program_events_step(p.events,p.id,0,.001,true,1,false)==0);
 while(!p.events->finished&&cycles++<200)CHECK(program_events_step(p.events,p.id,0,.001,true,p.events->aux_mask,false)==0);
 CHECK(p.events->finished&&p.events->aux_mask==0);p4_program_dispose(&p);
}
static void unsupported_and_admission(void){
 const char *bad[]={"T1 M6\nG1 X10 F600\n","M3 S1000\nG1 X10 F600\n","M4\n","G1 X401 F600\n","G1 X1 F0\n"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){fixture();P4Program p={0};CHECK(!p4_program_prepare(&p,bad[i],"bad",150+i,&machine,&config,&snapshot,true,100));CHECK(!p.ready&&(p.message.id||p.error.id));p4_program_dispose(&p);}
 fixture();P4Program p={0};const char *line="G1 X10 F600\nM2\n";
 for(unsigned i=0;i<14;i++){
  P4ControlSnapshot s=snapshot;
  switch(i){case 0:s.reference_mask=0;break;case 1:s.fault=true;break;case 2:s.epoch=0;break;case 3:s.limits_revision=0;break;case 4:s.enable_mask=3;break;case 5:s.output.control[0]=1;break;case 6:s.output.velocity[2]=1;break;case 7:s.output.aux_mask=1;break;case 8:s.planned_velocity[0]=NAN;break;case 9:s.output_velocity[1]=.01;break;case 10:s.recovery_active=true;break;case 11:s.program_active=true;break;case 12:s.program_attached=true;break;case 13:s.configured=false;break;}
  CHECK(!p4_program_prepare(&p,line,"reject",170+i,&machine,&config,&s,true,100));CHECK(!p.ready);p4_program_dispose(&p);
 }
 P4ControlSnapshot changed=snapshot;changed.position_count[0]=3;CHECK(!p4_program_prepare(&p,line,"mismatch",190,&machine,&config,&changed,true,100));CHECK(p.error.id==PIPNC_DIAG_PROGRAM_21009);p4_program_dispose(&p);
 changed=snapshot;changed.program_attached=true;changed.program_finished=true;CHECK(p4_program_prepare(&p,line,"completedprevious",191,&machine,&config,&changed,true,100));p4_program_dispose(&p);
 changed=snapshot;changed.reference_mask=0;CHECK(p4_program_prepare(&p,line,"preview",192,&machine,&config,&changed,false,100));CHECK(p.document&&!p.ready&&!p.stream&&!p.events);assert_key(&p,line,NULL,0);p4_program_dispose(&p);
 CHECK(!p4_program_prepare(&p,line,"invalidpercent",193,&machine,&config,&snapshot,true,NAN));CHECK(!p.ready);p4_program_dispose(&p);
}
static void compensated_tools(void){
 const char *contour[]={
  "G21 G90 G17 G94 G40\nT1\nG0 Z2\nG1 Z-0.2 F60\nG41 D1\nG1 X10 Y0 F120\nG3 I-10 J0\nG0 Z2\nG40\nG0 X20 Y0\nM2\n",
  "G21 G90 G17 G94 G40\nT1\nG0 Z2\nG0 X10 Y-10\nG1 Z-0.2 F60\nG42 D1\nG1 X10 Y0 F120\nG3 I-10 J0\nG0 Z2\nG40\nG0 X10 Y-10\nM2\n"};
 for(unsigned i=0;i<2;i++){
  fixture();for(unsigned a=0;a<3;a++)snapshot.position_count[a]=(a==2?10:100)*1280;
  /* A real selected workspace point, not a forged derived offset. */
  const char pos[]="[pos]\nversion=1\nsections=3\n[position.A]\nx_mm=100\ny_mm=100\nz_mm=10\n[workspace]\nselected_x=1\nselected_y=1\nselected_z=1\nmin_slot_x=0\nmin_slot_y=0\nmin_slot_z=0\nmax_slot_x=0\nmax_slot_y=0\nmax_slot_z=0\nlimits_enabled=0\nz_guard=0\n";
  PipNcDiagnostic error={0};CHECK(p4_pos_settings_parse(&machine,&machine,pos,sizeof(pos)-1,&error));CHECK(p4_config_control(&machine,&config));
  cJSON *table=tools(4.);char *before=cJSON_PrintUnformatted(table);CHECK(before);P4Program p={0};
  CHECK(p4_program_prepare_with_tools(&p,contour[i],"compensation",200+i,&machine,&config,&snapshot,true,100,table,1));
  bool found=false;for(unsigned s=0;s<p.motion_count;s++)if(prepared_segment(&p,s).kind==2){TrajectorySegment segment=prepared_segment(&p,s);const TrajectorySegment *a=&segment;double r=hypot(a->start[0]-a->center[0],a->start[1]-a->center[1]);CHECK(fabs(r-(i?12.:8.))<1e-9);found=true;}
  CHECK(found);CHECK(p.initial_tool==1&&!strcmp(p.tools_revision,"synthetic-tools-v1")&&strlen(p.tools_key)==64);
  assert_key(&p,contour[i],table,1);char *after=cJSON_PrintUnformatted(table);CHECK(after&&!strcmp(before,after));free(before);free(after);p4_program_dispose(&p);cJSON_Delete(table);
 }
 fixture();P4Program p={0};cJSON *table=tools(4.);
 CHECK(!p4_program_prepare_with_tools(&p,"G41 D1\nG3 X0 Y10 I-10 J0 F120\nG40\nG0 X20\n","badcomp",220,&machine,&config,&snapshot,true,100,table,1));CHECK(!p.ready);p4_program_dispose(&p);
 CHECK(!p4_program_prepare_with_tools(&p,"G1 X10 F600\n","badinitial",221,&machine,&config,&snapshot,true,100,table,2));p4_program_dispose(&p);
 CHECK(!p4_program_prepare_with_tools(&p,"G1 X10 F600\n","missingtools",222,&machine,&config,&snapshot,true,100,NULL,1));p4_program_dispose(&p);cJSON_Delete(table);
}
static void compiler_tool_context(void){
 fixture();const char *source="G1 X10 F600\nM2\n";cJSON *table=tools(4.);P4Program p={0};
 const char *contexts[]={"{\"preview_tool_diameter\":1}","{\"preview_tool_diameter\":2.5}","{\"preview_tool_diameter\":null}","{\"tool_number\":1,\"tool_revision\":\"synthetic-tools-v1\"}","{}"};
 char previous[65]={0};
 for(unsigned i=0;i<sizeof(contexts)/sizeof(*contexts);i++){
  cJSON *context=cJSON_Parse(contexts[i]);CHECK(context);char *before=cJSON_PrintUnformatted(context);CHECK(before);
  cJSON *doc=compiled_context(source,table,1,context);
  CHECK(p4_program_prepare_with_context(&p,source,"context",300+i,&machine,&config,&snapshot,true,100,table,1,context));
  CHECK(p.ready&&!strcmp(p.key,string(field(doc,"preview"),"document_key")));
  const cJSON *drawing=field(p.document,"preview_context");cJSON *profile=p4_program_profile(&machine);CHECK(profile);
  CHECK(cJSON_IsObject(drawing)&&cJSON_GetArraySize(drawing)==2);
  CHECK(cJSON_Compare(field(drawing,"tools"),table,true)&&cJSON_Compare(field(drawing,"profile"),profile,true));cJSON_Delete(profile);
  CHECK(p.initial_tool==(i==3?1:0));
  if(i==0)snprintf(previous,sizeof(previous),"%s",p.key);
  if(i==1)CHECK(strcmp(previous,p.key)); /* Drawing diameter belongs to identity. */
  char *after=cJSON_PrintUnformatted(context);CHECK(after&&!strcmp(before,after));
  cJSON_free(before);cJSON_free(after);cJSON_Delete(context);cJSON_Delete(doc);p4_program_dispose(&p);
 }
 /* Explicit NULL retains the historical selected-tool behavior/key. */
 CHECK(p4_program_prepare_with_context(&p,source,"legacy-null",310,&machine,&config,&snapshot,true,100,table,1,NULL));assert_key(&p,source,table,1);p4_program_dispose(&p);
 CHECK(p4_program_prepare(&p,source,"no-tools",311,&machine,&config,&snapshot,false,100));
 CHECK(cJSON_IsNull(field(field(p.document,"preview_context"),"tools")));p4_program_dispose(&p);
 const char *invalid[]={"[]","{\"source\":\"different\"}","{\"preview_tool_diameter\":1,\"preview_tool_diameter\":2}","{\"preview_tool_diameter\":true}","{\"preview_tool_diameter\":0}","{\"tool_number\":1,\"tool_revision\":\"stale\"}","{\"tool_revision\":\"synthetic-tools-v1\"}","{\"tool_number\":null}","{\"unknown\":1}"};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++){
  cJSON *context=cJSON_Parse(invalid[i]);CHECK(context);
  CHECK(!p4_program_prepare_with_context(&p,source,"bad-context",320+i,&machine,&config,&snapshot,true,100,table,1,context));CHECK(!p.ready&&(p.message.id||p.error.id));
  cJSON_Delete(context);p4_program_dispose(&p);
 }
 /* Both caller source and context may belong to the old displayed document. */
 CHECK(p4_program_prepare(&p,source,"old-context",340,&machine,&config,&snapshot,true,100));
 cJSON *owned=cJSON_Parse("{\"preview_tool_diameter\":3.25}");CHECK(owned&&cJSON_AddItemToObject(p.document,"caller_context",owned));
 cJSON *reference=compiled_context(source,table,1,owned);
 CHECK(p4_program_prepare_with_context(&p,p4_program_source(&p),p.name,341,&machine,&config,&snapshot,true,100,table,1,owned));
 CHECK(!strcmp(p.key,string(field(reference,"preview"),"document_key")));cJSON_Delete(reference);p4_program_dispose(&p);cJSON_Delete(table);
}
static void handed_off_ownership(void){
 fixture();P4Program p={0};CHECK(p4_program_prepare(&p,"G1 X10 F600\nM2\n","owned",240,&machine,&config,&snapshot,true,100));
 P4Stream *t=p.stream;ProgramEventsState *e=p.events;cJSON *doc=p.document;p.handed_off=true;
 p4_program_dispose(&p);CHECK(p.stream==t&&p.events==e&&p.document==doc&&p.ready);
 CHECK(!p4_program_prepare(&p,"G1 X20 F600\n","new",241,&machine,&config,&snapshot,true,100));CHECK(p.id==240&&p.stream==t);
 p.handed_off=false;p4_program_dispose(&p);CHECK(!p.stream&&!p.events&&!p.document);
}
static void stale_binding(void){
 fixture();P4Program p={0};CHECK(p4_program_prepare(&p,"G1 X10 F600\nM2\n","binding",260,&machine,&config,&snapshot,true,100));
 CHECK(p4_program_binding_matches(&p,&snapshot));
 for(unsigned i=0;i<6;i++){
  P4ControlSnapshot s=snapshot;
  switch(i){case 0:s.epoch++;break;case 1:s.limits_revision++;break;case 2:s.origin_count[0]++;break;case 3:s.position_count[1]+=3;break;case 4:s.command_id=p.id;break;case 5:s.sample_us=0;break;}
  CHECK(!p4_program_binding_matches(&p,&s));
 }
 P4ControlSnapshot quiet=snapshot;quiet.position_count[2]=2;CHECK(p4_program_binding_matches(&p,&quiet));
 p.handed_off=true;CHECK(!p4_program_binding_matches(&p,&snapshot));p.handed_off=false;
 /* Synthetic fresh HOLD context to exercise the REAL native handoff guard.
  * No HOME/fake motion is executed by this CPU0 preparation test. */
 P4Control owner={0};CHECK(p4_control_init(&owner,snapshot.epoch,&config));
 owner.limits_revision=snapshot.limits_revision;
 owner.have_sample=true;owner.sample_us=10000;owner.input.fresh=owner.input.operational=true;
 owner.home.reference_mask=owner.enable_mask=7;owner.mode=P4_CONTROL_HOLD;
 for(unsigned a=0;a<3;a++){owner.input.actual_control[a]=owner.output.control[a]=5;owner.hold_valid[a]=true;}
 CHECK(p4_control_attach_program(&owner,p.stream,p.events)==0);owner.events=NULL;owner.stream=NULL;
 owner.config.trajectory.kv[0]+=1.;CHECK(p4_control_attach_program(&owner,p.stream,p.events)<0);owner.config=config;
 owner.raw_count[0]=3;CHECK(p4_control_attach_program(&owner,p.stream,p.events)<0);owner.raw_count[0]=0;
 owner.command_id=p.id;CHECK(p4_control_attach_program(&owner,p.stream,p.events)<0);
 p4_program_dispose(&p);
}
static void preparation_timing(void){
 fixture();P4Program p={0};const char *source="G1 X10 F600\nM2\n";
 const int64_t success[]={0,10,110,200,300,400,600,1000};timing_script(success,8);timing_program=&p;
 CHECK(p4_program_prepare(&p,source,"timed",900,&machine,&config,&snapshot,true,100));timing_program=NULL;
 CHECK(timing_calls==8&&p.ready&&p.timing.clock_valid&&p.timing.compiler_us==100&&p.timing.resolved_us==100&&p.timing.lookahead_us==200&&p.timing.total_us==1000);
 assert_key(&p,source,NULL,0);p4_program_dispose(&p);
 const int64_t early[]={0,10,30,50};timing_script(early,4);
 CHECK(!p4_program_prepare(&p,"G999\n","compile-failed",901,&machine,&config,&snapshot,true,100));
 CHECK(p.error.id&&timing_calls==4&&p.timing.clock_valid&&p.timing.compiler_us==20&&!p.timing.resolved_us&&!p.timing.lookahead_us&&p.timing.total_us==50);p4_program_dispose(&p);
 timing_script(success,8);CHECK(!p4_program_prepare(&p,"G1 X1000 F600\n","geometry-failed",902,&machine,&config,&snapshot,true,100));
 CHECK(timing_calls==8&&!p.ready&&p.timing.compiler_us==100&&p.timing.resolved_us==100&&p.timing.lookahead_us==200&&p.timing.total_us==1000);p4_program_dispose(&p);
 timing_script(early,4);CHECK(p4_program_prepare(&p,source,"preview-only",903,&machine,&config,&snapshot,false,100));
 CHECK(timing_calls==4&&!p.ready&&p.timing.compiler_us==20&&!p.timing.resolved_us&&!p.timing.lookahead_us&&p.timing.total_us==50);p4_program_dispose(&p);
 const int64_t input_bad[]={100,150};timing_script(input_bad,2);CHECK(!p4_program_prepare(&p,NULL,"missing",904,&machine,&config,&snapshot,true,100));
 CHECK(timing_calls==2&&p.timing.total_us==50&&!p.timing.compiler_us);p4_program_dispose(&p);
 const int64_t clock_bad[]={-1,10,5,200,300,400,600,1000};timing_script(clock_bad,8);
 CHECK(p4_program_prepare(&p,source,"bad-clock-only",905,&machine,&config,&snapshot,true,100));
 CHECK(p.ready&&!p.timing.clock_valid&&!p.timing.compiler_us&&!p.timing.total_us);p4_program_dispose(&p);
 p4_program_set_clock(NULL);CHECK(p4_program_prepare(&p,source,"untimed",906,&machine,&config,&snapshot,true,100));
 CHECK(!p.timing.clock_valid&&!p.timing.compiler_us&&!p.timing.resolved_us&&!p.timing.lookahead_us&&!p.timing.total_us);p4_program_dispose(&p);
}
static void json_parity(const cJSON *value){
 native_program_set_yield(NULL);char *old=cJSON_PrintUnformatted(value),*fast=native_program_json_print(value);
 CHECK((!old&&!fast)||(old&&fast&&!strcmp(old,fast)));cJSON_free(fast);
 cooperation_calls=0;native_program_set_yield(cooperate);char *next=native_program_json_print(value);
 CHECK((!old&&!next)||(old&&next&&!strcmp(old,next)));if(value)CHECK(cooperation_calls>0);
 native_program_set_yield(NULL);char *unchanged=cJSON_PrintUnformatted(value);CHECK((!old&&!unchanged)||(old&&unchanged&&!strcmp(old,unchanged)));
 cJSON_free(old);cJSON_free(next);cJSON_free(unchanged);
}
static char *precise_reference(const cJSON *value){
 if(!value)return NULL;
 cJSON *copy=cJSON_Duplicate(value,true);CHECK(copy);
 if(!native_json_precise_numbers(copy)){cJSON_Delete(copy);return NULL;}
 char *text=cJSON_PrintUnformatted(copy);cJSON_Delete(copy);return text;
}
static void json_precise_parity(const cJSON *value){
 native_program_set_yield(NULL);
 char *before=cJSON_PrintUnformatted(value),*expected=precise_reference(value),*actual=native_program_json_print_precise(value);
 CHECK((!expected&&!actual)||(expected&&actual&&!strcmp(expected,actual)));
 cooperation_calls=0;native_program_set_yield(cooperate);char *next=native_program_json_print_precise(value);
 CHECK((!expected&&!next)||(expected&&next&&!strcmp(expected,next)));if(value)CHECK(cooperation_calls>0);
 native_program_set_yield(NULL);char *after=cJSON_PrintUnformatted(value);
 CHECK((!before&&!after)||(before&&after&&!strcmp(before,after)));
 size_t length=expected?strlen(expected):0,capacity=expected?length+1:32;
 unsigned char *storage=malloc(capacity+2);CHECK(storage);memset(storage,0xa5,capacity+2);char *buffer=(char*)storage+1;size_t written=99;
 bool ok=native_program_json_write_precise(value,buffer,capacity,&written);CHECK(ok==(expected!=NULL));
 CHECK(storage[0]==0xa5&&storage[capacity+1]==0xa5);
 if(expected){
  CHECK(written==length&&!memcmp(buffer,expected,length+1));CHECK(native_program_json_write_precise(value,buffer,capacity,NULL));
  memset(storage,0xa5,capacity+2);written=99;CHECK(!native_program_json_write_precise(value,buffer,length,&written)&&written==0);
  CHECK(storage[0]==0xa5&&storage[capacity+1]==0xa5);if(length)CHECK(buffer[0]==0);
 }else CHECK(written==0&&buffer[0]==0);
 memset(storage,0xa5,capacity+2);written=99;CHECK(!native_program_json_write_precise(value,buffer,0,&written)&&written==0&&storage[1]==0xa5);
 written=99;CHECK(!native_program_json_write_precise(value,NULL,capacity,&written)&&written==0);
 free(storage);
 cJSON_free(before);cJSON_free(expected);cJSON_free(actual);cJSON_free(next);cJSON_free(after);
}
static unsigned json_allocations,json_frees,json_live,json_fail_at;
static void *json_test_malloc(size_t size){json_allocations++;if(json_allocations==json_fail_at)return NULL;void *p=malloc(size);if(p)json_live++;return p;}
static void json_test_free(void *p){if(p){CHECK(json_live>0);json_live--;json_frees++;}free(p);}
static void json_cooperation(void){
 cJSON *doc=cJSON_CreateObject(),*numbers=cJSON_AddArrayToObject(doc,"numbers");CHECK(doc&&numbers);
 const double values[]={0.,-0.,1.0000000000000002,254.00000000004348,DBL_MIN,DBL_MAX,0x1p-1074,(double)INT_MIN,(double)INT_MAX,1e-200,1e200};
 for(unsigned i=0;i<sizeof(values)/sizeof(*values);i++)CHECK(cJSON_AddItemToArray(numbers,cJSON_CreateNumber(values[i])));
 for(unsigned i=0;i<3;i++){cJSON *n=cJSON_CreateNumber(0);CHECK(n);n->valuedouble=i==0?NAN:i==1?INFINITY:-INFINITY;CHECK(cJSON_AddItemToArray(numbers,n));}
 CHECK(cJSON_AddStringToObject(doc,"escaped\"key\\ä","UTF8 ä€🙂 / \\ \" \b\f\n\r\t\x01"));CHECK(cJSON_AddBoolToObject(doc,"yes",true));CHECK(cJSON_AddBoolToObject(doc,"no",false));CHECK(cJSON_AddNullToObject(doc,"nil"));
 CHECK(cJSON_AddArrayToObject(doc,"emptyArray"));CHECK(cJSON_AddObjectToObject(doc,"emptyObject"));CHECK(cJSON_AddRawToObject(doc,"raw","[1,{\"raw\":false}]"));
 CHECK(cJSON_AddNumberToObject(doc,"duplicate",1));CHECK(cJSON_AddNumberToObject(doc,"duplicate",2));
 char long_value[6001];for(unsigned i=0;i<sizeof(long_value)-1;i++)long_value[i]=i%7==0?'\n':i%7==1?'"':i%7==2?'\\':'a';long_value[sizeof(long_value)-1]=0;
 CHECK(cJSON_AddStringToObject(doc,long_value,long_value));cJSON *reference=cJSON_Parse("{\"reference\":[1,true,null]}");CHECK(reference&&cJSON_AddItemReferenceToObject(doc,"reference",reference));
 cJSON *deep=cJSON_AddArrayToObject(doc,"deep");for(unsigned i=0;i<128;i++){cJSON *child=cJSON_CreateArray();CHECK(child&&cJSON_AddItemToArray(deep,child));deep=child;}
 json_parity(doc);json_parity(numbers);json_parity(NULL);cJSON invalid={0};json_parity(&invalid);
 cJSON raw_null={.type=cJSON_Raw};json_parity(&raw_null);cJSON empty_string={.type=cJSON_String};json_parity(&empty_string);
 json_precise_parity(doc);json_precise_parity(numbers);json_precise_parity(NULL);json_precise_parity(&invalid);json_precise_parity(&raw_null);json_precise_parity(&empty_string);
 /* Exact round-trip tokens differ intentionally from cJSON's usual compact
  * epsilon-equal formatting; signbit/type/valueint remain owned by the input. */
 char *precise=native_program_json_print_precise(numbers);CHECK(precise&&strstr(precise,"[0,-0,1.0000000000000002,254.00000000004349,"));
 CHECK(cJSON_IsNumber(cJSON_GetArrayItem(numbers,1))&&signbit(cJSON_GetArrayItem(numbers,1)->valuedouble));
 CHECK(cJSON_IsNumber(cJSON_GetArrayItem(numbers,11))&&isnan(cJSON_GetArrayItem(numbers,11)->valuedouble));cJSON_free(precise);
 /* Inject failure at every allocation in the real cooperative writer,
  * including variable-length string fallback and frame/output growth. */
 char *bounded_reference=precise_reference(doc);CHECK(bounded_reference);size_t bounded_capacity=strlen(bounded_reference)+1;
 char *bounded_buffer=malloc(bounded_capacity);CHECK(bounded_buffer);
 cJSON_Hooks hooks={json_test_malloc,json_test_free};cJSON_InitHooks(&hooks);native_program_set_yield(cooperate);
 json_allocations=json_frees=json_live=json_fail_at=0;char *text=native_program_json_print(doc);CHECK(text);cJSON_free(text);unsigned allocations=json_allocations;CHECK(!json_live&&allocations>3&&allocations<1000);
 for(unsigned failure=1;failure<=allocations;failure++){json_allocations=json_frees=json_live=0;json_fail_at=failure;CHECK(!native_program_json_print(doc));CHECK(!json_live);}
 /* Precise mode must be iterative even with no hook, with every allocation
  * failure cleaning both traversal frames and partially grown output. */
 for(unsigned hook=0;hook<2;hook++){
  native_program_set_yield(hook?cooperate:NULL);json_allocations=json_frees=json_live=json_fail_at=0;
  text=native_program_json_print_precise(doc);CHECK(text);cJSON_free(text);allocations=json_allocations;CHECK(!json_live&&allocations>3&&allocations<1000);
  for(unsigned failure=1;failure<=allocations;failure++){json_allocations=json_frees=json_live=0;json_fail_at=failure;CHECK(!native_program_json_print_precise(doc));CHECK(!json_live);}
 }
 for(unsigned hook=0;hook<2;hook++){
  native_program_set_yield(hook?cooperate:NULL);json_allocations=json_frees=json_live=json_fail_at=0;size_t written=99;
  CHECK(native_program_json_write_precise(doc,bounded_buffer,bounded_capacity,&written));CHECK(!strcmp(bounded_buffer,bounded_reference)&&written+1==bounded_capacity&&!json_live);
  allocations=json_allocations;CHECK(allocations>0&&allocations<1000);
  for(unsigned failure=1;failure<=allocations;failure++){
   json_allocations=json_frees=json_live=0;json_fail_at=failure;written=99;
   CHECK(!native_program_json_write_precise(doc,bounded_buffer,bounded_capacity,&written)&&written==0&&bounded_buffer[0]==0&&!json_live);
  }
 }
 cJSON_InitHooks(NULL);free(bounded_buffer);cJSON_free(bounded_reference);
 cJSON_InitHooks(NULL);native_program_set_yield(NULL);cJSON_Delete(doc);cJSON_Delete(reference);
 cJSON *many=cJSON_CreateArray();CHECK(many);for(unsigned i=0;i<1000;i++)CHECK(cJSON_AddItemToArray(many,cJSON_CreateNumber(i*.123456789)));
 cJSON_InitHooks(&hooks);native_program_set_yield(cooperate);json_allocations=json_frees=json_live=json_fail_at=0;text=native_program_json_print(many);CHECK(text);CHECK(json_allocations<32);cJSON_free(text);CHECK(!json_live);
 for(unsigned hook=0;hook<2;hook++){
  native_program_set_yield(hook?cooperate:NULL);json_allocations=json_frees=json_live=json_fail_at=0;text=native_program_json_print_precise(many);
  CHECK(text&&json_allocations<32);cJSON_free(text);CHECK(!json_live);
 }
 cJSON_InitHooks(NULL);native_program_set_yield(NULL);cJSON_Delete(many);
}
static void actual_example_cooperation(void){
 static const char *names[]={"haase-sphere-burnin-100mm-1mm.nc","haase-xyz-check-20mm.nc","haase-fullspeed-axes.nc","lupus-demo.nc","subprogram-pattern.nc","cutter-circle-inside.nc","cutter-circle-outside.nc"};
 fixture();cJSON *table=tools(4.);
 for(unsigned i=0;i<sizeof(names)/sizeof(*names);i++){
  char path[256];snprintf(path,sizeof(path),"examples/%s",names[i]);FILE *f=fopen(path,"rb");CHECK(f);char *source=malloc(P4_PROGRAM_SOURCE_MAX+2);CHECK(source);size_t bytes=fread(source,1,P4_PROGRAM_SOURCE_MAX+1,f);CHECK(!ferror(f)&&!fclose(f)&&bytes<=P4_PROGRAM_SOURCE_MAX);source[bytes]=0;
  p4_program_set_yield(NULL);cJSON *old=compiled(source,table,1);char *expected=cJSON_PrintUnformatted(old);CHECK(expected);char key[65];snprintf(key,sizeof(key),"%s",string(field(old,"preview"),"document_key"));cJSON_Delete(old);
  cooperation_calls=0;p4_program_set_yield(cooperate);cJSON *next=compiled(source,table,1);CHECK(cooperation_calls>0);CHECK(!strcmp(key,string(field(next,"preview"),"document_key")));unsigned before_print=cooperation_calls;
  char *actual=native_program_json_print(next);CHECK(actual&&!strcmp(actual,expected)&&cooperation_calls>before_print);
  printf("cooperative parity %s: %zu JSON bytes, %u cooperation points\n",names[i],strlen(actual),cooperation_calls);
  json_precise_parity(next);CHECK(!strcmp(key,string(field(next,"preview"),"document_key")));
  cJSON_free(expected);cJSON_free(actual);cJSON_Delete(next);free(source);p4_program_set_yield(NULL);
 }
 cJSON_Delete(table);
}
int main(void){lines_and_override();planes_and_helices();events_and_barriers();unsupported_and_admission();compensated_tools();compiler_tool_context();handed_off_ownership();stale_binding();preparation_timing();json_cooperation();actual_example_cooperation();printf("p4_program: %u checks passed (pure compiler/planner; no device)\n",checks);return 0;}
