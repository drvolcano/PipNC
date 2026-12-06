#ifndef PIPNC_P4_STREAM_PLAN_H
#define PIPNC_P4_STREAM_PLAN_H

#define P4_STREAM_ACCEL_FRACTION .75

/* CPU0: prepare bounded overlapping geometry windows and sample their
 * nominal trajectory. CPU1 receives only the resulting rows. */
typedef struct {
    double position[3],progress,piece_s,requested_feed,effective_feed_cap;
    unsigned source_index,source_line,generation;
    int kind,plane;
    P4StreamLimit limit_reason;
    bool stop,final,cruise;
} P4StreamPoint;

typedef struct {
    P4WindowKernel plan;
    unsigned base,first,seam,generation;
    double time_origin,time_to_seam;
    bool final;
} P4PlanWindow;

typedef enum {
    P4_PLAN_LOAD,P4_PLAN_GEOMETRY,P4_PLAN_NODES,
    P4_PLAN_BACKWARD,P4_PLAN_FORWARD,P4_PLAN_PROFILES
} P4PlanStage;

typedef struct {
    P4PlanWindow window[2];
    P4PlanStage stage;
    unsigned current,slot,index,preflight_base,generation,published_generation;
    unsigned piece;
    double piece_time,remaining;
    double start[3],end[3],total;
    P4Message error;
    bool building,saved_first,preflight_complete,has_current,next_ready;
    bool started,sampling,finished,after_stop;
} P4StreamPlan;

static int p4_plan_fail(P4StreamPlan *s,P4Message reason){
    s->error=reason;s->building=false;return -1;
}

static bool p4_plan_same_curve(const TrajectoryCurve *a,const TrajectoryCurve *b){
    if(a->kind!=b->kind||a->plane!=b->plane||a->stop_after!=b->stop_after||
       a->sweep!=b->sweep||a->radius!=b->radius||a->angle!=b->angle||a->axial!=b->axial||
       a->length!=b->length||a->curvature!=b->curvature)return false;
    return !memcmp(a->start,b->start,sizeof(a->start))&&!memcmp(a->end,b->end,sizeof(a->end))&&
        !memcmp(a->center,b->center,sizeof(a->center))&&!memcmp(a->control,b->control,sizeof(a->control))&&
        !memcmp(a->lut,b->lut,sizeof(a->lut))&&!memcmp(a->tangent_max,b->tangent_max,sizeof(a->tangent_max));
}

static bool p4_plan_begin_window(P4StreamPlan *s,const P4StreamConfig *cfg,unsigned slot,unsigned base){
    P4PlanWindow *w=&s->window[slot];P4WindowKernel *p=&w->plan;
    if(base>=cfg->motion_count)return false;
    unsigned count=cfg->motion_count-base;
    if(count>P4_STREAM_WINDOW_SEGMENTS)count=P4_STREAM_WINDOW_SEGMENTS;
    /* A reused planner has no live consumer. Clear only the header fields
     * that trajectory_begin checks before initializing its own header. */
    p->id=0;p->active=false;p->loading=false;p->preparing=false;p->override_preparing=false;
    if(trajectory_begin(p,cfg->id,count,cfg->config,cfg->acceleration,cfg->deceleration)<0)return false;
    /* Keep part of the physical acceleration envelope for changes in the
     * playback rate. Geometry and feed limits use this nominal budget. */
    p->budget*=P4_STREAM_ACCEL_FRACTION;
    w->base=base;w->final=base+count==cfg->motion_count;
    s->slot=slot;s->index=0;s->stage=P4_PLAN_LOAD;s->building=true;
    return true;
}

static bool p4_plan_density_across_seam(const P4PlanWindow *current,const P4PlanWindow *next){
    /* The window-local check includes 31 adjacent pieces. Recheck the
     * concatenated planned path at the adoption boundary. */
    const P4WindowKernel *a=&current->plan,*b=&next->plan;
    unsigned begin=current->seam>30?current->seam-30:0,n=0;
    double times[61];
    for(unsigned i=begin;i<current->seam;i++)times[n++]=a->pieces[i].length/a->pieces[i].limit;
    for(unsigned i=next->first;i<b->piece_count&&i<next->first+31;i++)
        times[n++]=b->pieces[i].length/b->pieces[i].limit;
    for(unsigned i=30;i<n;i++){
        double duration=0.;for(unsigned j=i-30;j<=i;j++)duration+=times[j];
        if(duration<=.010000001)return false;
    }
    return true;
}

