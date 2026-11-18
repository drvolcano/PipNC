/* Pure event-table/1ms state-machine tests. No geometry, PDO or live machine. */
#include "../../src/backend/ethercat/program_events.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
static ProgramEventsState state;
static uint64_t next_id=1;
static unsigned long checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"events FAIL line%d: %s (phase=%s error=%s index=%u aux=%u confirmed=%u)\n",__LINE__,#x,program_events_phase_name(&state),state.error?state.error:"",state.index,state.aux_mask,state.confirmed_aux_mask);exit(1);}}while(0)
static ProgramEventSpec event(unsigned boundary,unsigned instruction,int kind,unsigned mask,double seconds) {
    return (ProgramEventSpec){.boundary=boundary,.source_line=instruction+10,.instruction_index=instruction,.kind=kind,.aux_mask=mask,.seconds=seconds};
}
static void load(unsigned motions,const ProgramEventSpec *events,unsigned count) {
    program_events_abort(&state,"new");CHECK(!program_events_begin(&state,next_id++,motions,count));
    for(unsigned i=0;i<count;i++)CHECK(!program_events_append(&state,state.id,i,events[i]));
    CHECK(!program_events_commit(&state,state.id));CHECK(state.ready&&!state.active&&state.aux_mask==0);
    CHECK(!program_events_start(&state,state.id,true,0));CHECK(state.active&&!state.ready&&!state.finished);
}
static void tick(unsigned boundary,bool settled,unsigned actual,bool hold) {
    unsigned before=state.index;CHECK(!program_events_step(&state,state.id,boundary,.001,settled,actual,hold));
    CHECK(state.index<=before+1);CHECK(state.aux_mask<=3);
}
static void normal_program(void) {
    ProgramEventSpec events[]={event(0,1,PROGRAM_EVENT_AUX,3,0),event(1,3,PROGRAM_EVENT_DWELL,0,.0025),
        event(1,4,PROGRAM_EVENT_WAIT,0,0),event(2,6,PROGRAM_EVENT_AUX,0,0)};
    load(2,events,4);CHECK(program_events_next_boundary(&state)==0&&program_events_blocks_motion(&state,0));
    tick(0,false,0,false);CHECK(state.index==0&&state.aux_mask==0&&!state.event_started);
    tick(0,true,0,false);CHECK(state.index==0&&state.aux_mask==3&&state.confirmed_aux_mask==0);
    tick(0,true,0,false);CHECK(state.index==0&&state.aux_mask==3);
    tick(0,true,3,false);CHECK(state.index==1&&state.confirmed_aux_mask==3);
    CHECK(program_events_next_boundary(&state)==1&&!program_events_blocks_motion(&state,0));
    tick(1,false,3,false);CHECK(state.index==1&&state.remaining_seconds==0.);
    tick(1,true,3,false);CHECK(state.remaining_seconds==.0025&&state.dwell_elapsed_seconds==0.);
    tick(1,true,3,false);CHECK(fabs(state.remaining_seconds-.0015)<1e-15);
    const double remaining=state.remaining_seconds,elapsed=state.dwell_elapsed_seconds;
    tick(1,false,3,true);CHECK(!state.paused&&state.feed_hold);
    for(unsigned i=0;i<500;i++)tick(1,true,3,true);
    CHECK(state.paused&&state.remaining_seconds==remaining&&state.dwell_elapsed_seconds==elapsed&&state.aux_mask==3);
    tick(1,true,3,false);CHECK(fabs(state.remaining_seconds-.0005)<1e-15&&!state.paused);
    tick(1,true,3,false);CHECK(state.index==2&&!state.waiting&&state.dwell_elapsed_seconds==.0025);
    tick(1,true,3,false);CHECK(state.waiting&&state.wait_nonce&&state.index==2);uint64_t nonce=state.wait_nonce;
    for(unsigned i=0;i<1000;i++){CHECK(!program_events_start(&state,state.id,true,3));tick(1,true,3,false);}
    CHECK(state.index==2&&state.wait_nonce==nonce&&state.aux_mask==3&&program_events_blocks_motion(&state,1));
    CHECK(program_events_ack(&state,state.id+1,2,nonce)<0);
    CHECK(program_events_ack(&state,state.id,1,nonce)<0);
    CHECK(program_events_ack(&state,state.id,2,nonce+1)<0);
    CHECK(!state.wait_acknowledged&&state.waiting&&state.aux_mask==3);
    CHECK(!program_events_ack(&state,state.id,2,nonce));CHECK(!program_events_ack(&state,state.id,2,nonce));
    tick(1,true,3,true);CHECK(state.waiting&&state.index==2&&state.aux_mask==3);
    tick(1,true,3,false);CHECK(state.index==3&&!state.waiting&&!program_events_blocks_motion(&state,1));
    tick(2,false,3,false);CHECK(state.aux_mask==3&&state.index==3);
    tick(2,true,3,false);CHECK(state.aux_mask==0&&state.index==3);
    tick(2,true,0,true);CHECK(state.aux_mask==0&&state.index==3&&state.paused); /* OFF is never restored to ON. */
    tick(2,true,0,false);CHECK(state.index==4&&state.aux_mask==0&&state.active);
    tick(2,true,0,false);CHECK(state.finished&&!state.active&&state.aux_mask==0);
    CHECK(!program_events_start(&state,state.id,true,0)&&!state.active);CHECK(!program_events_ack(&state,state.id,2,nonce)&&!state.active);
}
static void pending_aux_hold(void) {
    for(unsigned initial=0;initial<4;initial++)for(unsigned desired=0;desired<4;desired++) {
        ProgramEventSpec events[]={event(0,1,PROGRAM_EVENT_AUX,initial,0),event(0,2,PROGRAM_EVENT_AUX,desired,0)};
        load(0,events,2);tick(0,true,0,false);
        if(state.index==0)tick(0,true,initial,false);
        CHECK(state.index==1&&state.confirmed_aux_mask==initial);
        tick(0,true,initial,false);CHECK(state.aux_mask==desired);
        if(initial==desired) {CHECK(state.index==2);continue;}
        const unsigned safe=initial&desired;
        tick(0,true,initial,true);CHECK(state.index==1&&state.aux_mask==safe&&state.paused);
        tick(0,true,safe,true);CHECK(state.index==1&&state.aux_mask==safe&&state.confirmed_aux_mask==safe);
        for(unsigned i=0;i<20;i++){tick(0,true,safe,true);CHECK(state.aux_mask==safe);}
        tick(0,true,safe,false);CHECK(state.aux_mask==desired);
        if(state.index==1)tick(0,true,desired,false);
        CHECK(state.index==2);
    }
    /* The output already observed OFF must also stay OFF when Hold arrives. */
    ProgramEventSpec off[]={event(0,1,PROGRAM_EVENT_AUX,1,0),event(0,2,PROGRAM_EVENT_AUX,0,0)};
    load(0,off,2);tick(0,true,0,false);tick(0,true,1,false);tick(0,true,1,false);
    CHECK(state.index==1&&state.aux_mask==0);tick(0,true,0,true);CHECK(state.aux_mask==0&&state.confirmed_aux_mask==0);
}
static void repeated_m0(void) {
    ProgramEventSpec events[]={event(0,1,PROGRAM_EVENT_WAIT,0,0),event(0,2,PROGRAM_EVENT_WAIT,0,0)};
    load(0,events,2);tick(0,false,0,false);CHECK(!state.waiting&&!state.wait_nonce);
    tick(0,true,0,false);uint64_t first=state.wait_nonce;CHECK(state.waiting&&first);
    CHECK(!program_events_ack(&state,state.id,0,first));tick(0,true,0,false);CHECK(state.index==1);
    CHECK(!program_events_ack(&state,state.id,0,first)&&state.index==1);
    tick(0,true,0,false);uint64_t second=state.wait_nonce;CHECK(state.waiting&&second>first&&!state.wait_acknowledged);
    CHECK(!program_events_ack(&state,state.id,0,first));CHECK(state.waiting&&!state.wait_acknowledged&&state.wait_nonce==second);
    tick(0,true,0,false);CHECK(state.index==1&&state.waiting);
    CHECK(program_events_ack(&state,state.id,1,first)<0);CHECK(!program_events_ack(&state,state.id,1,second));
    tick(0,true,0,true);CHECK(state.waiting&&state.index==1&&state.paused);
    tick(0,true,0,false);CHECK(state.index==2);tick(0,true,0,false);CHECK(state.finished);
    program_events_abort(&state,"socket");CHECK(program_events_ack(&state,state.id,1,second)<0&&!state.active);
}
static void eof_and_event_only(void) {
    load(3,NULL,0);CHECK(program_events_next_boundary(&state)==3&&!program_events_blocks_motion(&state,0));
    tick(2,true,0,false);CHECK(state.active);tick(3,false,0,false);CHECK(state.active&&!state.finished);
    tick(3,true,0,false);CHECK(state.finished&&state.aux_mask==0);
    ProgramEventSpec events[]={event(0,1,PROGRAM_EVENT_AUX,2,0),event(0,2,PROGRAM_EVENT_DWELL,0,.002),event(0,3,PROGRAM_EVENT_AUX,0,0)};
    load(0,events,3);unsigned cycles=0,actual=0;
    while(state.active){tick(0,true,actual,false);actual=state.aux_mask;CHECK(++cycles<20);}
    CHECK(state.finished&&state.index==3&&state.motion_count==0&&state.dwell_elapsed_seconds==.002&&state.aux_mask==0);
    ProgramEventSpec on=event(0,1,PROGRAM_EVENT_AUX,3,0);load(0,&on,1);tick(0,true,0,false);tick(0,true,3,false);
    CHECK(state.index==1&&state.aux_mask==3);tick(0,true,3,false);CHECK(state.aux_mask==0&&state.active&&!state.finished);
    tick(0,false,0,false);CHECK(!state.finished);tick(0,true,0,false);CHECK(state.finished);
}
static void validation(void) {
    CHECK(program_events_begin(&state,next_id++,0,0)<0&&state.aux_mask==0);
    CHECK(program_events_begin(&state,next_id++,PROGRAM_EVENTS_MAX,1)<0);
    CHECK(program_events_begin(&state,next_id++,UINT_MAX,1)<0);
    ProgramEventSpec bad[]={event(0,1,PROGRAM_EVENT_AUX,4,0),event(0,1,PROGRAM_EVENT_AUX,0,1),
        event(0,1,PROGRAM_EVENT_DWELL,1,1),event(0,1,PROGRAM_EVENT_DWELL,0,-1),event(0,1,PROGRAM_EVENT_DWELL,0,NAN),
        event(0,1,PROGRAM_EVENT_DWELL,0,INFINITY),event(0,1,PROGRAM_EVENT_DWELL,0,86400.001),
        event(0,1,PROGRAM_EVENT_WAIT,1,0),event(0,1,PROGRAM_EVENT_WAIT,0,1),event(0,1,99,0,0),event(2,1,PROGRAM_EVENT_AUX,0,0)};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) {CHECK(!program_events_begin(&state,next_id++,1,1));CHECK(program_events_append(&state,state.id,0,bad[i])<0&&state.aux_mask==0);}
    CHECK(!program_events_begin(&state,next_id++,0,2));CHECK(!program_events_append(&state,state.id,0,event(0,1,PROGRAM_EVENT_DWELL,0,86400)));
    CHECK(program_events_append(&state,state.id,1,event(0,2,PROGRAM_EVENT_DWELL,0,.001))<0);CHECK(state.total_dwell_seconds==86400);
    CHECK(!program_events_begin(&state,next_id++,2,2));CHECK(!program_events_append(&state,state.id,0,event(2,3,PROGRAM_EVENT_AUX,0,0)));
    CHECK(program_events_append(&state,state.id,1,event(1,4,PROGRAM_EVENT_AUX,0,0))<0);
    CHECK(!program_events_begin(&state,next_id++,2,2));CHECK(!program_events_append(&state,state.id,0,event(0,3,PROGRAM_EVENT_AUX,0,0)));
    CHECK(program_events_append(&state,state.id,1,event(0,3,PROGRAM_EVENT_AUX,0,0))<0);
    CHECK(!program_events_begin(&state,next_id++,1,1));CHECK(program_events_commit(&state,state.id)<0);
    CHECK(!program_events_begin(&state,next_id++,1,1));CHECK(program_events_append(&state,state.id,1,event(0,1,PROGRAM_EVENT_AUX,0,0))<0);
}
static void abort_and_faults(void) {
    const char *reasons[]={"stop","lease","socket","bus","drive"};
    ProgramEventSpec on=event(0,1,PROGRAM_EVENT_AUX,3,0);
    for(unsigned i=0;i<sizeof(reasons)/sizeof(*reasons);i++) {
        load(1,&on,1);tick(0,true,0,false);tick(0,true,3,false);uint64_t id=state.id,nonce=state.nonce_counter;
        program_events_abort(&state,reasons[i]);CHECK(!state.active&&!state.ready&&state.aux_mask==0&&state.id==id&&state.nonce_counter==nonce);
        CHECK(program_events_start(&state,id,true,0)<0&&!state.active&&state.aux_mask==0);
        CHECK(!strcmp(state.error,reasons[i]));CHECK(program_events_begin(&state,id,1,1)<0);
    }
    load(1,&on,1);tick(0,true,0,false);CHECK(program_events_step(&state,state.id,1,.001,true,3,false)<0&&state.aux_mask==0);
    load(2,NULL,0);tick(1,true,0,false);CHECK(program_events_step(&state,state.id,0,.001,true,0,false)<0);
    const double dt[]={NAN,INFINITY,0.,-.001,.011};
    for(unsigned i=0;i<sizeof(dt)/sizeof(*dt);i++){load(1,&on,1);tick(0,true,0,false);CHECK(program_events_step(&state,state.id,0,dt[i],true,3,false)<0&&state.aux_mask==0);CHECK(!strcmp(state.error,"cycle-gap"));program_events_abort(&state,"stop");CHECK(!strcmp(state.error,"cycle-gap"));}
    load(1,&on,1);CHECK(program_events_step(&state,state.id,0,.001,true,4,false)<0&&state.aux_mask==0);
    load(1,&on,1);CHECK(program_events_step(&state,state.id,0,.001,true,1,false)<0&&state.aux_mask==0);
    load(1,&on,1);CHECK(program_events_step(&state,state.id+1,0,.001,true,0,false)<0&&state.aux_mask==0);
    load(1,&on,1);CHECK(program_events_begin(&state,next_id++,1,1)<0&&state.aux_mask==0);
    ProgramEventSpec wait=event(0,1,PROGRAM_EVENT_WAIT,0,0);load(0,&wait,1);state.nonce_counter=PROGRAM_EVENTS_MAX_NONCE;
    CHECK(program_events_step(&state,state.id,0,.001,true,0,false)<0&&state.aux_mask==0&&!strcmp(state.error,"event-nonce"));
    state.nonce_counter=0; /* Test fixture reset; runtime never resets its high-water mark. */
}
static void bounded_capacity(void) {
    program_events_abort(&state,"new");state.events[PROGRAM_EVENTS_MAX-1].seconds=123.;
    CHECK(!program_events_begin(&state,next_id++,1,1));CHECK(state.events[PROGRAM_EVENTS_MAX-1].seconds==123.);
    program_events_abort(&state,"new");CHECK(!program_events_begin(&state,next_id++,0,PROGRAM_EVENTS_MAX));
    for(unsigned i=0;i<PROGRAM_EVENTS_MAX;i++)CHECK(!program_events_append(&state,state.id,i,event(0,i+1,PROGRAM_EVENT_AUX,0,0)));
    CHECK(!program_events_commit(&state,state.id));CHECK(!program_events_commit(&state,state.id));CHECK(!program_events_start(&state,state.id,true,0));
    for(unsigned i=0;i<PROGRAM_EVENTS_MAX;i++){tick(0,true,0,false);CHECK(state.index==i+1&&state.active);}
    tick(0,true,0,false);CHECK(state.finished&&state.index==PROGRAM_EVENTS_MAX);
}
int main(void) {
    normal_program();pending_aux_hold();repeated_m0();eof_and_event_only();validation();abort_and_faults();bounded_capacity();
    printf("program events: %lu checks passed; state bytes=%zu\n",checks,sizeof(state));return 0;
}
