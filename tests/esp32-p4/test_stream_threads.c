/* Real concurrent CPU0 producer / CPU1 consumer ownership, no hardware.
 * cc -std=c11 -O2 -Wall -Wextra -Werror -pthread \
 *   tests/esp32-p4/test_stream_threads.c src/firmware/main/p4_stream.c \
 *   -lm -o /tmp/p4-stream-threads && /tmp/p4-stream-threads
 * Add -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all for ASan.
 */
#define _POSIX_C_SOURCE 200809L
#include "../../src/firmware/main/p4_stream.h"
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <sched.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static atomic_uint checks;
#define CHECK(x) do{atomic_fetch_add_explicit(&checks,1,memory_order_relaxed);if(!(x)){fprintf(stderr,"thread stream line%d: %s\n",__LINE__,#x);abort();}}while(0)
static TrajectorySegment segments[600];
typedef struct {P4Stream *stream;atomic_bool quit;atomic_uint calls;} Worker;
static bool get(void *ctx,unsigned index,TrajectorySegment *out){(void)ctx;CHECK(index<600);*out=segments[index];return true;}
static void *producer(void *arg){
    Worker *w=arg;
    while(!atomic_load_explicit(&w->quit,memory_order_acquire)){
        int r=p4_stream_prepare_step(w->stream,7);atomic_fetch_add_explicit(&w->calls,1,memory_order_relaxed);
        if(r<0)break;
        sched_yield();
    }
    p4_stream_cancel(w->stream);CHECK(p4_stream_prepare_step(w->stream,1)<0);CHECK(p4_stream_producer_done(w->stream));return NULL;
}
static void pause_thread(void){struct timespec t={0,50000};CHECK(nanosleep(&t,NULL)==0);}
int main(void){
    atomic_init(&checks,0);TrajectoryConfig c={0};
    for(unsigned a=0;a<3;a++){
        c.min[a]=0.;c.max[a]=a==2?125.:400.;c.max_speed[a]=a==2?30.:100.;c.kv[a]=5.;c.max_error[a]=2.;
        c.tracking_tolerance[a]=.001;c.tolerance[a]=.002;c.acceleration[a]=c.deceleration[a]=125.;c.position_epsilon[a]=2./1280.;
    }
    for(unsigned i=0;i<600;i++){
        TrajectorySegment *s=&segments[i];s->kind=1;s->plane=17;s->source_line=i+1;s->feed=50.;s->blend_tolerance_mm=.002;
        s->start[0]=50.+i*.5;s->end[0]=50.+(i+1)*.5;s->start[1]=s->end[1]=100.;s->start[2]=s->end[2]=60.;
    }
    P4StreamConfig cfg={.id=5,.epoch=9,.limits_revision=2,.motion_count=600,.config=c,.acceleration=100.,.deceleration=100.,
        .override_percent=100.,.override_revision=1,.get_segment=get};
    void *memory=calloc(1,p4_stream_size());CHECK(memory);P4Stream *stream=p4_stream_init(memory,p4_stream_size(),&cfg);CHECK(stream);
    for(unsigned i=0;i<1000000;i++){int r=p4_stream_prepare_step(stream,32);CHECK(r>=0);if(r==1)break;}
    P4StreamSnapshot s;p4_stream_snapshot(stream,&s);CHECK(s.ready);
    Worker w={.stream=stream};atomic_init(&w.quit,false);atomic_init(&w.calls,0);pthread_t thread;CHECK(!pthread_create(&thread,NULL,producer,&w));
    /* Changing the selected rate before start never alters the nominal
     * samples produced while the reader is still stopped. */
    for(unsigned revision=2;revision<=30;revision++){
        double percent=revision%2?100.:25.;CHECK(p4_stream_override(stream,5,9,2,revision,percent)==0);
        p4_stream_snapshot(stream,&s);
        CHECK(!s.override_preparing&&s.override_revision==revision&&s.override_applied_revision==revision&&s.override_percent==percent);
        CHECK(s.ready&&!s.active&&!s.ever_started);CHECK(p4_stream_start(stream,4,segments[0].start)<0);
    }
    CHECK(p4_stream_start(stream,5,segments[0].start)==0);
    double actual[3];memcpy(actual,segments[0].start,sizeof(actual));
    bool changed=false,replaced=false,paused=false,resumed=false;
    unsigned source=0;double progress=0.;bool finished=false;
    for(unsigned tick=0;tick<20000;tick++){
        /* Permit the host scheduler to wake the producer when its artificial
         * clock falls behind; the single-thread test covers actual underrun. */
        for(unsigned wait=0;s.buffered_seconds<.020&&!s.producer_done&&wait<200;wait++){
            pause_thread();p4_stream_snapshot(stream,&s);
        }
        CHECK(p4_stream_step(stream,actual,.001,true)==0);p4_stream_snapshot(stream,&s);
        CHECK(!s.fault&&s.progress+1e-10>=progress&&s.source_index>=source);progress=s.progress;source=s.source_index;
        CHECK(!s.override_preparing);
        if(!changed&&s.source_index>35){CHECK(p4_stream_override(stream,5,9,2,31,50.)==0);changed=true;}
        else if(changed&&!replaced){
            CHECK(s.override_requested_percent==50.&&s.override_percent>25.);
            CHECK(p4_stream_override(stream,5,9,2,32,100.)==0);replaced=true;
        }
        if(replaced&&!paused&&s.override_applied_revision==32){p4_stream_request_pause(stream,true);paused=true;}
        if(paused&&!resumed&&s.paused){
            CHECK(p4_stream_override(stream,5,9,2,33,90.)==0);p4_stream_snapshot(stream,&s);
            CHECK(s.paused&&s.override_applied_revision==33&&s.velocity==0.);
            p4_stream_request_pause(stream,false);resumed=true;
        }
        for(unsigned a=0;a<3;a++)actual[a]=nearbyint(s.target[a]*1280.)/1280.;
        if(s.finished){finished=true;break;}
        pause_thread();
    }
    CHECK(finished&&source==599&&paused&&changed&&replaced&&resumed&&s.windows_consumed>12);
    /* STOP while CPU0 may still be building: no stale publication can start. */
    p4_stream_abort(stream,p4_message(P4_MSG_CONTROL_EXTERNAL_STOP));atomic_store_explicit(&w.quit,true,memory_order_release);CHECK(!pthread_join(thread,NULL));
    CHECK(atomic_load_explicit(&w.calls,memory_order_relaxed)>0);CHECK(p4_stream_producer_done(stream));
    p4_stream_snapshot(stream,&s);CHECK(s.cancelled&&!s.active&&!s.finished);for(unsigned a=0;a<3;a++)CHECK(s.output[a]==0.);
    CHECK(p4_stream_start(stream,5,actual)<0);CHECK(p4_stream_step(stream,actual,.001,true)==0);free(memory);
    /* Independent cancellation invalidates captured samples before a run. */
    memory=calloc(1,p4_stream_size());CHECK(memory);stream=p4_stream_init(memory,p4_stream_size(),&cfg);CHECK(stream);
    for(unsigned i=0;i<1000000;i++){int r=p4_stream_prepare_step(stream,32);CHECK(r>=0);if(r==1)break;}
    w.stream=stream;atomic_store_explicit(&w.quit,false,memory_order_release);atomic_store_explicit(&w.calls,0,memory_order_release);
    CHECK(!pthread_create(&thread,NULL,producer,&w));CHECK(p4_stream_override(stream,5,9,2,2,50.)==0);
    p4_stream_abort(stream,p4_message(P4_MSG_CONTROL_EXTERNAL_STOP));atomic_store_explicit(&w.quit,true,memory_order_release);CHECK(!pthread_join(thread,NULL));
    p4_stream_snapshot(stream,&s);CHECK(s.cancelled&&!s.active&&!s.finished);CHECK(p4_stream_producer_done(stream));
    CHECK(p4_stream_start(stream,5,segments[0].start)<0);free(memory);
    printf("stream threads: %u checks, concurrent publication/override/STOP\n",atomic_load_explicit(&checks,memory_order_relaxed));return 0;
}
