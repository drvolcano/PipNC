/* Prepare the actual checked-in NC examples through the P4 compiler/planner.
 * Host only: no SDK, transport, RT clock, drive input or motion execution.
 * Run from the repository root. Link the same sources as test_program.c. */
#include "../../src/firmware/main/p4_program.h"
#include "../../src/firmware/main/p4_config.h"
#include "fixture_machine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/sha.h>

static unsigned checks,yields;
static const char *context="fixture";
static char error[256];
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"example %s line%d: %s (%s)\n",context,__LINE__,#x,error);abort();}}while(0)
static void cooperative_yield(void){yields++;}
static char *load(const char *path,size_t maximum,size_t *length){
    FILE *f=fopen(path,"rb");CHECK(f);char *text=malloc(maximum+2);CHECK(text);
    *length=fread(text,1,maximum+1,f);CHECK(!ferror(f));CHECK(!fclose(f));CHECK(*length<=maximum);
    CHECK(!memchr(text,0,*length));text[*length]=0;return text;
}
static void fixture(P4MachineSettings *machine,P4ControlConfig *config,P4ControlSnapshot *snapshot,const double origin[3]){
    CHECK(p4_test_machine_fixture(machine,"src/firmware/Machine.example.ini",error,sizeof(error)));
    char source[P4_SETTINGS_MAX_BYTES+1];int bytes=snprintf(source,sizeof(source),
        "[pos]\nversion=1\nsections=15\n[position.A]\nx_mm=%.17g\ny_mm=%.17g\nz_mm=%.17g\n"
        "[position.B]\nx_mm=0\ny_mm=0\nz_mm=0\n"
        "[position.C]\nx_mm=400\ny_mm=400\nz_mm=125\n"
        "[workspace]\nselected_x=1\nselected_y=1\nselected_z=1\n"
        "min_slot_x=2\nmin_slot_y=2\nmin_slot_z=2\n"
        "max_slot_x=3\nmax_slot_y=3\nmax_slot_z=3\nlimits_enabled=1\nz_guard=0\n",
        origin[0],origin[1],origin[2]);
    PipNcDiagnostic diagnostic={0};CHECK(bytes>0&&(size_t)bytes<sizeof(source));CHECK(p4_pos_settings_parse(machine,machine,source,(size_t)bytes,&diagnostic));
    CHECK(machine->motion_config_valid&&p4_config_control(machine,config));
    CHECK(config->work_enabled&&config->work.max[1]==400.);
    memset(snapshot,0,sizeof(*snapshot));snapshot->configured=true;snapshot->epoch=23;snapshot->limits_revision=7;
    snapshot->reference_mask=snapshot->enable_mask=7;snapshot->mode=P4_CONTROL_HOLD;snapshot->finished=true;snapshot->sample_us=1000;
    for(unsigned a=0;a<3;a++){snapshot->position_count[a]=machine->workspace.offset_count[a];snapshot->output.control[a]=5;CHECK(snapshot->position_count[a]==llround(origin[a]*1280.));}
}
static cJSON *tools(void){
    cJSON *table=cJSON_Parse("{\"tools\":[{\"number\":1,\"name\":\"Example4mm\",\"diameter\":4,\"diameter_correction\":0,\"effective_diameter\":4}],\"selected_tool\":1,\"revision\":\"checked-in-examples-v1\"}");CHECK(table);return table;
}
static TrajectorySegment source_segment(const P4Program *p,unsigned i){TrajectorySegment s;CHECK(p4_program_segment(p,i,&s));return s;}
static void inspect_plan(const P4Program *p,const P4ControlSnapshot *s){
    CHECK(p->ready&&p->stream&&p->events&&p->events->ready&&!p->events->active);
    P4StreamSnapshot view;p4_stream_snapshot(p->stream,&view);
    CHECK(p->motion_count&&view.ready&&!view.active&&!view.fault&&view.preflight_complete);
    CHECK(p->motion_count+p->event_count<=PROGRAM_EVENTS_MAX&&p4_stream_size()<1024U*1024U);
    CHECK(p4_program_binding_matches(p,s));
    CHECK(view.accel==20.&&view.decel==20.);
    CHECK(view.total_known?isfinite(p->estimated_seconds):isnan(p->estimated_seconds));
    for(unsigned i=0;i<p->motion_count;i++){
        TrajectorySegment segment=source_segment(p,i);
        for(unsigned a=0;a<3;a++){CHECK(segment.start[a]>=0.&&segment.start[a]<=(a==2?125.:400.));CHECK(segment.end[a]>=0.&&segment.end[a]<=(a==2?125.:400.));}
        CHECK(segment.source_line>0&&isfinite(segment.feed));
    }
}
static void examples(void){
    static const struct {const char *name;double origin[3];unsigned motions;bool admit;} cases[]={
        {"haase-sphere-burnin-100mm-1mm.nc",{200,200,62.5},7948,true},
        {"haase-xyz-check-20mm.nc",{200,200,100},544,true},
        {"haase-fullspeed-axes.nc",{200,200,125},9,true},
        {"lupus-demo.nc",{200,300,100},1234,true},
        /* The two subroutine-entry G0 Z5 are already at Z5. The SAME compiler
         * excludes those zero-length lines; 1 initial +2*5 actual moves. */
        {"subprogram-pattern.nc",{200,200,100},11,true},
        {"cutter-circle-inside.nc",{200,200,100},0,false},
        {"cutter-circle-outside.nc",{200,200,100},0,false},
    };
    cJSON *table=tools();
    for(unsigned i=0;i<sizeof(cases)/sizeof(*cases);i++){
        context=cases[i].name;char path[256];snprintf(path,sizeof(path),"examples/%s",context);
        size_t bytes;char *source=load(path,P4_PROGRAM_SOURCE_MAX,&bytes);
        P4MachineSettings machine;P4ControlConfig config;P4ControlSnapshot snapshot;fixture(&machine,&config,&snapshot,cases[i].origin);
        P4Program plan={0};
        CHECK(p4_program_prepare_with_tools(&plan,source,context,100+i,&machine,&config,&snapshot,false,100.,table,1));
        CHECK(plan.document&&!plan.ready&&!plan.stream&&!plan.events&&strlen(plan.key)==64);
        CHECK(!strcmp(p4_program_source(&plan),source));char preview_key[65];memcpy(preview_key,plan.key,sizeof(preview_key));p4_program_dispose(&plan);
        yields=0;bool admitted=p4_program_prepare_with_tools(&plan,source,context,200+i,&machine,&config,&snapshot,true,100.,table,1);
        if(!admitted)snprintf(error,sizeof(error),"diagnostic=%u",plan.error.id);
        CHECK(admitted==cases[i].admit);CHECK(!strcmp(preview_key,plan.key));CHECK(!strcmp(p4_program_source(&plan),source));
        if(admitted){
            inspect_plan(&plan,&snapshot);if(cases[i].motions){if(plan.motion_count!=cases[i].motions)fprintf(stderr,"example %s actual motion count%u, expected%u\n",context,plan.motion_count,cases[i].motions);CHECK(plan.motion_count==cases[i].motions);}CHECK(yields>0);
            if(i==0){
                CHECK(bytes==484618);unsigned char digest[32];CHECK(SHA256((const unsigned char*)source,bytes,digest));char hash[65];for(unsigned n=0;n<32;n++)snprintf(hash+2*n,3,"%02x",digest[n]);
                CHECK(!strcmp(hash,"4969fa68e87e6d8c093189a612536f30928df028aee81c347750254b96b6427d"));
                unsigned planes[3]={0};for(unsigned n=0;n<plan.motion_count;n++){TrajectorySegment segment=source_segment(&plan,n);const TrajectorySegment *s=&segment;if(s->kind==2){CHECK(s->plane>=17&&s->plane<=19&&s->feed==100.);planes[s->plane-17]++;}}
                CHECK(planes[0]&&planes[1]&&planes[2]);TrajectorySegment last_segment=source_segment(&plan,plan.motion_count-1);const TrajectorySegment *last=&last_segment;CHECK(last->end[0]==200.&&last->end[1]==200.&&last->end[2]==125.);
            }
            printf("example %s bytes=%zu motions=%u events=%u rolling_buffer_bytes=%zu whole_seconds=%.9f A20/D20 yield_calls=%u\n",context,bytes,plan.motion_count,plan.event_count,p4_stream_size(),plan.estimated_seconds,yields);
        }else{CHECK(plan.error.id==PIPNC_DIAG_PROGRAM_21002&&!plan.ready);printf("example %s bytes=%zu preview=valid admission=M6-deferred\n",context,bytes);}
        p4_program_dispose(&plan);free(source);
    }
    cJSON_Delete(table);
}
static void rejected_bounds(void){
    context="real example shifted outside box";size_t bytes;char *source=load("examples/haase-fullspeed-axes.nc",P4_PROGRAM_SOURCE_MAX,&bytes);
    P4MachineSettings m;P4ControlConfig c;P4ControlSnapshot s;fixture(&m,&c,&s,(double[3]){200,200,20});P4Program p={0};
    CHECK(!p4_program_prepare_with_tools(&p,source,"below-Z",500,&m,&c,&s,true,100.,NULL,0));CHECK(!p.ready&&p.message.id==P4_MSG_STREAM_SOURCE_LIMIT&&p.message.axis==2);p4_program_dispose(&p);free(source);
    context="real sphere shifted outside box";source=load("examples/haase-sphere-burnin-100mm-1mm.nc",P4_PROGRAM_SOURCE_MAX,&bytes);fixture(&m,&c,&s,(double[3]){20,200,62.5});
    CHECK(!p4_program_prepare_with_tools(&p,source,"outside-X",501,&m,&c,&s,true,100.,NULL,0));CHECK(!p.ready&&p.message.id==P4_MSG_STREAM_SOURCE_LIMIT&&p.message.axis==0);p4_program_dispose(&p);free(source);
}
int main(void){p4_program_set_yield(cooperative_yield);examples();rejected_bounds();p4_program_set_yield(NULL);printf("p4_examples: %u checks passed; preparation only, no motion/device\n",checks);return 0;}
