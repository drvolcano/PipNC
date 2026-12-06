/* Bounded native XYZ program geometry, lookahead and vector controller.
 * Upload and preparation never move a drive. prepare_step's budget limits the
 * number of fixed-cost items processed per call; no allocation or file IO.
 * All positions are machine millimetres; feed is mm/s, acceleration mm/s^2.
 */
#ifndef PIPNC_ETHERCAT_TRAJECTORY_H
#define PIPNC_ETHERCAT_TRAJECTORY_H
#include <stdbool.h>
#include <stdint.h>
#include <float.h>
#include <math.h>
#include <string.h>
#include "limits.h"
#ifndef TRAJECTORY_MAX_SEGMENTS
#define TRAJECTORY_MAX_SEGMENTS 8192U
#endif
#define TRAJECTORY_MAX_PIECES (2U*TRAJECTORY_MAX_SEGMENTS-1U)
#define TRAJECTORY_LUT 16U
#define TRAJECTORY_PI 3.14159265358979323846
#define TRAJECTORY_MAX_OVERRIDE_REVISION UINT64_C(9007199254740991)

typedef struct {
    int kind,plane; /* 1 LINE, 2 ARC; RH planes17 XY,18 ZX,19 YZ */
    unsigned source_line;
    bool barrier_after; /* Native program event boundary; never a new curve. */
    bool rapid; /* G0, including a positive explicit rapid cap; never feed-scaled. */
    double start[3],end[3],center[3],sweep,feed,blend_tolerance_mm;
    /* feed0 is AUTO rapid on LINE only; positive feeds are explicit caps. */
} TrajectorySegment;
typedef struct {
    double min[3],max[3],max_speed[3],kv[3],max_error[3];
    double tracking_tolerance[3],tolerance[3],acceleration[3],deceleration[3];
    double position_epsilon[3];bool z_guard;
} TrajectoryConfig;
typedef struct {double scale,squares,maximum;} TrajectoryMetric;
typedef struct {uint64_t samples;TrajectoryMetric following,contour;double correction_max;} TrajectoryQuality;
typedef struct {
    int kind,plane;unsigned source_index,source_line;
    bool stop_after;
    double start[3],end[3],center[3],sweep,radius,angle,axial;
    double control[4][3],lut[TRAJECTORY_LUT+1];
    double length,curvature,tangent_max[3],limit,requested_feed,vin,vout,peak,ta,tc,td,total,deviation,distance;
    const char *limit_reason;
} TrajectoryCurve;
typedef struct {double length,curvature,trim_in,trim_out,feed;bool smooth,blend;} TrajectoryMeta;
typedef struct {
    uint64_t id;
    TrajectoryConfig config;
    bool loading,preparing,ready,active,paused,finished,fault,requested_pause;
    const char *error;int fault_axis;
    unsigned count,loaded,prepare_phase,prepare_index,piece_count,piece_index,segment_index,source_line;
    double accel,decel,budget,length,progress,elapsed,total,velocity,peak,max_feed;
    double requested_feed,effective_feed_cap;const char *limit_reason;
    double override_percent,override_requested_percent,override_remaining_seconds; /* Last applied remaining-time forecast. */
    uint64_t override_revision,override_applied_revision;
    bool override_preparing;const char *override_error;
    double target[3],ff[3],output[3],correction[3],actual[3],following[3],previous_actual[3];
    unsigned quiet;bool previous_valid;
    TrajectoryQuality quality[3];uint64_t quality_invalid;double endpoint_error,closure;
    /* Private execution profile and bounded storage. Never serialize arrays. */
    double piece_s,profile_origin,profile_time,profile_vin,profile_vout,profile_peak,profile_ta,profile_tc,profile_td,profile_total;
    bool profile_valid,boundary_wait,ever_started,boundary_hold,boundary_ready;
    bool override_before_start;
    unsigned override_phase,override_index,override_first;
    double override_first_s,override_elapsed,override_sum,override_peak,override_max_feed;
    double node[TRAJECTORY_MAX_PIECES+1];
    TrajectoryMeta meta[TRAJECTORY_MAX_SEGMENTS];
    TrajectorySegment segments[TRAJECTORY_MAX_SEGMENTS];
    TrajectoryCurve pieces[TRAJECTORY_MAX_PIECES];
} TrajectoryState;

