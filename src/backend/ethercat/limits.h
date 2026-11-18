/* Portable POS constraints. Planned geometry uses the exact box; epsilon is
 * exclusively an actual-position/count-resolution allowance, supplied by the
 * caller as no more than two counter counts. Machine hard bounds stay separate.
 */
#ifndef PIPNC_ETHERCAT_LIMITS_H
#define PIPNC_ETHERCAT_LIMITS_H
#include <stdbool.h>
#include <math.h>
typedef struct {double min[3],max[3],epsilon[3];bool z_guard;} WorkLimits;
static inline bool work_limits_valid(const WorkLimits *l,const double hard_min[3],const double hard_max[3]) {
    if(!l||!hard_min||!hard_max)return false;
    for(unsigned i=0;i<3;i++)if(!isfinite(l->min[i])||!isfinite(l->max[i])||!isfinite(l->epsilon[i])||
       !isfinite(hard_min[i])||!isfinite(hard_max[i])||hard_min[i]>=hard_max[i]||l->min[i]>l->max[i]||
       l->epsilon[i]<0.||l->min[i]<hard_min[i]||l->max[i]>hard_max[i])return false;
    return true;
}
static inline bool work_limits_inside_axis(const WorkLimits *l,unsigned axis,double actual) {
    return l&&axis<3&&isfinite(actual)&&actual>=l->min[axis]-l->epsilon[axis]&&actual<=l->max[axis]+l->epsilon[axis];
}
static inline bool work_limits_inside(const WorkLimits *l,const double actual[3]) {
    return actual&&work_limits_inside_axis(l,0,actual[0])&&work_limits_inside_axis(l,1,actual[1])&&work_limits_inside_axis(l,2,actual[2]);
}
static inline bool work_limits_zguard_blocked(const WorkLimits *l,const double actual[3]) {
    return l&&l->z_guard&&(!actual||!work_limits_inside_axis(l,0,actual[0])||!work_limits_inside_axis(l,1,actual[1]));
}
/* Outside-set recovery may approach or enter the box, never move farther out
 * or cross the far face. No actual/reference coordinate is rebased or snapped.
 */
static inline bool work_limits_target_allowed(double min,double max,double actual,double target) {
    return isfinite(actual)&&isfinite(target)&&target>=(actual<min?actual:min)&&target<=(actual>max?actual:max);
}
/* Normalize only arithmetic at an existing face, never enlarge that face.
 * Subtracting a machine-frame origin and adding a relative displacement can
 * differ by an ULP. Comparing the original displacement with face-actual
 * avoids losing its exact-boundary intent through another end addition.
 */
static inline bool work_limits_four_ulps(double value,double face) {
    if(!isfinite(value)||!isfinite(face))return false;
    for(unsigned i=0;i<=4;i++){
        if(value==face)return true;
        if(i<4)value=nextafter(value,face);
    }
    return false;
}
static inline double work_limits_relative_target(double actual,double displacement,double min,double max) {
    const double low=min-actual,high=max-actual;
    if(displacement==low)return min;
    if(displacement==high)return max;
    if(displacement<low&&work_limits_four_ulps(displacement,low))return min;
    if(displacement>high&&work_limits_four_ulps(displacement,high))return max;
    double target=actual+displacement;
    if(target<min&&work_limits_four_ulps(target,min))return min;
    if(target>max&&work_limits_four_ulps(target,max))return max;
    return target;
}
static inline double work_limits_boundary_speed(double distance,double deceleration,double horizon) {
    if(distance<=0.)return 0.;
    const double ad=deceleration*horizon;
    return 2.*deceleration*distance/(sqrt(ad*ad+2.*deceleration*distance)+ad);
}
static inline double work_limits_velocity(double velocity,double actual,double min,double max,double deceleration,double horizon,bool block_negative) {
    if(velocity==0.)return 0.;
    if(block_negative&&velocity<0.)return 0.;
    double distance=velocity>0.?max-actual:actual-min;
    return copysign(fmin(fabs(velocity),work_limits_boundary_speed(distance,deceleration,horizon)),velocity);
}
/* Closest-point box projection plus a shared Euclidean A*dt ball. An empty
 * intersection is a fault; the caller must never relax either constraint.
 * At most three dimensions, fixed stack storage, and safe in-place output.
 */
static inline bool work_limits_project(unsigned n,const double before[],const double desired[],
                                       const double low[],const double high[],double radius,double output[]) {
    if(n<1||n>3||!isfinite(radius)||radius<0.)return false;
    double base[3],u[3],w[3],uu=0.,ww=0.,uw=0.;
    for(unsigned i=0;i<n;i++) {
        if(!isfinite(before[i])||!isfinite(desired[i])||!isfinite(low[i])||!isfinite(high[i])||low[i]>high[i])return false;
        base[i]=fmax(low[i],fmin(high[i],before[i]));
        u[i]=base[i]-before[i];w[i]=fmax(low[i],fmin(high[i],desired[i]))-base[i];
        uu+=u[i]*u[i];ww+=w[i]*w[i];uw+=u[i]*w[i];
    }
    if(!isfinite(uu)||!isfinite(ww)||!isfinite(uw)||uu>radius*radius+1e-12)return false;
    double fraction=ww>0.?fmin(1.,fmax(0.,(-uw+sqrt(fmax(0.,uw*uw-ww*(uu-radius*radius))))/ww)):0.;
    for(unsigned i=0;i<n;i++)output[i]=base[i]+fraction*w[i];
    return true;
}
#endif
