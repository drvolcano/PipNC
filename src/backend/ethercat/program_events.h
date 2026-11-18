/* Allocation-free program events, separate from analytic trajectory geometry.
 * Boundary b means b motions have completed. The caller must keep trajectory
 * progress behind next_boundary, report a confirmed stationary boundary, and
 * apply aux_mask only through its existing PDO/lease/bus/fault guards.
 * actual_aux is process-image acknowledgement, NOT electrical relay feedback.
 * Zero-initialize State once; never serialize the fixed event table.
 */
#ifndef PIPNC_ETHERCAT_PROGRAM_EVENTS_H
#define PIPNC_ETHERCAT_PROGRAM_EVENTS_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#define PROGRAM_EVENTS_MAX 8192U
#define PROGRAM_EVENTS_MAX_DWELL_SECONDS 86400.
#define PROGRAM_EVENTS_MAX_NONCE UINT64_C(9007199254740991)
enum { PROGRAM_EVENT_AUX=1, PROGRAM_EVENT_DWELL=2, PROGRAM_EVENT_WAIT=3 };
enum { PROGRAM_EVENTS_IDLE=0, PROGRAM_EVENTS_RUNNING, PROGRAM_EVENTS_BOUNDARY,
       PROGRAM_EVENTS_AUX, PROGRAM_EVENTS_DWELL, PROGRAM_EVENTS_M0,
       PROGRAM_EVENTS_HOLDING, PROGRAM_EVENTS_PAUSED, PROGRAM_EVENTS_ENDING };
typedef struct {
    unsigned boundary,source_line,instruction_index;
    int kind;
    unsigned aux_mask;
    double seconds;
} ProgramEventSpec;
typedef struct {
    uint64_t id,nonce_counter,wait_nonce,last_ack_nonce;
    unsigned motion_count,count,loaded,index,boundary,aux_mask,confirmed_aux_mask,last_ack_index;
    double total_dwell_seconds,remaining_seconds,dwell_elapsed_seconds;
    bool loading,ready,active,finished,fault,waiting,feed_hold,paused,event_started,wait_acknowledged,ack_valid;
    int phase;
    const char *error;
    ProgramEventSpec events[PROGRAM_EVENTS_MAX];
} ProgramEventsState;
static inline const char *program_events_phase_name(const ProgramEventsState *p) {
    if(p->fault)return "failed";
    if(p->loading)return "loading";
    if(p->ready)return "ready";
    if(p->finished)return "complete";
    if(!p->active)return "idle";
    if(p->waiting)return "m0";
    switch(p->phase) {
    case PROGRAM_EVENTS_BOUNDARY:return "boundary";
    case PROGRAM_EVENTS_AUX:return "aux";
    case PROGRAM_EVENTS_DWELL:return "dwell";
    case PROGRAM_EVENTS_HOLDING:return "holding";
    case PROGRAM_EVENTS_PAUSED:return "paused";
    case PROGRAM_EVENTS_ENDING:return "ending";
    default:return "running";
    }
}
/* STOP/lease/socket/bus/drive loss all call abort. Accepted ID and nonce stay
 * at their high-water marks, so an old RUN/ACK cannot restart this table.
 */
