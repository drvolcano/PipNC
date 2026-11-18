/* Allocation-free coordinated XY reference and vector position controller. */
#ifndef PIPNC_ETHERCAT_PATH_H
#define PIPNC_ETHERCAT_PATH_H
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <string.h>
#include "limits.h"
#define PATH_PI 3.14159265358979323846
typedef struct {
    uint64_t id;int kind;
    double sx,sy,ex,ey,cx,cy,sweep,feed,accel,decel;
} PathSpec;
typedef struct {
    double min[2],max[2],max_speed[2],kv[2],max_error[2],tolerance[2],tracking_tolerance[2],acceleration[2],deceleration[2];
    double position_epsilon[2];
} PathConfig;
typedef struct {double scale,squares,maximum;} PathMetric;
typedef struct {
    uint64_t samples;
    PathMetric following,radial,contour;
    double correction_max;
} PathQuality;
typedef struct {
    PathSpec spec;PathConfig config;
    bool active,finished,fault;const char *error;int fault_axis;
    double length,progress,velocity,elapsed,radius,angle,budget;
    double peak,ta,tc,td,total;
    double target[2],ff[2],output[2],correction[2],actual[2],following[2],previous_actual[2];
    unsigned quiet;bool previous_valid;
    PathQuality quality[3]; /* all valid samples / moving / constant-feed cruise */
    uint64_t quality_invalid;
    double endpoint_error,closure;
} PathState;
static inline void path_metric_add(PathMetric *m,double value) {
    value=fabs(value);m->maximum=fmax(m->maximum,value);
    if(value==0.)return;
    if(m->scale<value){double ratio=m->scale/value;m->squares=1.+m->squares*ratio*ratio;m->scale=value;}
    else {double ratio=value/m->scale;m->squares+=ratio*ratio;}
}
static inline double path_metric_rms(PathMetric m,uint64_t samples) {
    return samples && m.scale?m.scale*sqrt(fmin(1.,m.squares/(double)samples)):0.;
}
static inline bool path_is_cruising(const PathState *p) {
    return p->tc>0. && p->elapsed>=p->ta && p->elapsed<p->ta+p->tc && p->velocity>0.;
}
static inline void path_quality_sample(PathState *p) {
    const double following=hypot(p->following[0],p->following[1]);
    const double radial=p->spec.kind==2?fabs(hypot(p->actual[0]-p->spec.cx,p->actual[1]-p->spec.cy)-p->radius):0.;
    const double contour=p->spec.kind==2?radial:fabs(
        (p->spec.ex-p->spec.sx)/p->length*(p->actual[1]-p->spec.sy)-
        (p->spec.ey-p->spec.sy)/p->length*(p->actual[0]-p->spec.sx));
    const double endpoint=hypot(p->actual[0]-p->spec.ex,p->actual[1]-p->spec.ey);
    const double closure=hypot(p->actual[0]-p->spec.sx,p->actual[1]-p->spec.sy);
    if(!isfinite(following) || !isfinite(radial) || !isfinite(contour) || !isfinite(endpoint) || !isfinite(closure)) {p->quality_invalid++;return;}
    p->endpoint_error=endpoint;p->closure=closure;
    for(unsigned group=0;group<3;group++) {
        if((group==1 && p->velocity==0.) || (group==2 && !path_is_cruising(p)))continue;
        PathQuality *q=&p->quality[group];q->samples++;
        path_metric_add(&q->following,following);path_metric_add(&q->radial,radial);path_metric_add(&q->contour,contour);
    }
}
static inline void path_quality_correction(PathState *p) {
    const double correction=hypot(p->correction[0],p->correction[1]);
    if(!isfinite(correction)) {p->quality_invalid++;return;}
    for(unsigned group=0;group<3;group++) {
        if((group==1 && p->velocity==0.) || (group==2 && !path_is_cruising(p)))continue;
        p->quality[group].correction_max=fmax(p->quality[group].correction_max,correction);
    }
}
static inline bool path_angle_in(double angle,double start,double sweep) {
    if(fabs(sweep)>=2.*PATH_PI-1e-12)return true;
    double delta=fmod((sweep>0.?angle-start:start-angle)+4.*PATH_PI,2.*PATH_PI);
    return delta<=fabs(sweep)+1e-12;
}
static inline double path_budget(const PathSpec *s,const PathConfig *c) {
    double a=fmin(s->accel,s->decel);
    for(unsigned i=0;i<2;i++)a=fmin(a,fmin(c->acceleration[i],c->deceleration[i]));
    return a;
}
static inline const char *path_validate(const PathSpec *s,const PathConfig *c) {
    const double values[]={s->sx,s->sy,s->ex,s->ey,s->cx,s->cy,s->sweep,s->feed,s->accel,s->decel};
    for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);i++)if(!isfinite(values[i]))return "geometry";
    if(!s->id || (s->kind!=1 && s->kind!=2))return "geometry";
    if(s->feed<.1)return "speed-limit";
    if(s->accel<1. || s->accel>250. || s->decel<1. || s->decel>250.)return "acceleration-limit";
    const double start[]={s->sx,s->sy},end[]={s->ex,s->ey};
    for(unsigned i=0;i<2;i++) {
        if(!isfinite(c->min[i]) || !isfinite(c->max[i]) || c->min[i]>c->max[i] ||
           !isfinite(c->max_speed[i]) || c->max_speed[i]<=0. || !isfinite(c->kv[i]) || c->kv[i]<0. ||
           !isfinite(c->max_error[i]) || c->max_error[i]<=0. || !isfinite(c->tolerance[i]) ||
           c->tolerance[i]<=0. || c->tolerance[i]>c->max_error[i] || !isfinite(c->tracking_tolerance[i]) ||
           c->tracking_tolerance[i]<0. || c->tracking_tolerance[i]>c->tolerance[i] || !isfinite(c->acceleration[i]) ||
           c->acceleration[i]<=0. || !isfinite(c->deceleration[i]) || c->deceleration[i]<=0. ||
           !isfinite(c->position_epsilon[i]) || c->position_epsilon[i]<0.)return "motion-invalid";
        if(start[i]<c->min[i] || start[i]>c->max[i] || end[i]<c->min[i] || end[i]>c->max[i])return "soft-limit";
    }
    double peak[2],length=0.;
    if(s->kind==1) {
        if(s->cx || s->cy || s->sweep)return "geometry";
        length=hypot(s->ex-s->sx,s->ey-s->sy);if(!isfinite(length) || length<.001)return "geometry";
        peak[0]=fabs(s->ex-s->sx)/length;peak[1]=fabs(s->ey-s->sy)/length;
    } else {
        double r=hypot(s->sx-s->cx,s->sy-s->cy),angle=atan2(s->sy-s->cy,s->sx-s->cx);
        if(!isfinite(r) || r<.001 || r>1e6 || fabs(s->sweep)<1e-6 || fabs(s->sweep)>2.*PATH_PI+1e-12)return "geometry";
        length=r*fabs(s->sweep);if(!isfinite(length) || length<.001)return "geometry";
        double endpoint[2]={s->cx+r*cos(angle+s->sweep),s->cy+r*sin(angle+s->sweep)};
        if(!isfinite(endpoint[0]) || !isfinite(endpoint[1]) || hypot(s->ex-endpoint[0],s->ey-endpoint[1])>.01)return "geometry";
        for(unsigned i=0;i<2;i++)if(endpoint[i]<c->min[i] || endpoint[i]>c->max[i])return "soft-limit";
        peak[0]=fmax(fabs(sin(angle)),fabs(sin(angle+s->sweep)));
        peak[1]=fmax(fabs(cos(angle)),fabs(cos(angle+s->sweep)));
        for(unsigned q=0;q<4;q++)if(path_angle_in(q*PATH_PI/2.,angle,s->sweep)) {
            double x=s->cx+r*cos(q*PATH_PI/2.),y=s->cy+r*sin(q*PATH_PI/2.);
            if(x<c->min[0] || x>c->max[0] || y<c->min[1] || y>c->max[1])return "soft-limit";
            peak[q%2?0:1]=1.;
        }
        if(s->feed*s->feed/r>path_budget(s,c)*.5+1e-12)return "acceleration-limit";
    }
    /* Reserve the entire allowed position-error correction before admission. */
    for(unsigned i=0;i<2;i++)if(s->feed*peak[i]+c->kv[i]*c->max_error[i]>c->max_speed[i]+1e-9)return "speed-limit";
    const double a=path_budget(s,c)*.5,velocity=fmin(s->feed,sqrt(length*a));
    const double total=2.*velocity/a+fmax(0.,(length-velocity*velocity/a)/velocity);
    if(!isfinite(a) || a<=0. || !isfinite(velocity) || velocity<=0. || !isfinite(total) || total<=0.)return "geometry";
    return NULL;
}
static inline bool path_spec_equal(PathSpec a,PathSpec b) {
    return a.id==b.id && a.kind==b.kind && a.sx==b.sx && a.sy==b.sy && a.ex==b.ex && a.ey==b.ey &&
           a.cx==b.cx && a.cy==b.cy && a.sweep==b.sweep && a.feed==b.feed && a.accel==b.accel && a.decel==b.decel;
}
static inline void path_abort(PathState *p,const char *reason) {
    if(p->active || p->finished) {p->active=false;p->finished=false;p->error=reason;}
    p->velocity=0.;p->output[0]=p->output[1]=0.;
}
static inline int path_fail(PathState *p,const char *reason,int axis) {
    path_abort(p,reason);p->error=reason;p->fault=true;p->fault_axis=axis;return -1;
}
static inline int path_start(PathState *p,PathSpec s,PathConfig c,const double actual[2]) {
    if(s.id==p->spec.id) {
        if(path_spec_equal(s,p->spec) && (p->active || p->finished))return 0;
        return path_fail(p,"motion-invalid",-1);
    }
    if(!s.id || s.id<p->spec.id)return path_fail(p,"motion-invalid",-1);
    if(p->active)return path_fail(p,"busy",-1);
    const char *error=path_validate(&s,&c);
    memset(p,0,sizeof(*p));p->spec=s;p->config=c;p->error="";p->fault_axis=-1;
    if(error)return path_fail(p,error,-1);
    const double start[2]={s.sx,s.sy};
    for(unsigned i=0;i<2;i++)if(!isfinite(actual[i]) || fabs(actual[i]-start[i])>(c.min[i]==c.max[i]?c.position_epsilon[i]:.01) ||
       (c.position_epsilon[i]>0. && (actual[i]<c.min[i]-c.position_epsilon[i] || actual[i]>c.max[i]+c.position_epsilon[i])))return path_fail(p,"start-mismatch",(int)i);
    p->radius=hypot(s.sx-s.cx,s.sy-s.cy);p->angle=atan2(s.sy-s.cy,s.sx-s.cx);
    p->length=s.kind==1?hypot(s.ex-s.sx,s.ey-s.sy):p->radius*fabs(s.sweep);
    p->budget=path_budget(&s,&c);const double a=p->budget*.5;
    p->peak=fmin(s.feed,sqrt(p->length*a));p->ta=p->td=p->peak/a;
    p->tc=fmax(0.,(p->length-p->peak*p->peak/a)/p->peak);p->total=p->ta+p->tc+p->td;
    if(!isfinite(p->length) || !isfinite(p->total) || p->total<=0.)return path_fail(p,"geometry",-1);
    p->target[0]=s.sx;p->target[1]=s.sy;p->actual[0]=actual[0];p->actual[1]=actual[1];p->active=true;
    return 0;
}
static inline bool path_output(PathState *p,const double desired[2],double dt) {
    double low[2],high[2],a=p->budget/sqrt(2.);
    for(unsigned i=0;i<2;i++) {
        low[i]=-fmin(p->config.max_speed[i],work_limits_boundary_speed(p->actual[i]-p->config.min[i],a,.010+dt));
        high[i]=fmin(p->config.max_speed[i],work_limits_boundary_speed(p->config.max[i]-p->actual[i],a,.010+dt));
    }
    return work_limits_project(2,p->output,desired,low,high,p->budget*dt,p->output);
}
static inline int path_step(PathState *p,const double actual[2],double dt,bool ready) {
    if(!p->active)return p->fault?-1:0;
    if(!isfinite(dt) || dt<=0. || dt>.0100000001)return path_fail(p,"cycle-gap",-1);
    for(unsigned i=0;i<2;i++) {
        if(!isfinite(actual[i]))return path_fail(p,"motion-invalid",(int)i);
        if(p->config.position_epsilon[i]>0. && (actual[i]<p->config.min[i]-p->config.position_epsilon[i] ||
           actual[i]>p->config.max[i]+p->config.position_epsilon[i]))return path_fail(p,"soft-limit",(int)i);
    }
    if(!ready) {if(p->elapsed>0.)return path_fail(p,"drive",-1);return 0;}
    p->elapsed=fmin(p->total,p->elapsed+dt);
    const double a=p->budget*.5,t=p->elapsed;
    if(t<p->ta){p->velocity=a*t;p->progress=.5*a*t*t;}
    else if(t<p->ta+p->tc){p->velocity=p->peak;p->progress=.5*p->peak*p->ta+p->peak*(t-p->ta);}
    else {double remaining=fmax(0.,p->total-t);p->velocity=a*remaining;p->progress=p->length-.5*a*remaining*remaining;}
    if(t>=p->total){p->progress=p->length;p->velocity=0.;}
    double tangent[2];
    if(p->spec.kind==1){
        tangent[0]=(p->spec.ex-p->spec.sx)/p->length;tangent[1]=(p->spec.ey-p->spec.sy)/p->length;
        p->target[0]=p->spec.sx+tangent[0]*p->progress;p->target[1]=p->spec.sy+tangent[1]*p->progress;
    } else {
        const double direction=p->spec.sweep>0.?1.:-1.,angle=p->angle+direction*p->progress/p->radius;
        p->target[0]=p->spec.cx+p->radius*cos(angle);p->target[1]=p->spec.cy+p->radius*sin(angle);
        tangent[0]=-direction*sin(angle);tangent[1]=direction*cos(angle);
    }
    if(t>=p->total){p->target[0]=p->spec.ex;p->target[1]=p->spec.ey;}
    double desired[2],change[2];
    const bool reference_stopped=p->elapsed>=p->total && p->velocity==0.;
    bool settled=reference_stopped;
    for(unsigned i=0;i<2;i++){p->actual[i]=actual[i];p->following[i]=p->target[i]-actual[i];}
    path_quality_sample(p);
    for(unsigned i=0;i<2;i++) {
        if(fabs(p->following[i])>p->config.max_error[i])return path_fail(p,"following-error",(int)i);
        const double tolerance=p->config.min[i]==p->config.max[i]?
            fmin(p->config.tolerance[i],p->config.position_epsilon[i]):p->config.tolerance[i];
        const double deadband=reference_stopped?tolerance:p->config.tracking_tolerance[i];
        desired[i]=fabs(p->following[i])<=deadband?0.:p->config.kv[i]*p->following[i];
        change[i]=desired[i]-p->correction[i];
        settled=settled && fabs(p->following[i])<=tolerance && p->previous_valid && actual[i]==p->previous_actual[i];
    }
    double length=hypot(change[0],change[1]);
    const double reserve=p->budget*(1.-1./sqrt(2.));
    const double scale=length>reserve*dt?reserve*dt/length:1.;
    for(unsigned i=0;i<2;i++) {
        p->correction[i]+=scale*change[i];p->ff[i]=tangent[i]*p->velocity;
        desired[i]=p->ff[i]+p->correction[i];
        if(fabs(desired[i])>p->config.max_speed[i]+1e-8)return path_fail(p,"speed-limit",(int)i);
    }
    if(!path_output(p,desired,dt))return path_fail(p,"soft-limit",-1);
    for(unsigned i=0;i<2;i++) {
        settled=settled && fabs(p->output[i])<=1e-9;
        p->previous_actual[i]=actual[i];
    }
    path_quality_correction(p);
    p->previous_valid=true;p->quiet=settled?p->quiet+1:0;
    if(p->quiet>=5){p->active=false;p->finished=true;p->error="";p->output[0]=p->output[1]=0.;}
    return 0;
}
#endif
