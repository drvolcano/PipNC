/* Hardware-free POS boxes, recovery, Fangpunkt, final P/output and Z guard.
 * Two counts = 0.0015625mm at 200*64/10 counts/mm. The exact 20.12345mm
 * bound is retained even though it is not representable by that counter.
 */
#include "../../src/backend/ethercat/limits.h"
#include "../../src/backend/ethercat/motion.h"
#include "../../src/backend/ethercat/path.h"
#include "../../src/backend/ethercat/trajectory.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned long checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"limits FAIL line%d: %s\n",__LINE__,#x);exit(1);}}while(0)
static const double count_mm=1./1280.,epsilon=2./1280.,point=20.12345;
typedef struct {double physical[3],actual[3],queue[4][3];int64_t count[3];uint16_t raw[3];unsigned cycle;} Plant;
static void plant_init(Plant *p,const double actual[3]) {
    memset(p,0,sizeof(*p));
    for(unsigned i=0;i<3;i++) {p->count[i]=llround(actual[i]*1280.);p->raw[i]=(uint16_t)p->count[i];p->physical[i]=p->actual[i]=p->count[i]/1280.;}
}
static void plant_step(Plant *p,const double output[3]) {
    for(unsigned i=0;i<3;i++) {
        unsigned slot=p->cycle%4;p->physical[i]+=p->queue[slot][i]*.001;
        p->queue[slot][i]=round(output[i]*327.67)/327.67;
        uint16_t raw=(uint16_t)(int64_t)llround(p->physical[i]*1280.);
        int32_t delta=(int32_t)(uint16_t)(raw-p->raw[i]);if(delta>=32768)delta-=65536;
        p->count[i]+=delta;p->raw[i]=raw;p->actual[i]=p->count[i]/1280.;
    }
    p->cycle++;
}
static MotionConfig motion_config(void) {
    return (MotionConfig){.max_speed=100.,.acceleration=100.,.deceleration=20.,.kv=5.,.max_error=2.,.tolerance=.01,
        .limits_enabled=true,.min_mm=0.,.max_mm=400.,.limit_epsilon=1./1280.,
        .work_limits_enabled=true,.work_min_mm=20.,.work_max_mm=340.,.work_epsilon=2./1280.};
}
static void helpers(void) {
    double hard_min[3]={0,0,0},hard_max[3]={400,650,125};
    WorkLimits w={.min={point,20,0},.max={point,300,125},.epsilon={2./1280.,2./1280.,2./1280.},.z_guard=true};
    CHECK(work_limits_valid(&w,hard_min,hard_max));double actual[3]={point,20,125};
    CHECK(work_limits_inside(&w,actual));actual[0]=point+epsilon;CHECK(work_limits_inside(&w,actual));
    actual[0]=point+3.*count_mm;CHECK(!work_limits_inside(&w,actual)&&work_limits_zguard_blocked(&w,actual));
    w.z_guard=false;CHECK(!work_limits_zguard_blocked(&w,actual));w.min[0]=point+.1;CHECK(!work_limits_valid(&w,hard_min,hard_max));
    w.min[0]=-1.;CHECK(!work_limits_valid(&w,hard_min,hard_max));w.min[0]=point;w.epsilon[0]=NAN;CHECK(!work_limits_valid(&w,hard_min,hard_max));
    CHECK(work_limits_target_allowed(20,30,10,15));CHECK(work_limits_target_allowed(20,30,10,30));
    CHECK(!work_limits_target_allowed(20,30,10,9));CHECK(!work_limits_target_allowed(20,30,10,31));
    CHECK(work_limits_target_allowed(20,30,40,35));CHECK(!work_limits_target_allowed(20,30,40,41));
    double before[3]={0},desired[3]={100,-100,30},lo[3]={-1,-2,0},hi[3]={2,1,3},out[3];
    CHECK(work_limits_project(3,before,desired,lo,hi,.1,out));CHECK(trajectory_norm(out)<=.1+1e-12);
    for(unsigned i=0;i<3;i++)CHECK(out[i]>=lo[i]&&out[i]<=hi[i]);
    before[0]=10;CHECK(!work_limits_project(3,before,desired,lo,hi,.1,out));
}
static void velocity_boundary(int sign,double decel,bool outside) {
    MotionConfig c=motion_config();c.deceleration=decel;
    double start[3]={sign>0.?(outside?5.:25.):(outside?360.:335.),0,0};Plant plant;plant_init(&plant,start);
    MotionAxis m;motion_init(&m,c);CHECK(!motion_velocity(&m,1,sign*100.,plant.actual[0],100.,decel));
    bool limited=false;double previous=0.,peak=0.;
    for(unsigned n=0;n<18000;n++) {
        double actual=plant.actual[0];MotionAxis old=m;motion_step(&m,actual,.001,true);
        if(m.fault)fprintf(stderr,"motion sign%d D%.1f outside%d cycle%u actual%.9f target%.9f out%.9f kind%d oldout%.9f oldramp%.9f oldtarget%.9f olderror%.9f allowed%.9f\n",sign,decel,outside,n,actual,m.target_mm,m.output_velocity,m.fault_kind,old.output_velocity,old.ramp_velocity,old.target_mm,old.error_mm,work_limits_velocity(old.output_velocity,actual,c.work_min_mm,c.work_max_mm,decel,.011,false));
        CHECK(!m.fault&&m.enabled);limited|=m.work_limited;peak=fmax(peak,fabs(m.output_velocity));
        CHECK(sign*m.output_velocity>=-1e-12);CHECK(fabs(m.output_velocity-previous)<=fmax(100.,decel)*.001+1e-9);previous=m.output_velocity;
        if(outside)CHECK(sign>0.?actual>=start[0]-count_mm:actual<=start[0]+count_mm);
        CHECK(sign>0.?actual<=c.work_max_mm+epsilon:actual>=c.work_min_mm-epsilon);
        double output[3]={m.output_velocity,0,0};plant_step(&plant,output);
    }
    CHECK(limited&&peak>10.);CHECK(fabs(plant.actual[0]-(sign>0.?c.work_max_mm:c.work_min_mm))<=epsilon);
    if(decel>=100.)CHECK(peak>99.99); /* Full hardware V remains reachable. */
    CHECK(!motion_velocity(&m,1,0.,plant.actual[0],100.,decel));
    for(unsigned n=0;n<100;n++){motion_step(&m,plant.actual[0],.001,true);double out[3]={m.output_velocity,0,0};plant_step(&plant,out);}
    CHECK(m.finished&&!m.fault);
    CHECK(!motion_velocity(&m,2,-sign*10.,plant.actual[0],100.,decel));
    for(unsigned n=0;n<100;n++){motion_step(&m,plant.actual[0],.001,true);double out[3]={m.output_velocity,0,0};plant_step(&plant,out);}
    CHECK(!m.fault&&-sign*m.output_velocity>0.); /* Reverse away remains available. */
}
static void finite_recovery_and_point(int sign,bool partial) {
    MotionConfig c=motion_config();c.work_min_mm=c.work_max_mm=point;
    double start[3]={point+sign*10.,0,0};Plant plant;plant_init(&plant,start);
    double goal=partial?point+sign*5.:point,distance=goal-plant.actual[0];MotionAxis m;motion_init(&m,c);
    CHECK(!motion_relative(&m,1,distance,30.,plant.actual[0],100.,100.));
    double anchor=m.target_mm;CHECK(anchor==plant.actual[0]); /* No outside-set reference snap. */
    for(unsigned n=0;n<30000&&!m.finished;n++) {
        if(!(n%20))CHECK(!motion_relative(&m,1,distance,30.,plant.actual[0],100.,100.));
        motion_step(&m,plant.actual[0],.001,true);
        if(m.fault)fprintf(stderr,"relative sign%d partial%d cycle%u actual%.9f target%.9f error%.9f\n",sign,partial,n,plant.actual[0],m.target_mm,m.error_mm);
        CHECK(!m.fault);CHECK(sign*m.output_velocity<=1e-10);
        double output[3]={m.output_velocity,0,0};plant_step(&plant,output);
    }
    if(!m.finished||fabs(plant.actual[0]-goal)>epsilon)fprintf(stderr,"finite done sign%d partial%d actual%.12f goal%.12f target%.12f ramp%.12f out%.12f error%.12f finished%d\n",sign,partial,plant.actual[0],goal,m.target_mm,m.ramp_velocity,m.output_velocity,m.error_mm,m.finished);
    CHECK(m.finished&&m.final_mm==goal&&fabs(plant.actual[0]-goal)<=epsilon);
    CHECK(m.config.work_min_mm==point&&m.config.work_max_mm==point);
    MotionAxis bad;motion_init(&bad,c);CHECK(motion_relative(&bad,1,sign,10.,start[0],100.,100.)<0);
}
static void z_and_existing_guards(void) {
    MotionConfig c=motion_config();c.block_negative=true;MotionAxis m;motion_init(&m,c);
    CHECK(!motion_velocity(&m,1,-5.,100.,100.,100.));motion_step(&m,100.,.001,true);
    CHECK(!m.fault&&m.output_velocity==0.&&m.work_limited);
    CHECK(!motion_velocity(&m,1,5.,100.,100.,100.));motion_step(&m,100.,.001,true);CHECK(m.output_velocity>0.);
    motion_step(&m,-1.,.001,true);CHECK(m.fault); /* Hard actual guard remains. */
    motion_init(&m,c);CHECK(!motion_velocity(&m,1,5.,100.,100.,100.));motion_step(&m,100.,.011,true);CHECK(m.fault_kind==MOTION_FAULT_CYCLE);
    motion_init(&m,c);CHECK(!motion_velocity(&m,1,5.,100.,100.,100.));motion_step(&m,100.,.001,false);CHECK(m.output_velocity==0.);
    motion_step(&m,97.,.001,true);CHECK(m.fault_kind==MOTION_FAULT_FOLLOWING);
    motion_stop(&m,100.);CHECK(!m.enabled&&m.output_velocity==0.);
    c.work_max_mm=c.max_mm;motion_init(&m,c);CHECK(!motion_velocity(&m,1,5.,399.,100.,100.));
    motion_step(&m,c.max_mm+1.5*count_mm,.001,true);CHECK(m.fault); /* Work epsilon cannot widen hard bounds. */
    c=motion_config();motion_init(&m,c);CHECK(!motion_velocity(&m,1,-10.,5.,100.,100.));
    for(unsigned n=0;n<100;n++)motion_step(&m,5.,.001,true);
    CHECK(!m.fault&&m.output_velocity==0.&&m.target_mm==5.&&m.work_limited);
}
static PathConfig path_config(void) {
    return (PathConfig){.min={point,20},.max={point,40},.max_speed={100,100},.kv={10,10},.max_error={2,2},
      .tolerance={.002,.002},.tracking_tolerance={.001,.001},.acceleration={250,250},.deceleration={250,250},.position_epsilon={2./1280.,2./1280.}};
}
static void path_point(void) {
    PathConfig c=path_config();PathSpec s={.id=1,.kind=1,.sx=point,.sy=20,.ex=point,.ey=40,.feed=10,.accel=100,.decel=100};
    PathState p={0};double start[3]={point,20,0};Plant plant;plant_init(&plant,start);
    CHECK(!path_validate(&s,&c));CHECK(!path_start(&p,s,c,plant.actual));
    for(unsigned n=0;n<20000&&p.active;n++) {
        CHECK(!path_step(&p,plant.actual,.001,true));CHECK(p.target[0]==point&&p.output[0]==0.);
        CHECK(plant.actual[1]>=20-epsilon&&plant.actual[1]<=40+epsilon);
        double output[3]={p.output[0],p.output[1],0};plant_step(&plant,output);
    }
    CHECK(p.finished&&fabs(plant.actual[1]-40)<=epsilon&&fabs(plant.actual[0]-point)<=epsilon);
    s.id++;s.ex+=1e-10;CHECK(path_validate(&s,&c)&&!strcmp(path_validate(&s,&c),"soft-limit"));
    s.ex=point;s.sx=point+count_mm;CHECK(path_validate(&s,&c)); /* Feedback epsilon never expands geometry. */
    s.sx=point;double bad[2]={point+3.*count_mm,20};s.id++;CHECK(path_start(&p,s,c,bad)<0);
}
static TrajectoryState trajectory;
static uint64_t id=1;
static TrajectoryConfig trajectory_config(void) {
    TrajectoryConfig c={0};for(unsigned i=0;i<3;i++){c.min[i]=0;c.max[i]=i==2?125:400;c.max_speed[i]=i==2?30:100;
        c.kv[i]=i==2?5:10;c.max_error[i]=2;c.tracking_tolerance[i]=.001;c.tolerance[i]=i==2?.01:.002;
        c.acceleration[i]=c.deceleration[i]=i==2?125:250;c.position_epsilon[i]=epsilon;}
    return c;
}
static void trajectory_plane(unsigned plane,bool line) {
    TrajectoryConfig c=trajectory_config();unsigned axes[3];trajectory_axes((int)plane,axes);
    c.min[axes[2]]=c.max[axes[2]]=point;c.min[axes[0]]=20;c.max[axes[0]]=40;c.min[axes[1]]=55;c.max[axes[1]]=75;
    TrajectorySegment s={.kind=line?1:2,.plane=(int)plane,.source_line=9,.feed=20};
    s.start[axes[0]]=40;s.start[axes[1]]=65;s.start[axes[2]]=point;memcpy(s.end,s.start,sizeof(s.end));
    if(line){s.end[axes[0]]=20;s.end[axes[1]]=70;}else{s.center[axes[0]]=30;s.center[axes[1]]=65;s.sweep=2.*TRAJECTORY_PI;}
    trajectory_abort(&trajectory,"new");CHECK(!trajectory_begin(&trajectory,id++,1,c,100,100));CHECK(!trajectory_append(&trajectory,trajectory.id,0,s));CHECK(!trajectory_commit(&trajectory,trajectory.id));
    unsigned calls=0;while(trajectory.preparing){CHECK(++calls<50);CHECK(trajectory_prepare_step(&trajectory,1)>=0);}CHECK(trajectory.ready);
    Plant plant;plant_init(&plant,s.start);CHECK(!trajectory_start(&trajectory,trajectory.id,plant.actual));double previous[3]={0};
    for(unsigned n=0;n<30000&&trajectory.active;n++) {
        if(trajectory_step(&trajectory,plant.actual,.001,true)<0)fprintf(stderr,"trajectory plane%u line%d cycle%u error%s actual%.9f %.9f %.9f\n",plane,line,n,trajectory.error,plant.actual[0],plant.actual[1],plant.actual[2]);
        CHECK(!trajectory.fault);double delta[3];
        for(unsigned i=0;i<3;i++){CHECK(plant.actual[i]>=c.min[i]-epsilon&&plant.actual[i]<=c.max[i]+epsilon);delta[i]=trajectory.output[i]-previous[i];previous[i]=trajectory.output[i];}
        CHECK(trajectory_norm(delta)<=.1+1e-8);CHECK(trajectory.output[axes[2]]==0.);
        plant_step(&plant,trajectory.output);
    }
    CHECK(trajectory.finished&&trajectory.config.min[axes[2]]==point&&trajectory.config.max[axes[2]]==point);
    for(unsigned i=0;i<3;i++)CHECK(fabs(plant.actual[i]-s.end[i])<=(c.min[i]==c.max[i]?epsilon:c.tolerance[i]));
    TrajectoryCurve curve;s.end[axes[2]]+=1e-10;CHECK(trajectory_curve_source(&curve,&s,&c,100,0)!=NULL);
    s.end[axes[2]]=point;double bad[3];memcpy(bad,s.start,sizeof(bad));bad[axes[2]]+=3.*count_mm;
    trajectory_abort(&trajectory,"new");CHECK(!trajectory_begin(&trajectory,id++,1,c,100,100));CHECK(!trajectory_append(&trajectory,trajectory.id,0,s));CHECK(!trajectory_commit(&trajectory,trajectory.id));while(trajectory.preparing)CHECK(trajectory_prepare_step(&trajectory,1)>=0);CHECK(trajectory_start(&trajectory,trajectory.id,bad)<0);
}
static void trajectory_zguard(void) {
    TrajectoryState *p=&trajectory;trajectory_abort(p,"ztest");p->config=trajectory_config();p->config.z_guard=true;p->budget=100.;
    p->config.min[0]=20;p->config.max[0]=40;p->actual[0]=10;p->actual[1]=20;p->actual[2]=60;
    for(unsigned i=0;i<3;i++)p->output[i]=0.;
    double desired[3]={0,0,-10};
    CHECK(trajectory_output(p,desired,.001)&&p->output[2]==0.);desired[2]=10;CHECK(trajectory_output(p,desired,.001)&&p->output[2]>0.);
}
static void normal_start_tolerance(void) {
    PathConfig p=path_config();p.min[0]=0.;p.max[0]=400.;
    PathSpec line={.id=1,.kind=1,.sx=400,.sy=20,.ex=390,.ey=30,.feed=5,.accel=100,.decel=100};
    double actual[3]={400.-3.*count_mm,20,125.-3.*count_mm};PathState path={0};
    CHECK(!path_start(&path,line,p,actual)); /* Inside box: retain the established .01 source match. */
    TrajectoryConfig c=trajectory_config();double begin[3]={400,20,125},end[3]={390,30,100};
    TrajectorySegment s={.kind=1,.plane=17,.feed=20};memcpy(s.start,begin,sizeof(begin));memcpy(s.end,end,sizeof(end));
    trajectory_abort(&trajectory,"new");CHECK(!trajectory_begin(&trajectory,id++,1,c,100,100));CHECK(!trajectory_append(&trajectory,trajectory.id,0,s));CHECK(!trajectory_commit(&trajectory,trajectory.id));
    while(trajectory.preparing)CHECK(trajectory_prepare_step(&trajectory,1)>=0);
    CHECK(!trajectory_start(&trajectory,trajectory.id,actual));
}
static void relative_roundoff(void) {
    double face=point,above=face,below=face;
    for(unsigned i=0;i<4;i++){above=nextafter(above,INFINITY);below=nextafter(below,-INFINITY);}
    CHECK(work_limits_four_ulps(above,face)&&work_limits_four_ulps(below,face));
    CHECK(!work_limits_four_ulps(nextafter(above,INFINITY),face));
    CHECK(!work_limits_four_ulps(nextafter(below,-INFINITY),face));
    CHECK(work_limits_relative_target(0,above,face,face)==face);
    CHECK(work_limits_relative_target(0,below,face,face)==face);
    CHECK(work_limits_relative_target(0,nextafter(above,INFINITY),face,face)>face);
    CHECK(work_limits_relative_target(0,face+1e-10,face,face)>face);
    CHECK(work_limits_relative_target(0,face-1e-10,face,face)<face);
    const double actual=-81.325,origin=-478.125,target=124.999;
    const double machine=actual-origin,displacement=target-machine,bound=origin+target;
    CHECK(actual+displacement<bound); /* Reproduced even with exact17g I/O. */
    MotionConfig c=motion_config();c.min_mm=origin;c.max_mm=origin+400;
    c.work_min_mm=c.work_max_mm=bound;
    MotionAxis m;motion_init(&m,c);
    CHECK(!motion_relative(&m,1,displacement,2,actual,100,100));
    CHECK(m.final_mm==bound&&m.move_distance==displacement);
    CHECK(!motion_relative(&m,1,displacement,2,actual-.001,100,100));
    CHECK(m.final_mm==bound&&m.move_distance==displacement); /* Renewal never recalculates a goal. */
    c=motion_config();c.work_min_mm=c.work_max_mm=face;motion_init(&m,c);
    CHECK(motion_relative(&m,2,face+1e-10,2,0,100,100)<0);
}
static void machine_raw_roundtrip(void) {
    const double homes[]={400,0,125},targets[]={0,.001,20.12345,100,124.999,125,399.999,400};
    const int64_t homes_raw[]={-100000,-32767,-12800,-1,0,1,12799,32767,100000};
    for(unsigned h=0;h<3;h++)for(unsigned j=0;j<9;j++){
        const double origin=(double)homes_raw[j]*10./(200.*64.)-homes[h];
        for(int offset=-4096;offset<=4096;offset+=7){
            const double actual=(double)(homes_raw[j]+offset)*10./(200.*64.),machine=actual-origin;
            if(machine<0||machine>400)continue;
            char wire[64];snprintf(wire,sizeof(wire),"%.17g",machine);double shown=strtod(wire,NULL);CHECK(shown==machine);
            for(unsigned t=0;t<8;t++){
                const double distance=targets[t]-shown,point_raw=origin+targets[t];
                if(fabs(distance)<.001)continue;
                double computed=shown+distance;
                CHECK(work_limits_relative_target(shown,computed-shown,targets[t],targets[t])==targets[t]);
                const double machine_goal=work_limits_relative_target(machine,distance,targets[t],targets[t]);
                CHECK(machine_goal==targets[t]);
                MotionConfig c=motion_config();c.min_mm=origin;c.max_mm=origin+400;c.work_min_mm=c.work_max_mm=point_raw;
                MotionAxis m;motion_init(&m,c);
                CHECK(!motion_relative_target(&m,1,distance,2,actual,100,100,machine_goal+origin));
                CHECK(m.final_mm==point_raw&&m.move_distance==distance);
                CHECK(!motion_relative_target(&m,1,distance,2,actual+.001,100,100,actual+distance+.001));
                CHECK(m.final_mm==point_raw&&m.move_distance==distance);
            }
        }
    }
}
int main(void) {
    helpers();for(int sign=-1;sign<=1;sign+=2){velocity_boundary(sign,20,false);velocity_boundary(sign,100,false);velocity_boundary(sign,100,true);finite_recovery_and_point(sign,false);finite_recovery_and_point(sign,true);}
    z_and_existing_guards();path_point();for(unsigned plane=17;plane<=19;plane++){trajectory_plane(plane,true);trajectory_plane(plane,false);}trajectory_zguard();normal_start_tolerance();relative_roundoff();machine_raw_roundtrip();
    printf("POS limits: %lu checks passed\n",checks);return 0;
}