static int p4_plan_begin_profiles(P4StreamPlan *s,P4PlanWindow *w){
    const P4PlanWindow *old=&s->window[s->current];
    P4WindowKernel *p=&w->plan;
    w->first=0;w->time_origin=0.;
    if(s->has_current){
        const TrajectoryCurve *expected=&old->plan.pieces[old->seam];
        const unsigned source=old->base+expected->source_index;
        w->time_origin=old->time_origin+old->time_to_seam;
        while(w->first<p->piece_count){
            const TrajectoryCurve *c=&p->pieces[w->first];
            if(c->kind!=3&&w->base+c->source_index==source)break;
            w->first++;
        }
        if(w->first==p->piece_count||!p4_plan_same_curve(&p->pieces[w->first],expected))
            return p4_plan_fail(s,p4_message(P4_MSG_STREAM_ENTRY));
        if(!p4_plan_density_across_seam(old,w))
            return p4_plan_fail(s,p4_message(P4_MSG_STREAM_SEGMENT_DENSITY));
    }
    w->seam=p->piece_count;
    const unsigned seam_source=p->pieces[w->first].source_index+P4_STREAM_WINDOW_SEGMENTS/2-1;
    if(!w->final){
        for(unsigned i=w->first+1;i<p->piece_count;i++){
            if(p->pieces[i].kind!=3&&p->pieces[i].source_index>=seam_source){w->seam=i;break;}
        }
        if(w->seam==p->piece_count)return p4_plan_fail(s,p4_message(P4_MSG_STREAM_GEOMETRY));
    }
    s->stage=P4_PLAN_NODES;s->index=w->first;s->building=true;
    return 0;
}