static inline void program_events_abort(ProgramEventsState *p,const char *reason) {
    p->loading=p->ready=p->active=p->finished=p->waiting=p->feed_hold=p->paused=false;
    p->event_started=p->wait_acknowledged=false;p->aux_mask=0;p->remaining_seconds=0.;p->phase=PROGRAM_EVENTS_IDLE;
    if(!p->fault)p->error=reason?reason:"stopped";
}
static inline int program_events_fail(ProgramEventsState *p,const char *reason) {
    const bool old=p->fault;program_events_abort(p,reason);p->fault=true;if(!old)p->error=reason;return -1;
}
static inline int program_events_begin(ProgramEventsState *p,uint64_t id,unsigned motions,unsigned events) {
    if(p->active||p->loading)return program_events_fail(p,"event-busy");
    if(!id||id<=p->id||motions>PROGRAM_EVENTS_MAX||events>PROGRAM_EVENTS_MAX||
       motions+events>PROGRAM_EVENTS_MAX||motions+events==0)return program_events_fail(p,"event-invalid");
    const uint64_t nonce=p->nonce_counter;
    memset(p,0,offsetof(ProgramEventsState,events));
    p->id=id;p->nonce_counter=nonce;p->motion_count=motions;p->count=events;p->loading=true;p->error="";
    return 0;
}
static inline int program_events_append(ProgramEventsState *p,uint64_t id,unsigned index,ProgramEventSpec event) {
    if(!p->loading||id!=p->id||index!=p->loaded||index>=p->count)return program_events_fail(p,"event-order");
    if(event.boundary>p->motion_count||!event.source_line||!event.instruction_index||!isfinite(event.seconds)||
       (index&&(event.boundary<p->events[index-1].boundary||event.instruction_index<=p->events[index-1].instruction_index)))
        return program_events_fail(p,"event-invalid");
    if(event.kind==PROGRAM_EVENT_AUX) {
        if(event.aux_mask>3||event.seconds!=0.)return program_events_fail(p,"event-invalid");
    } else if(event.kind==PROGRAM_EVENT_DWELL) {
        if(event.aux_mask||event.seconds<0.||event.seconds>PROGRAM_EVENTS_MAX_DWELL_SECONDS||
           event.seconds>PROGRAM_EVENTS_MAX_DWELL_SECONDS-p->total_dwell_seconds)return program_events_fail(p,"event-dwell");
    } else if(event.kind!=PROGRAM_EVENT_WAIT||event.aux_mask||event.seconds!=0.)return program_events_fail(p,"event-invalid");
    p->events[index]=event;p->loaded++;
    if(event.kind==PROGRAM_EVENT_DWELL)p->total_dwell_seconds+=event.seconds;
    return 0;
}
static inline int program_events_commit(ProgramEventsState *p,uint64_t id) {
    if(id==p->id&&p->ready)return 0;
    if(!p->loading||id!=p->id||p->loaded!=p->count)return program_events_fail(p,"event-incomplete");
    p->loading=false;p->ready=true;return 0;
}
static inline int program_events_start(ProgramEventsState *p,uint64_t id,bool settled,unsigned actual_aux) {
    if(id==p->id&&p->active)return 0;
    if(id==p->id&&p->finished&&settled&&actual_aux==0)return 0;
    if(id==p->id&&!p->loading&&!p->ready)return -1; /* Aborted IDs stay aborted. */
    if(!p->ready||id!=p->id||!settled||actual_aux!=0)return program_events_fail(p,"event-run");
    p->ready=false;p->active=true;p->phase=PROGRAM_EVENTS_RUNNING;p->error="";return 0;
}
static inline unsigned program_events_next_boundary(const ProgramEventsState *p) {
    return p->index<p->count?p->events[p->index].boundary:p->motion_count;
}
static inline bool program_events_blocks_motion(const ProgramEventsState *p,unsigned boundary) {
    return !p->active||p->feed_hold||p->waiting||boundary>=p->motion_count||
        (p->index<p->count&&p->events[p->index].boundary<=boundary);
}
/* ACK is an explicit operator command. Wrong/stale ACK never advances or
 * changes outputs; its caller may additionally reject/abort the wire command.
 */
static inline int program_events_ack(ProgramEventsState *p,uint64_t id,unsigned index,uint64_t nonce) {
    if(id==p->id&&(p->active||p->finished)&&p->ack_valid&&index==p->last_ack_index&&nonce==p->last_ack_nonce)return 0;
    if(!p->active||!p->waiting||id!=p->id||index!=p->index||!nonce||nonce!=p->wait_nonce)return -1;
    p->wait_acknowledged=true;p->ack_valid=true;p->last_ack_index=index;p->last_ack_nonce=nonce;return 0;
}
static inline void program_events_complete_one(ProgramEventsState *p) {
    p->index++;p->event_started=p->waiting=p->wait_acknowledged=false;p->remaining_seconds=0.;p->phase=PROGRAM_EVENTS_RUNNING;
}
/* At most ONE event completes per call. No loop over events, even for zero
 * durations/same-boundary IO. The first dwell cycle establishes its origin;
 * only subsequent settled, unpaused cycles consume time (never early expiry).
 */