static inline double trajectory_dot(const double a[3],const double b[3]) {return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static inline double trajectory_norm(const double p[3]) {
    /* Most vectors fit in the normal squared range. Preserve the scaled
     * norm for underflow, overflow and non-finite inputs. */
    if(p[0]==0.&&p[1]==0.&&p[2]==0.)return 0.;
    double squared=trajectory_dot(p,p);
    if(squared>=DBL_MIN&&squared<=DBL_MAX)return sqrt(squared);
    return hypot(hypot(p[0],p[1]),p[2]);
}
static inline void trajectory_axes(int plane,unsigned a[3]) {
    a[0]=plane==18?2U:plane==19?1U:0U;a[1]=plane==18?0U:plane==19?2U:1U;a[2]=plane==18?1U:plane==19?0U:2U;
}
static inline void trajectory_metric_add(TrajectoryMetric *m,double v) {
    v=fabs(v);m->maximum=fmax(m->maximum,v);if(!v)return;
    if(m->scale<v){double r=m->scale/v;m->squares=1.+m->squares*r*r;m->scale=v;}
    else{double r=v/m->scale;m->squares+=r*r;}
}
static inline double trajectory_metric_rms(TrajectoryMetric m,uint64_t n) {return n && m.scale?m.scale*sqrt(fmin(1.,m.squares/n)):0.;}
static inline const char *trajectory_phase_name(const TrajectoryState *p) {
    return p->fault?"failed":p->loading?"loading":p->preparing||p->override_preparing?"preparing":p->paused?"paused":p->active?"running":p->finished?"complete":p->ready?"ready":"idle";
}
static inline void trajectory_abort(TrajectoryState *p,const char *reason) {
    p->loading=p->preparing=p->ready=p->active=p->paused=p->finished=false;p->velocity=0.;p->error=reason;
    p->override_preparing=false;
    for(unsigned i=0;i<3;i++)p->output[i]=p->ff[i]=p->correction[i]=0.;
}
static inline int trajectory_fail(TrajectoryState *p,const char *reason,int axis) {
    trajectory_abort(p,reason);p->fault=true;p->fault_axis=axis;return -1;
}
static inline const char *trajectory_config_valid(const TrajectoryConfig *c,double accel,double decel) {
    if(!isfinite(accel)||!isfinite(decel)||accel<1.||decel<1.||accel>250.||decel>250.)return "acceleration-limit";
    for(unsigned i=0;i<3;i++) {
        const double values[]={c->min[i],c->max[i],c->max_speed[i],c->kv[i],c->max_error[i],c->tracking_tolerance[i],c->tolerance[i],c->acceleration[i],c->deceleration[i],c->position_epsilon[i]};
        for(unsigned k=0;k<sizeof(values)/sizeof(values[0]);k++)if(!isfinite(values[k]))return "motion-invalid";
        if(c->min[i]>c->max[i]||c->position_epsilon[i]<0.||c->max_speed[i]<=0.||c->kv[i]<=0.||c->kv[i]>100.||c->max_error[i]<=0.||
           c->tolerance[i]<=0.||c->tolerance[i]>c->max_error[i]||c->tracking_tolerance[i]<0.||c->tracking_tolerance[i]>c->tolerance[i])return "motion-invalid";
        if(accel>c->acceleration[i]||decel>c->deceleration[i])return "acceleration-limit";
    }
    return NULL;
}
/* Only the small header is cleared; large fixed arrays are overwritten as
 * admitted, never memset/scanned in the real-time begin/abort path. */
static inline int trajectory_begin(TrajectoryState *p,uint64_t id,unsigned count,TrajectoryConfig c,double accel,double decel) {
    if(p->active||p->loading||p->preparing||p->override_preparing)return trajectory_fail(p,"busy",-1);
    if(!id||id<=p->id||!count||count>TRAJECTORY_MAX_SEGMENTS)return trajectory_fail(p,"motion-invalid",-1);
    const char *error=trajectory_config_valid(&c,accel,decel);
    if(error)return trajectory_fail(p,error,-1);
    memset(p,0,(size_t)((char *)&p->node-(char *)p));
    p->id=id;p->count=count;p->config=c;p->accel=accel;p->decel=decel;p->budget=fmin(accel,decel);p->loading=true;p->error="";p->fault_axis=-1;
    p->override_percent=p->override_requested_percent=100.;p->override_error="";
    return 0;
}
static inline int trajectory_append(TrajectoryState *p,uint64_t id,unsigned index,TrajectorySegment s) {
    if(!p->loading||id!=p->id||index!=p->loaded||index>=p->count)return trajectory_fail(p,"upload-order",-1);
    p->segments[index]=s;p->meta[index]=(TrajectoryMeta){0};p->loaded++;return 0;
}
static inline int trajectory_commit(TrajectoryState *p,uint64_t id) {
    if(!p->loading||id!=p->id||p->loaded!=p->count)return trajectory_fail(p,"upload-incomplete",-1);
    p->loading=false;p->preparing=true;p->prepare_phase=0;p->prepare_index=0;return 0;
}

static inline bool trajectory_angle_in(double angle,double start,double sweep) {
    if(fabs(sweep)>=2.*TRAJECTORY_PI-1e-12)return true;
    double value=fmod((sweep>0.?angle-start:start-angle)+4.*TRAJECTORY_PI,2.*TRAJECTORY_PI);
    return value<=fabs(sweep)+1e-12;
}
static inline void trajectory_blend_derivative(const TrajectoryCurve *c,double q,double first[3]) {
    const double u=1.-q,aa=u*u,ab=2.*u*q,bb=q*q;
    for(unsigned i=0;i<3;i++)
        first[i]=3.*(aa*(c->control[1][i]-c->control[0][i])+ab*(c->control[2][i]-c->control[1][i])+bb*(c->control[3][i]-c->control[2][i]));
}
static inline void trajectory_line_arc_eval(const TrajectoryCurve *c,double q,double pos[3],double first[3],double second[3]) {
    if(c->kind==1) {
        for(unsigned i=0;i<3;i++){first[i]=c->end[i]-c->start[i];pos[i]=c->start[i]+q*first[i];second[i]=0.;}
    } else {
        unsigned a[3];trajectory_axes(c->plane,a);double angle=c->angle+c->sweep*q;
        const double cosine=cos(angle),sine=sin(angle);
        pos[a[0]]=c->center[a[0]]+c->radius*cosine;pos[a[1]]=c->center[a[1]]+c->radius*sine;pos[a[2]]=c->start[a[2]]+q*c->axial;
        first[a[0]]=-c->radius*c->sweep*sine;first[a[1]]=c->radius*c->sweep*cosine;first[a[2]]=c->axial;
        second[a[0]]=-c->radius*c->sweep*c->sweep*cosine;second[a[1]]=-c->radius*c->sweep*c->sweep*sine;second[a[2]]=0.;
    }
    if(q==0.)memcpy(pos,c->start,3*sizeof(double));
    if(q==1.)memcpy(pos,c->end,3*sizeof(double));
}
static inline void trajectory_curve_eval(const TrajectoryCurve *c,double q,double pos[3],double first[3],double second[3]) {
    if(c->kind==3) {
        double u=1.-q;
        trajectory_blend_derivative(c,q,first);
        for(unsigned i=0;i<3;i++) {
            const double *a=c->control[0],*b=c->control[1],*d=c->control[2],*e=c->control[3];
            pos[i]=u*u*u*a[i]+3.*u*u*q*b[i]+3.*u*q*q*d[i]+q*q*q*e[i];
            second[i]=6.*(u*(d[i]-2.*b[i]+a[i])+q*(e[i]-2.*d[i]+b[i]));
        }
        if(q==0.)memcpy(pos,c->start,3*sizeof(double));
        if(q==1.)memcpy(pos,c->end,3*sizeof(double));
    }else trajectory_line_arc_eval(c,q,pos,first,second);
}
static inline double trajectory_blend_integral(const TrajectoryCurve *c,double lo,double hi) {
    static const double x[]={-.8611363115940525752,-.3399810435848562648,.3399810435848562648,.8611363115940525752};
    static const double w[]={.3478548451374538574,.6521451548625461426,.6521451548625461426,.3478548451374538574};
    double sum=0.,mid=(lo+hi)*.5,half=(hi-lo)*.5;
    for(unsigned j=0;j<4;j++){double d[3];trajectory_blend_derivative(c,mid+half*x[j],d);sum+=w[j]*trajectory_norm(d);}
    return half*sum;
}
static inline int trajectory_curve_parameter(const TrajectoryCurve *c,double s,double *q) {
    if(!isfinite(s)||s<0.||s>c->length+1e-8)return -1;
    if(s<=0.){*q=0.;return 0;}if(s>=c->length){*q=1.;return 0;}
    if(c->kind!=3){*q=s/c->length;return 0;}
    unsigned lo=0,hi=TRAJECTORY_LUT;
    while(hi-lo>1){unsigned m=(lo+hi)/2;if(c->lut[m]<=s)lo=m;else hi=m;}
    double left=(double)lo/TRAJECTORY_LUT,right=(double)hi/TRAJECTORY_LUT;
    const double anchor=left;double value=left+(right-left)*(s-c->lut[lo])/(c->lut[hi]-c->lut[lo]);
    for(unsigned j=0;j<8;j++) {
        double error=c->lut[lo]+trajectory_blend_integral(c,anchor,value)-s;
        if(fabs(error)<=1e-11*fmax(1.,c->length)){*q=value;return 0;}
        if(error>0.)right=value;else left=value;
        double d[3];trajectory_blend_derivative(c,value,d);
        double next=value-error/trajectory_norm(d);value=next>left&&next<right?next:(left+right)*.5;
    }
    *q=value;return fabs(c->lut[lo]+trajectory_blend_integral(c,anchor,value)-s)<=1e-8*fmax(1.,c->length)?0:-1;
}
static inline int trajectory_line_arc_at(const TrajectoryCurve *c,double s,double p[3],double tangent[3]) {
    if((c->kind!=1&&c->kind!=2)||!isfinite(c->length)||c->length<=0.||!isfinite(s)||s<0.||s>c->length+1e-8)return -1;
    double q=s>=c->length?1.:s<=0.?0.:s/c->length,d[3],dd[3];
    trajectory_line_arc_eval(c,q,p,d,dd);
    /* A line or helix has constant speed in normalized curve parameter. */
    for(unsigned i=0;i<3;i++)tangent[i]=d[i]/c->length;
    return 0;
}
static inline int trajectory_curve_at(const TrajectoryCurve *c,double s,double p[3],double tangent[3]) {
    if(c->kind!=3)return trajectory_line_arc_at(c,s,p,tangent);
    double q,d[3],dd[3];if(trajectory_curve_parameter(c,s,&q))return -1;
    trajectory_curve_eval(c,q,p,d,dd);
    double norm=trajectory_norm(d);if(!isfinite(norm)||norm<=0.)return -1;
    for(unsigned i=0;i<3;i++)tangent[i]=d[i]/norm;
    return 0;
}
static inline const char *trajectory_curve_source(TrajectoryCurve *c,const TrajectorySegment *s,const TrajectoryConfig *cfg,double budget,unsigned index) {
    memset(c,0,sizeof(*c));c->kind=s->kind;c->plane=s->plane;c->source_index=index;c->source_line=s->source_line;c->sweep=s->sweep;
    memcpy(c->start,s->start,sizeof(c->start));memcpy(c->end,s->end,sizeof(c->end));memcpy(c->center,s->center,sizeof(c->center));
    if((s->kind!=1&&s->kind!=2)||(s->plane!=17&&s->plane!=18&&s->plane!=19)||!isfinite(s->sweep)||
       !isfinite(s->feed)||s->feed<0.||!isfinite(s->blend_tolerance_mm)||s->blend_tolerance_mm<0.||s->blend_tolerance_mm>10.)return "geometry";
    for(unsigned i=0;i<3;i++) {
        if(!isfinite(s->start[i])||!isfinite(s->end[i])||!isfinite(s->center[i]))return "geometry";
        if(s->start[i]<cfg->min[i]||s->start[i]>cfg->max[i]||s->end[i]<cfg->min[i]||s->end[i]>cfg->max[i])return "soft-limit";
    }
    if(s->kind==1) {
        if(s->sweep||s->center[0]||s->center[1]||s->center[2])return "geometry";
        double delta[3];for(unsigned i=0;i<3;i++)delta[i]=s->end[i]-s->start[i];c->length=trajectory_norm(delta);
        if(!isfinite(c->length)||c->length<1e-6)return "geometry";
        for(unsigned i=0;i<3;i++)c->tangent_max[i]=fabs(delta[i])/c->length;
    } else {
        unsigned a[3];trajectory_axes(s->plane,a);
        c->radius=hypot(s->start[a[0]]-s->center[a[0]],s->start[a[1]]-s->center[a[1]]);
        c->angle=atan2(s->start[a[1]]-s->center[a[1]],s->start[a[0]]-s->center[a[0]]);c->axial=s->end[a[2]]-s->start[a[2]];
        if(!s->feed||!isfinite(c->radius)||c->radius<.001||c->radius>1e6||fabs(s->sweep)<1e-8||fabs(s->sweep)>2.*TRAJECTORY_PI+1e-12)return "geometry";
        c->length=hypot(c->radius*s->sweep,c->axial);if(!isfinite(c->length)||c->length<1e-6)return "geometry";
        double ex=s->center[a[0]]+c->radius*cos(c->angle+s->sweep),ey=s->center[a[1]]+c->radius*sin(c->angle+s->sweep);
        if(!isfinite(ex)||!isfinite(ey)||fabs(ex-s->end[a[0]])>1e-6||fabs(ey-s->end[a[1]])>1e-6)return "geometry";
        if(ex<cfg->min[a[0]]||ex>cfg->max[a[0]]||ey<cfg->min[a[1]]||ey>cfg->max[a[1]])return "soft-limit";
        double planar=fabs(c->radius*s->sweep)/c->length;
        c->tangent_max[a[0]]=planar*fmax(fabs(sin(c->angle)),fabs(sin(c->angle+s->sweep)));
        c->tangent_max[a[1]]=planar*fmax(fabs(cos(c->angle)),fabs(cos(c->angle+s->sweep)));c->tangent_max[a[2]]=fabs(c->axial)/c->length;
        for(unsigned k=0;k<4;k++)if(trajectory_angle_in(k*TRAJECTORY_PI/2.,c->angle,s->sweep)) {
            double x=s->center[a[0]]+c->radius*cos(k*TRAJECTORY_PI/2.),y=s->center[a[1]]+c->radius*sin(k*TRAJECTORY_PI/2.);
            if(x<cfg->min[a[0]]||x>cfg->max[a[0]]||y<cfg->min[a[1]]||y>cfg->max[a[1]])return "soft-limit";
            c->tangent_max[a[k%2?0:1]]=planar;
        }
        double h=c->axial/s->sweep;c->curvature=c->radius/(c->radius*c->radius+h*h);
    }
    double maximum=INFINITY;c->limit_reason="feed";
    for(unsigned i=0;i<3;i++)if(c->tangent_max[i]>0.)maximum=fmin(maximum,cfg->max_speed[i]/c->tangent_max[i]);
    if(!s->feed||s->feed>maximum)c->limit_reason="axis-speed";
    if(c->curvature>0.){double curved=sqrt(budget*.5/c->curvature);if(curved<maximum&&(!s->feed||s->feed>curved))c->limit_reason="curvature";maximum=fmin(maximum,curved);}
    if(!isfinite(maximum)||maximum<=0.)return "speed-limit";
    c->requested_feed=s->feed;c->limit=s->feed?fmin(s->feed,maximum):maximum;
    return NULL;
}
static inline const char *trajectory_blend(TrajectoryCurve *out,const TrajectoryCurve *a,const TrajectoryCurve *b,double d,const TrajectoryConfig *cfg,double budget) {
    memset(out,0,sizeof(*out));out->kind=3;out->plane=17;out->source_index=b->source_index;out->source_line=b->source_line;
    double ta[3],tb[3];if(trajectory_curve_at(a,a->length-d,out->start,ta)||trajectory_curve_at(b,d,out->end,tb))return "geometry";
    for(unsigned i=0;i<3;i++) {
        out->control[0][i]=out->start[i];out->control[1][i]=out->start[i]+2.*d/3.*ta[i];
        out->control[2][i]=out->end[i]-2.*d/3.*tb[i];out->control[3][i]=out->end[i];
        for(unsigned j=0;j<4;j++)if(out->control[j][i]<cfg->min[i]||out->control[j][i]>cfg->max[i])return "soft-limit";
    }
    double n[3],edge[3][3],second[2][3];
    for(unsigned i=0;i<3;i++)n[i]=ta[i]+tb[i];
    double nn=trajectory_norm(n);
    if(nn<1e-6)return "cusp";
    for(unsigned i=0;i<3;i++)n[i]/=nn;
    double minimum=INFINITY,maximum_second=0.;
    for(unsigned j=0;j<3;j++) {
        for(unsigned i=0;i<3;i++)edge[j][i]=out->control[j+1][i]-out->control[j][i];
        minimum=fmin(minimum,3.*trajectory_dot(edge[j],n));
    }
    if(minimum<=1e-9*d)return "cusp";
    for(unsigned j=0;j<2;j++){for(unsigned i=0;i<3;i++)second[j][i]=6.*(edge[j+1][i]-edge[j][i]);maximum_second=fmax(maximum_second,trajectory_norm(second[j]));}
    out->curvature=maximum_second/(minimum*minimum);out->limit=fmin(a->limit,b->limit);out->requested_feed=b->requested_feed;out->limit_reason="junction";
    if(out->curvature>0.)out->limit=fmin(out->limit,sqrt(budget*.5/out->curvature));
    for(unsigned i=0;i<3;i++) {
        out->tangent_max[i]=fmin(1.,3.*fmax(fmax(fabs(edge[0][i]),fabs(edge[1][i])),fabs(edge[2][i]))/minimum);
        if(out->tangent_max[i]>0.)out->limit=fmin(out->limit,cfg->max_speed[i]/out->tangent_max[i]);
    }
    out->lut[0]=0.;for(unsigned j=1;j<=TRAJECTORY_LUT;j++)out->lut[j]=out->lut[j-1]+trajectory_blend_integral(out,(double)(j-1)/TRAJECTORY_LUT,(double)j/TRAJECTORY_LUT);
    out->length=out->lut[TRAJECTORY_LUT];
    return !isfinite(out->length)||out->length<=0.||!isfinite(out->limit)||out->limit<=0.?"geometry":NULL;
}

static inline const char *trajectory_junction(TrajectoryState *p,unsigned i) {
    TrajectoryCurve a,b,blend;
    const char *error=trajectory_curve_source(&a,&p->segments[i],&p->config,p->budget,i);
    if(!error)error=trajectory_curve_source(&b,&p->segments[i+1],&p->config,p->budget,i+1);
    if(error)return error;
    double delta[3];
    for(unsigned k=0;k<3;k++)delta[k]=a.end[k]-b.start[k];
    if(trajectory_norm(delta)>1e-7)return "discontinuous";
    if(p->segments[i].barrier_after)return NULL;
    double tolerance=fmin(p->segments[i].blend_tolerance_mm,p->segments[i+1].blend_tolerance_mm);
    if(!tolerance)return NULL; /* G61 deliberately stops even collinear blocks. */
    double pa[3],pb[3],ta[3],tb[3];if(trajectory_curve_at(&a,a.length,pa,ta)||trajectory_curve_at(&b,0.,pb,tb))return "geometry";
    for(unsigned k=0;k<3;k++)delta[k]=ta[k]-tb[k];
    double difference=trajectory_norm(delta);
    if(difference<1e-10){p->meta[i].smooth=true;return NULL;}
    if(trajectory_dot(ta,tb)<-.999)return NULL; /* A reversal is an exact stop. */
    double curvature=fmax(a.curvature,b.curvature),d;
    /* Hausdorff certificate for the whole removed pair of curve tails:
     * d*D/4+2*K*d^2. Unit-tangent variation over length d is <=K*d.
     * Cubic endpoint/tangent perturbations are bounded by K*d^2 and
     * original tails versus their joint tangents by K*d^2/2.
     */
    d=curvature>0.?2.*tolerance/(difference*.25+sqrt(difference*difference*.0625+8.*curvature*tolerance)):4.*tolerance/difference;
    d=fmin(d,fmin(a.length,b.length)*.25);
    if(!isfinite(d)||d<1e-8)return NULL;
    error=trajectory_blend(&blend,&a,&b,d,&p->config,p->budget);
    if(error&&!strcmp(error,"cusp"))return NULL;
    if(error)return error;
    p->meta[i].trim_out=d;p->meta[i+1].trim_in=d;p->meta[i].blend=true;p->meta[i].smooth=true;
    return NULL;
}
static inline void trajectory_profile_values(double length,double vin,double vout,double limit,double acceleration,double *peak,double *ta,double *tc,double *td) {
    *peak=fmin(limit,sqrt(fmax(0.,acceleration*length+.5*(vin*vin+vout*vout))));
    *peak=fmax(*peak,fmax(vin,vout));*ta=fmax(0.,(*peak-vin)/acceleration);*td=fmax(0.,(*peak-vout)/acceleration);
    double distance=((*peak+vin)*(*ta)+(*peak+vout)*(*td))*.5;
    *tc=fmax(0.,(length-distance)/(*peak));
}
/* Returns1 READY,0 still preparing,-1 failed. A caller-supplied larger budget
 * is clamped to32 fixed-cost work items. No whole-program loop is hidden in
 * COMMIT/start. Curve integration has16 cells*4 quadrature evaluations.
 */
static inline int trajectory_prepare_step(TrajectoryState *p,unsigned budget) {
    if(p->ready)return 1;
    if(!p->preparing)return p->fault?-1:0;
    if(budget>32)budget=32;
    while(budget--) {
        unsigned i=p->prepare_index;const char *error=NULL;
        if(p->prepare_phase==0) {
            TrajectoryCurve c;error=trajectory_curve_source(&c,&p->segments[i],&p->config,p->budget,i);
            if(!error){p->meta[i].length=c.length;p->meta[i].curvature=c.curvature;p->meta[i].feed=c.limit;}
            if(++p->prepare_index==p->count){p->prepare_phase=1;p->prepare_index=0;}
        } else if(p->prepare_phase==1) {
            if(i+1<p->count)error=trajectory_junction(p,i);
            if(++p->prepare_index>=p->count-1){p->prepare_phase=2;p->prepare_index=0;}
        } else if(p->prepare_phase==2) {
            TrajectoryCurve original;error=trajectory_curve_source(&original,&p->segments[i],&p->config,p->budget,i);
            if(!error) {
                TrajectoryCurve *c=&p->pieces[p->piece_count++];*c=original;
                double first=p->meta[i].trim_in/original.length,last=1.-p->meta[i].trim_out/original.length,d[3],dd[3];
                trajectory_curve_eval(&original,first,c->start,d,dd);trajectory_curve_eval(&original,last,c->end,d,dd);
                c->length=original.length-p->meta[i].trim_in-p->meta[i].trim_out;c->angle=original.angle+original.sweep*first;c->sweep=original.sweep*(last-first);c->axial=original.axial*(last-first);
                c->stop_after=i+1==p->count||!p->meta[i].smooth;
                if(p->meta[i].blend) {
                    TrajectoryCurve next;error=trajectory_curve_source(&next,&p->segments[i+1],&p->config,p->budget,i+1);
                    if(!error) {
                        TrajectoryCurve *blend=&p->pieces[p->piece_count++];error=trajectory_blend(blend,&original,&next,p->meta[i].trim_out,&p->config,p->budget);
                        double ta[3],tb[3],pos[3],delta[3];trajectory_curve_at(&original,original.length,pos,ta);trajectory_curve_at(&next,0.,pos,tb);
                        for(unsigned k=0;k<3;k++)delta[k]=ta[k]-tb[k];
                        double dtrim=p->meta[i].trim_out;
                        blend->deviation=dtrim*trajectory_norm(delta)*.25+2.*fmax(original.curvature,next.curvature)*dtrim*dtrim;
                    }
                }
            }
            if(++p->prepare_index==p->count){p->prepare_phase=3;p->prepare_index=0;}
        } else if(p->prepare_phase==3) {
            p->node[i]=!i||i==p->piece_count||p->pieces[i-1].stop_after?0.:fmin(p->pieces[i-1].limit,p->pieces[i].limit);
            if(++p->prepare_index>p->piece_count){p->prepare_phase=4;p->prepare_index=p->piece_count;}
        } else if(p->prepare_phase==4) {
            i=--p->prepare_index;double reachable=hypot(p->node[i+1],sqrt(p->budget*p->pieces[i].length));
            p->node[i]=fmin(p->node[i],reachable);
            if(!i){p->prepare_phase=5;p->prepare_index=0;}
        } else if(p->prepare_phase==5) {
            p->node[i+1]=fmin(p->node[i+1],hypot(p->node[i],sqrt(p->budget*p->pieces[i].length)));
            if(++p->prepare_index==p->piece_count){p->prepare_phase=6;p->prepare_index=0;p->length=p->total=p->peak=p->max_feed=0.;}
        } else if(p->prepare_phase==6) {
            TrajectoryCurve *c=&p->pieces[i];c->vin=p->node[i];c->vout=p->node[i+1];c->distance=p->length;
            trajectory_profile_values(c->length,c->vin,c->vout,c->limit,p->budget*.5,&c->peak,&c->ta,&c->tc,&c->td);
            c->total=c->ta+c->tc+c->td;p->length+=c->length;p->total+=c->total;p->peak=fmax(p->peak,c->peak);p->max_feed=fmax(p->max_feed,c->limit);
            if(!isfinite(p->length)||!isfinite(p->total)||c->length<=0.||c->total<=0.)error="geometry";
            if(++p->prepare_index==p->piece_count){p->prepare_phase=7;p->prepare_index=0;}
        } else {
            /* Local speed certificates, not the program's fastest rapid:
             * traversal of piece j takes at least length[j]/limit[j]. If
             * every31 consecutive complete pieces need >10.000001ms, a
             * <=10ms step traverses first partial + at most30 full + final
             * partial pieces, hence at most32 iterations. G61 and pause can
             * only reduce work. This loop always has exactly31 summands.
             */
            if(i>=30) {
                double minimum_time=0.;
                for(unsigned j=i-30;j<=i;j++)minimum_time+=p->pieces[j].length/p->pieces[j].limit;
                if(minimum_time<=.010000001)error="segment-density";
            }
            if(++p->prepare_index==p->piece_count){p->preparing=false;p->ready=true;p->error="";}
        }
        if(error)return trajectory_fail(p,error,-1);
        if(p->ready)return 1;
    }
    return 0;
}
/* Override changes only future speed/profile data at a confirmed stop.
 * Source F, geometry/control hulls, limits, accelerations, cursor and event
 * barriers stay immutable. G0/feed0 is an independent physical rapid cap.
 * No clock/FF scaling and no implicit pause, resume or movement are involved.
 */
static inline int trajectory_override_reject(TrajectoryState *p,const char *error) {
    p->override_error=error;return -1;
}
static inline int trajectory_override(TrajectoryState *p,uint64_t id,uint64_t revision,double percent) {
    if(!id||id!=p->id||!revision||revision>TRAJECTORY_MAX_OVERRIDE_REVISION||revision<p->override_revision)return trajectory_override_reject(p,"override-id");
    if(!isfinite(percent)||percent<1.||percent>100.)return trajectory_override_reject(p,"override-range");
    if(p->fault||(!p->active&&!p->ready&&!p->override_preparing))return trajectory_override_reject(p,"override-state");
    if(revision==p->override_revision) {
        if(percent!=p->override_requested_percent)return trajectory_override_reject(p,"override-id");
        p->override_error="";return 0;
    }
    if(p->override_preparing)return trajectory_override_reject(p,"override-busy");
    if(p->boundary_ready||(p->boundary_wait&&p->boundary_hold))return trajectory_override_reject(p,"override-event-wait");
    const bool before=p->ready&&!p->ever_started&&!p->active;
    const bool paused=p->active&&p->paused&&p->requested_pause&&p->velocity==0.&&p->quiet>=5;
    if(!before&&!paused)return trajectory_override_reject(p,"override-pause-required");
    for(unsigned i=0;i<3;i++)if(p->output[i]!=0.||p->ff[i]!=0.)return trajectory_override_reject(p,"override-pause-required");
    p->override_error="";p->override_revision=revision;p->override_requested_percent=percent;
    if(percent==p->override_percent){p->override_applied_revision=revision;p->override_remaining_seconds=fmax(0.,p->total-p->elapsed);return 0;}
    p->override_before_start=before;p->override_first=before?0:p->piece_index;
    p->override_first_s=before?0.:p->piece_s;p->override_elapsed=p->elapsed;
    p->override_phase=0;p->override_index=p->override_first;p->override_sum=p->override_peak=p->override_max_feed=0.;
    p->override_preparing=true;if(before)p->ready=false;
    return 0;
}
static inline const char *trajectory_override_source(TrajectoryCurve *out,const TrajectoryState *p,unsigned index) {
    if(index>=p->count)return "override-geometry";
    TrajectorySegment source=p->segments[index];
    if(source.feed>0.&&!source.rapid) {source.feed*=p->override_requested_percent/100.;if(source.feed<=0.)return "override-range";}
    return trajectory_curve_source(out,&source,&p->config,p->budget,index);
}
/* Three fixed-cost passes: caps+nodes, backward braking, forward acceleration
 * plus timing. budget clamps per-tick work; no whole-plan loop/allocation.
 * Speeds never exceed the originally admitted100% plan, so its existing
 * density certificate remains valid. A paused first piece uses only its
 * untravelled length; past geometry/progress are not regenerated or replayed.
 */
static inline int trajectory_override_prepare_step(TrajectoryState *p,unsigned budget) {
    if(!p->override_preparing)return p->fault?-1:0;
    const bool before=p->override_before_start;
    if(p->fault||p->loading||p->preparing||p->boundary_ready||(p->boundary_wait&&p->boundary_hold)||
       (before?(p->active||p->ever_started):(!p->active||!p->paused||!p->requested_pause||p->piece_index!=p->override_first||p->piece_s!=p->override_first_s))||p->velocity!=0.)
        return trajectory_fail(p,"override-state",-1);
    for(unsigned i=0;i<3;i++)if(p->output[i]!=0.||p->ff[i]!=0.)return trajectory_fail(p,"override-state",(int)i);
    if(budget>32)budget=32;
    while(budget--) {
        unsigned i=p->override_index;
        if(p->override_phase==0) {
            TrajectoryCurve source;TrajectoryCurve *c=&p->pieces[i];
            const char *error=trajectory_override_source(&source,p,c->source_index);
            if(error)return trajectory_fail(p,error,-1);
            double limit=source.limit;const char *reason=source.limit_reason;
            if(c->kind==3) {
                if(!c->source_index)return trajectory_fail(p,"override-geometry",-1);
                error=trajectory_override_source(&source,p,c->source_index-1);
                if(error)return trajectory_fail(p,error,-1);
                limit=fmin(limit,source.limit);reason="junction";
                if(c->curvature>0.)limit=fmin(limit,sqrt(p->budget*.5/c->curvature));
                for(unsigned axis=0;axis<3;axis++)if(c->tangent_max[axis]>0.)limit=fmin(limit,p->config.max_speed[axis]/c->tangent_max[axis]);
            } else if(p->override_requested_percent<100.&&!p->segments[c->source_index].rapid&&source.requested_feed>0.&&source.limit==source.requested_feed)reason="override";
            if(!isfinite(limit)||limit<=0.)return trajectory_fail(p,"override-geometry",-1);
            c->limit=limit;c->limit_reason=reason;
            p->node[i]=i==p->override_first||p->pieces[i-1].stop_after?0.:fmin(p->pieces[i-1].limit,c->limit);
            if(++p->override_index==p->piece_count){p->node[p->piece_count]=0.;p->override_phase=1;p->override_index=p->piece_count;}
        } else if(p->override_phase==1) {
            i=--p->override_index;
            double length=p->pieces[i].length-(i==p->override_first?p->override_first_s:0.);
            if(!isfinite(length)||length<=0.)return trajectory_fail(p,"override-geometry",-1);
            p->node[i]=fmin(p->node[i],hypot(p->node[i+1],sqrt(p->budget*length)));
            if(i==p->override_first){p->override_phase=2;p->override_index=i;}
        } else if(p->override_phase==2) {
            TrajectoryCurve *c=&p->pieces[i];double length=c->length-(i==p->override_first?p->override_first_s:0.);
            p->node[i+1]=fmin(p->node[i+1],hypot(p->node[i],sqrt(p->budget*length)));
            c->vin=p->node[i];c->vout=p->node[i+1];
            trajectory_profile_values(length,c->vin,c->vout,c->limit,p->budget*.5,&c->peak,&c->ta,&c->tc,&c->td);
            c->total=c->ta+c->tc+c->td;p->override_sum+=c->total;
            p->override_peak=fmax(p->override_peak,c->peak);p->override_max_feed=fmax(p->override_max_feed,c->limit);
            if(!isfinite(p->override_sum)||c->total<=0.)return trajectory_fail(p,"override-geometry",-1);
            if(++p->override_index==p->piece_count)p->override_phase=3;
        } else {
            if(!before&&p->quiet<5)return 0;
            if(!isfinite(p->override_elapsed+p->override_sum))return trajectory_fail(p,"override-geometry",-1);
            p->override_remaining_seconds=p->override_sum;p->total=p->override_elapsed+p->override_sum;
            p->peak=p->override_peak;p->max_feed=p->override_max_feed;p->profile_valid=false;
            p->override_percent=p->override_requested_percent;p->override_applied_revision=p->override_revision;
            p->override_preparing=false;p->override_error="";if(before)p->ready=true;
            return 1;
        }
    }
    return 0;
}
static inline bool trajectory_profile(TrajectoryState *p) {
    const TrajectoryCurve *c=&p->pieces[p->piece_index];double length=c->length-p->piece_s,a=p->budget*.5;
    p->profile_origin=p->piece_s;p->profile_time=0.;p->profile_vin=p->velocity;
    p->profile_vout=fmin(p->node[p->piece_index+1],hypot(p->velocity,sqrt(2.*a*length)));
    if(p->velocity>c->limit+1e-7||p->velocity*p->velocity>p->profile_vout*p->profile_vout+2.*a*length+1e-7)return false;
    trajectory_profile_values(length,p->profile_vin,p->profile_vout,c->limit,a,&p->profile_peak,&p->profile_ta,&p->profile_tc,&p->profile_td);
    p->profile_total=p->profile_ta+p->profile_tc+p->profile_td;p->profile_valid=true;return isfinite(p->profile_total)&&p->profile_total>0.;
}
static inline int trajectory_start(TrajectoryState *p,uint64_t id,const double actual[3]) {
    if(id==p->id && p->active)return 0;
    if(id==p->id && p->finished)return 0;
    if(!p->ready||p->ever_started||id!=p->id)return trajectory_fail(p,"motion-invalid",-1);
    for(unsigned i=0;i<3;i++)if(!isfinite(actual[i])||fabs(actual[i]-p->pieces[0].start[i])>
       (p->config.min[i]==p->config.max[i]?p->config.position_epsilon[i]:.01) ||
       (p->config.position_epsilon[i]>0.&&(actual[i]<p->config.min[i]-p->config.position_epsilon[i]||
        actual[i]>p->config.max[i]+p->config.position_epsilon[i])))return trajectory_fail(p,"start-mismatch",(int)i);
    p->ready=false;p->active=true;p->ever_started=true;p->error="";p->piece_index=p->segment_index=0;p->source_line=p->pieces[0].source_line;
    p->piece_s=p->progress=p->elapsed=p->velocity=0.;p->profile_valid=p->previous_valid=p->boundary_wait=false;
    p->boundary_hold=p->boundary_ready=false;
    for(unsigned i=0;i<3;i++){p->actual[i]=actual[i];p->target[i]=p->pieces[0].start[i];p->output[i]=p->ff[i]=p->correction[i]=0.;}
    return 0;
}
static inline void trajectory_request_pause(TrajectoryState *p,bool paused) {
    if(p->override_preparing&&!paused)return;
    if(p->requested_pause!=paused){p->requested_pause=paused;p->profile_valid=false;p->quiet=0;if(!paused)p->paused=false;}
}
static inline bool trajectory_next(TrajectoryState *p) {
    const TrajectoryCurve *c=&p->pieces[p->piece_index];
    if(c->stop_after){if(p->velocity>1e-6)return false;p->velocity=0.;p->boundary_wait=true;return true;}
    if(++p->piece_index>=p->piece_count)return false;
    p->piece_s=0.;p->profile_valid=false;return true;
}
static inline bool trajectory_advance(TrajectoryState *p,double dt) {
    for(unsigned transitions=0;dt>1e-14;transitions++) {
        if(p->boundary_wait||p->paused)return true;
        if(transitions>=32)return false;
        TrajectoryCurve *c=&p->pieces[p->piece_index];
        if(p->requested_pause) {
            double a=p->budget*.5,v=p->velocity,t=fmin(dt,v/a),travel=v*t-.5*a*t*t,remaining=c->length-p->piece_s;
            if(travel<remaining-1e-12){p->piece_s+=travel;p->velocity=fmax(0.,v-a*t);return true;}
            double end=sqrt(fmax(0.,v*v-2.*a*remaining)),used=v+end>0.?2.*remaining/(v+end):0.;
            p->piece_s=c->length;p->velocity=end;dt=fmax(0.,dt-used);if(!trajectory_next(p))return false;
        } else {
            if(!p->profile_valid&&!trajectory_profile(p))return false;
            double take=fmin(dt,p->profile_total-p->profile_time);p->profile_time+=take;dt-=take;
            double t=p->profile_time,a=p->budget*.5,distance;
            if(t<p->profile_ta){p->velocity=p->profile_vin+a*t;distance=p->profile_vin*t+.5*a*t*t;}
            else if(t<p->profile_ta+p->profile_tc){p->velocity=p->profile_peak;distance=.5*(p->profile_vin+p->profile_peak)*p->profile_ta+p->profile_peak*(t-p->profile_ta);}
            else{double left=fmax(0.,p->profile_total-t);p->velocity=p->profile_vout+a*left;distance=c->length-p->profile_origin-p->profile_vout*left-.5*a*left*left;}
            p->piece_s=fmin(c->length,p->profile_origin+distance);
            if(t>=p->profile_total-1e-12){p->piece_s=c->length;p->velocity=p->profile_vout;if(!trajectory_next(p))return false;}
        }
    }
    return true;
}
static inline double trajectory_boundary_speed(double distance,double acceleration,double horizon) {
    return work_limits_boundary_speed(distance,acceleration,horizon);
}
/* Convex intersection: velocity/boundary box AND a Euclidean A*dt ball
 * around the previous emitted output. Box projection is the nearest point
 * to that previous output; if even it is outside the ball the constraints
 * are incompatible and must fault, never silently violate an output cap.
 */
static inline bool trajectory_project_output(const TrajectoryConfig *config,double budget,const double actual[3],
                                             const double desired[3],double dt,double output[3]) {
    double low[3],high[3],a=budget/sqrt(3.);
    for(unsigned i=0;i<3;i++) {
        /* Explicit conservative software horizon, not a hardware timing
         * guarantee. The hard measured-position guard remains external.
         */
        low[i]=-fmin(config->max_speed[i],trajectory_boundary_speed(actual[i]-config->min[i],a,.010+dt));
        high[i]=fmin(config->max_speed[i],trajectory_boundary_speed(config->max[i]-actual[i],a,.010+dt));
    }
    if(config->z_guard&&(actual[0]<config->min[0]-config->position_epsilon[0]||
       actual[0]>config->max[0]+config->position_epsilon[0]||
       actual[1]<config->min[1]-config->position_epsilon[1]||
       actual[1]>config->max[1]+config->position_epsilon[1]))low[2]=0.;
    return work_limits_project(3,output,desired,low,high,budget*dt,output);
}
static inline bool trajectory_output(TrajectoryState *p,const double desired[3],double dt) {
    return trajectory_project_output(&p->config,p->budget,p->actual,desired,dt,p->output);
}
static inline int trajectory_step(TrajectoryState *p,const double actual[3],double dt,bool ready) {
    if(!p->active)return p->fault?-1:0;
    if(!isfinite(dt)||dt<=0.||dt>.0100000001)return trajectory_fail(p,"cycle-gap",-1);
    for(unsigned i=0;i<3;i++) {
        if(!isfinite(actual[i]))return trajectory_fail(p,"motion-invalid",(int)i);
        if(p->config.position_epsilon[i]>0.&&(actual[i]<p->config.min[i]-p->config.position_epsilon[i]||
           actual[i]>p->config.max[i]+p->config.position_epsilon[i]))return trajectory_fail(p,"soft-limit",(int)i);
    }
    if(!ready){if(p->elapsed>0.)return trajectory_fail(p,"drive",-1);return 0;}
    /* Active-time telemetry includes braking/settling into a pause. Only
     * confirmed pause freezes it; the independent motion profile is unchanged.
     */
    if(!p->paused)p->elapsed+=dt;
    if(!trajectory_advance(p,dt))return trajectory_fail(p,"motion-invalid",-1);
    const TrajectoryCurve *c=&p->pieces[p->piece_index];double tangent[3];
    if(trajectory_curve_at(c,p->piece_s,p->target,tangent))return trajectory_fail(p,"motion-invalid",-1);
    p->segment_index=c->source_index;p->source_line=c->source_line;p->progress=c->distance+p->piece_s;
    p->requested_feed=c->requested_feed;p->effective_feed_cap=c->limit;p->limit_reason=c->limit_reason;
    bool stopped=p->velocity==0.,settled=stopped;double desired[3];
    for(unsigned i=0;i<3;i++) {
        p->actual[i]=actual[i];p->following[i]=p->target[i]-actual[i];
        if(fabs(p->following[i])>p->config.max_error[i])return trajectory_fail(p,"following-error",(int)i);
        double tolerance=p->config.min[i]==p->config.max[i]?fmin(p->config.tolerance[i],p->config.position_epsilon[i]):p->config.tolerance[i];
        double deadband=stopped?tolerance:p->config.tracking_tolerance[i];
        double correction=fabs(p->following[i])<=deadband?0.:p->config.kv[i]*p->following[i];
        p->ff[i]=tangent[i]*p->velocity;
        /* Dynamic P headroom permits full FF caps. The target and old output
         * lie inside the velocity box. One common vector interpolation keeps
         * that box invariant and gives ||delta(output)|| <= budget*dt.
         */
        desired[i]=fmax(-p->config.max_speed[i],fmin(p->config.max_speed[i],p->ff[i]+correction));
        settled=settled&&fabs(p->following[i])<=tolerance&&p->previous_valid&&actual[i]==p->previous_actual[i];
    }
    if(!trajectory_output(p,desired,dt))return trajectory_fail(p,"soft-limit",-1);
    for(unsigned i=0;i<3;i++) {
        p->correction[i]=p->output[i]-p->ff[i];
        if(!isfinite(p->output[i])||fabs(p->output[i])>p->config.max_speed[i]+1e-8)return trajectory_fail(p,"speed-limit",(int)i);
        settled=settled&&fabs(p->output[i])<=1e-9;p->previous_actual[i]=actual[i];
    }
    double following=trajectory_norm(p->following),along=trajectory_dot(p->following,tangent),normal[3];
    for(unsigned i=0;i<3;i++)normal[i]=p->following[i]-along*tangent[i];
    double contour=trajectory_norm(normal),correction=trajectory_norm(p->correction),end[3],close[3];
    for(unsigned i=0;i<3;i++){end[i]=actual[i]-p->pieces[p->piece_count-1].end[i];close[i]=actual[i]-p->pieces[0].start[i];}
    p->endpoint_error=trajectory_norm(end);p->closure=trajectory_norm(close);
    bool cruise=p->profile_valid&&!p->requested_pause&&p->profile_tc>0.&&p->profile_time>=p->profile_ta&&p->profile_time<p->profile_ta+p->profile_tc;
    if(!isfinite(following)||!isfinite(contour)||!isfinite(correction))p->quality_invalid++;
    else for(unsigned group=0;group<3;group++) {
        if((group==1&&stopped)||(group==2&&!cruise))continue;
        TrajectoryQuality *q=&p->quality[group];q->samples++;trajectory_metric_add(&q->following,following);trajectory_metric_add(&q->contour,contour);q->correction_max=fmax(q->correction_max,correction);
    }
    p->previous_valid=true;p->quiet=settled?p->quiet+1:0;
    if(p->quiet>=5) {
        if(p->boundary_wait) {
            if(p->boundary_hold){p->boundary_ready=true;p->quiet=5;}
            else if(p->piece_index+1==p->piece_count){p->active=false;p->finished=true;p->boundary_ready=false;p->error="";}
            else {p->piece_index++;p->piece_s=0.;p->profile_valid=p->boundary_wait=p->boundary_ready=false;p->quiet=0;}
        } else if(p->requested_pause)p->paused=true;
    }
    return 0;
}

#endif