static int p4_plan_build(P4StreamPlan *s,const P4StreamConfig *cfg){
    P4PlanWindow *w=&s->window[s->slot];
    P4WindowKernel *p=&w->plan;
    const P4PlanWindow *old=&s->window[s->current];
    unsigned i=s->index;
    switch(s->stage){
    case P4_PLAN_LOAD: {
        TrajectorySegment segment;
        if(!cfg->get_segment(cfg->source,w->base+i,&segment))
            return p4_plan_fail(s,p4_message(P4_MSG_STREAM_SOURCE));
        if(!s->preflight_complete){
            if(w->base+i==0)memcpy(s->start,segment.start,sizeof(s->start));
            if(w->base+i+1==cfg->motion_count)memcpy(s->end,segment.end,sizeof(s->end));
        }
        if(trajectory_append(p,cfg->id,i,segment)<0||
           (i+1==p->count&&trajectory_commit(p,cfg->id)<0))
            return p4_plan_fail(s,p4_message_from_portable(p->error));
        if(++s->index==p->count)s->stage=P4_PLAN_GEOMETRY;
        return 0;
    }
    case P4_PLAN_GEOMETRY: {
        /* Reuse the native geometry and density certificate. The rolling
         * velocity profile below uses the adopted seam's entry velocity. */
        if(p->prepare_phase==3){p->prepare_phase=7;p->prepare_index=0;}
        const TrajectorySegment *source=p->prepare_phase==0?&p->segments[p->prepare_index]:NULL;
        int ready=trajectory_prepare_step(p,1);
        if(ready<0){
            P4Message reason=p4_message_from_portable(p->error);
            if(source&&source->source_line&&reason.id==P4_MSG_CONTROL_SOFT_LIMIT){
                reason=p4_message(P4_MSG_STREAM_SOURCE_LIMIT);
                reason.fields=P4_MSG_PARAM_SEQUENCE;reason.sequence=source->source_line;
                for(unsigned a=0;a<3;a++){
                    const double target=source->end[a],min=p->config.min[a],max=p->config.max[a];
                    const bool outside=target<min||target>max;
                    if(outside||source->start[a]<min||source->start[a]>max){
                        const double limit=target<min?min:max;
                        if(outside&&fabs(target)<9e9&&fabs(limit)<9e9){
                            reason.fields|=P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED;
                            reason.actual=llround(target*1e6);reason.expected=llround(limit*1e6);
                        }
                        reason.fields|=P4_MSG_PARAM_AXIS;reason.axis=(int32_t)a;break;
                    }
                }
            }
            return p4_plan_fail(s,reason);
        }
        if(!ready)return 0;
        if(s->preflight_complete)return p4_plan_begin_profiles(s,w);
        s->saved_first=true;s->building=false;
        if(w->final)s->preflight_complete=true;
        else s->preflight_base+=P4_STREAM_WINDOW_SEGMENTS/2-1;
        return 0;
    }
    case P4_PLAN_NODES:
        p->node[i]=i==w->first?(s->has_current?old->plan.node[old->seam]:0.):
            i==p->piece_count||p->pieces[i-1].stop_after?0.:fmin(p->pieces[i-1].limit,p->pieces[i].limit);
        if(++s->index>p->piece_count){s->stage=P4_PLAN_BACKWARD;s->index=p->piece_count;}
        return 0;
    case P4_PLAN_BACKWARD: {
        i=--s->index;
        const double reachable=hypot(p->node[i+1],sqrt(p->budget*p->pieces[i].length));
        if(i==w->first){
            if(p->node[i]>reachable+1e-8||p->node[i]>p->pieces[i].limit+1e-8)
                return p4_plan_fail(s,p4_message(P4_MSG_STREAM_ENTRY));
            s->stage=P4_PLAN_FORWARD;
        }else p->node[i]=fmin(p->node[i],reachable);
        return 0;
    }
    case P4_PLAN_FORWARD:
        p->node[i+1]=fmin(p->node[i+1],hypot(p->node[i],sqrt(p->budget*p->pieces[i].length)));
        if(++s->index==p->piece_count){
            s->stage=P4_PLAN_PROFILES;s->index=w->first;p->length=p->total=0.;
        }
        return 0;
    case P4_PLAN_PROFILES: {
        TrajectoryCurve *c=&p->pieces[i];
        const double origin=s->has_current?old->plan.pieces[old->seam].distance:0.;
        c->vin=p->node[i];c->vout=p->node[i+1];c->distance=origin+p->length;
        trajectory_profile_values(c->length,c->vin,c->vout,c->limit,p->budget*.5,&c->peak,&c->ta,&c->tc,&c->td);
        c->total=c->ta+c->tc+c->td;
        if(i==w->seam)w->time_to_seam=p->total;
        p->length+=c->length;p->total+=c->total;
        if(!isfinite(p->total)||!isfinite(p->length)||c->total<=0.)
            return p4_plan_fail(s,p4_message(P4_MSG_STREAM_GEOMETRY));
        if(++s->index!=p->piece_count)return 0;
        w->generation=++s->generation;s->building=false;
        if(w->final)s->total=w->time_origin+p->total;
        if(s->has_current){s->next_ready=true;s->published_generation=w->generation;}
        else{s->has_current=true;s->piece=w->first;}
        return 0;
    }
    }
    return p4_plan_fail(s,p4_message(P4_MSG_STREAM_PREPARE));
}

static P4StreamLimit p4_plan_limit_reason(const char *reason){
    if(!reason||!*reason)return P4_STREAM_LIMIT_NONE;
    if(!strcmp(reason,"feed"))return P4_STREAM_LIMIT_FEED;
    if(!strcmp(reason,"axis-speed"))return P4_STREAM_LIMIT_AXIS_SPEED;
    if(!strcmp(reason,"curvature"))return P4_STREAM_LIMIT_CURVATURE;
    return P4_STREAM_LIMIT_UNKNOWN;
}

static double p4_plan_piece_distance(const TrajectoryCurve *c,double t,double a){
    if(t>=c->total)return c->length;
    if(t<c->ta)return c->vin*t+.5*a*t*t;
    if(t<c->ta+c->tc)return .5*(c->vin+c->peak)*c->ta+c->peak*(t-c->ta);
    const double left=c->total-t;
    return c->length-c->vout*left-.5*a*left*left;
}