static inline int program_events_step(ProgramEventsState *p,uint64_t id,unsigned boundary,double dt,
                                     bool settled,unsigned actual_aux,bool feed_hold) {
    if(!p->active)return p->fault?-1:0;
    if(id!=p->id)return program_events_fail(p,"event-run");
    if(!isfinite(dt)||dt<=0.||dt>.0100000001)return program_events_fail(p,"cycle-gap");
    if(actual_aux>3)return program_events_fail(p,"event-aux");
    if(boundary<p->boundary||boundary>p->motion_count||
       (p->index<p->count&&boundary>p->events[p->index].boundary))return program_events_fail(p,"event-boundary");
    p->boundary=boundary;p->feed_hold=feed_hold;p->paused=feed_hold&&settled;
    /* The caller may have applied the last issued mask since the last tick. */
    if(actual_aux!=p->confirmed_aux_mask) {
        if((p->event_started&&p->index<p->count&&p->events[p->index].kind==PROGRAM_EVENT_AUX&&actual_aux==p->aux_mask)||
           (p->phase==PROGRAM_EVENTS_ENDING&&actual_aux==0))p->confirmed_aux_mask=actual_aux;
        else return program_events_fail(p,"event-aux");
    }
    if(p->index==p->count&&boundary==p->motion_count) {
        p->aux_mask=0;p->phase=PROGRAM_EVENTS_ENDING;
        if(settled&&actual_aux==0){p->active=false;p->finished=true;p->paused=p->feed_hold=false;p->error="";}
        return 0;
    }
    if(feed_hold) {
        /* No new ON bits during Hold; an already requested OFF stays OFF.
         * Keep the event pending so even its cancellation's PDO acknowledge
         * is recognized; only a later explicit Resume retries its ON bits.
         */
        p->aux_mask=p->confirmed_aux_mask;
        if(p->event_started&&p->index<p->count&&p->events[p->index].kind==PROGRAM_EVENT_AUX)p->aux_mask&=p->events[p->index].aux_mask;
        p->phase=settled?PROGRAM_EVENTS_PAUSED:PROGRAM_EVENTS_HOLDING;return 0;
    }
    if(p->index==p->count||boundary<program_events_next_boundary(p)) {p->phase=PROGRAM_EVENTS_RUNNING;return 0;}
    if(!settled){p->phase=PROGRAM_EVENTS_BOUNDARY;return 0;}
    const ProgramEventSpec *event=&p->events[p->index];
    if(event->kind==PROGRAM_EVENT_AUX) {
        p->aux_mask=event->aux_mask;p->event_started=true;p->phase=PROGRAM_EVENTS_AUX;
        if(actual_aux==p->aux_mask){p->confirmed_aux_mask=actual_aux;program_events_complete_one(p);}
    } else if(event->kind==PROGRAM_EVENT_DWELL) {
        p->phase=PROGRAM_EVENTS_DWELL;
        if(!p->event_started){p->event_started=true;p->remaining_seconds=event->seconds;}
        else {double take=fmin(dt,p->remaining_seconds);p->remaining_seconds-=take;p->dwell_elapsed_seconds+=take;}
        if(p->remaining_seconds<=0.)program_events_complete_one(p);
    } else {
        if(!p->event_started) {
            if(p->nonce_counter>=PROGRAM_EVENTS_MAX_NONCE)return program_events_fail(p,"event-nonce");
            p->event_started=p->waiting=true;p->wait_nonce=++p->nonce_counter;
        }
        p->phase=PROGRAM_EVENTS_M0;
        if(p->wait_acknowledged)program_events_complete_one(p);
    }
    return 0;
}
#endif