static int p4_plan_emit(P4StreamPlan *s,P4StreamPoint *out,bool stop){
    const P4PlanWindow *w=&s->window[s->current];
    const TrajectoryCurve *c=&w->plan.pieces[s->piece];
    const double t=s->piece_time;
    const double distance=fmax(0.,fmin(c->length,p4_plan_piece_distance(c,t,w->plan.budget*.5)));
    *out=(P4StreamPoint){.piece_s=distance,.progress=c->distance+distance,
        .requested_feed=c->requested_feed,.effective_feed_cap=c->limit,
        .source_index=w->base+c->source_index,.source_line=c->source_line,.generation=w->generation,
        .kind=c->kind,.plane=c->plane,.limit_reason=p4_plan_limit_reason(c->limit_reason),
        .stop=stop,.final=stop&&w->final&&s->piece+1==w->plan.piece_count,
        .cruise=!stop&&c->tc>0.&&t>=c->ta&&t<c->ta+c->tc};
    double parameter,first[3],second[3];
    if(trajectory_curve_parameter(c,distance,&parameter))
        return p4_plan_fail(s,p4_message(P4_MSG_STREAM_GEOMETRY));
    trajectory_curve_eval(c,parameter,out->position,first,second);
    s->sampling=false;s->after_stop=stop;s->finished=out->final;
    return 1;
}

static int p4_plan_sample(P4StreamPlan *s,P4StreamPoint *out){
    if(!s->started){s->started=true;return p4_plan_emit(s,out,false);}
    if(!s->sampling){
        s->remaining=.001;s->sampling=true;
        if(s->after_stop){s->piece++;s->piece_time=0.;s->after_stop=false;}
    }
    for(unsigned transitions=0;transitions<32;transitions++){
        P4PlanWindow *w=&s->window[s->current];
        if(!w->final&&s->piece==w->seam){
            if(!s->next_ready)return 0;
            s->current^=1U;w=&s->window[s->current];
            s->piece=w->first;s->next_ready=false;
        }
        const TrajectoryCurve *c=&w->plan.pieces[s->piece];
        const double left=c->total-s->piece_time;
        if(s->remaining+1e-14<left){
            s->piece_time+=s->remaining;
            return p4_plan_emit(s,out,false);
        }
        if(c->stop_after){
            /* End the nominal row at the exact stop position. CPU1 decides
             * when to continue based on measured settling and NC events. */
            s->piece_time=c->total;return p4_plan_emit(s,out,true);
        }
        s->remaining=fmax(0.,s->remaining-left);s->piece_time=0.;s->piece++;
    }
    return p4_plan_fail(s,p4_message(P4_MSG_STREAM_SEGMENT_DENSITY));
}

/* One CPU0 work item. Returns 1 for a row, 0 to continue planning (or when
 * idle), -1 for a fault. A full sample queue can still allow planning ahead. */
static int p4_stream_plan_step(P4StreamPlan *s,const P4StreamConfig *cfg,P4StreamPoint *out){
    if(s->error.id)return -1;
    if(s->finished)return 0;
    if(!s->preflight_complete){
        if(!s->building){
            s->total=NAN;
            if(!p4_plan_begin_window(s,cfg,s->saved_first?1U:0U,s->preflight_base))
                return p4_plan_fail(s,p4_message(P4_MSG_STREAM_PREPARE));
        }
        return p4_plan_build(s,cfg);
    }
    if(!s->has_current){
        if(!s->building){
            s->slot=0;
            if(p4_plan_begin_profiles(s,&s->window[0])<0)return -1;
        }
        return p4_plan_build(s,cfg);
    }
    if(out){
        int row=p4_plan_sample(s,out);
        if(row)return row;
    }
    const P4PlanWindow *w=&s->window[s->current];
    if(!w->final&&!s->next_ready){
        if(!s->building){
            const unsigned base=w->base+w->plan.pieces[w->seam].source_index-1U;
            if(!p4_plan_begin_window(s,cfg,s->current^1U,base))
                return p4_plan_fail(s,p4_message(P4_MSG_STREAM_PREPARE));
        }
        return p4_plan_build(s,cfg);
    }
    return 0;
}

#endif
