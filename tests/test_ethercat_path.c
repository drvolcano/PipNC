#include "../src/backend/ethercat/path.h"
#include <assert.h>
#include <stdio.h>
static PathConfig config(void) {
    return (PathConfig){.min={0,0},.max={400,650},.max_speed={100,100},.kv={5,5},
        .max_error={2,2},.tolerance={.01,.01},.tracking_tolerance={.01,.01},.acceleration={250,250},.deceleration={250,250}};
}
static PathSpec line(void) {return (PathSpec){.id=1,.kind=1,.sx=100,.sy=100,.ex=240,.ey=300,.feed=30,.accel=20,.decel=20};}
static PathSpec circle(double sign,double feed) {
    return (PathSpec){.id=1,.kind=2,.sx=240,.sy=300,.ex=240,.ey=300,.cx=200,.cy=300,
        .sweep=sign*2.*PATH_PI,.feed=feed,.accel=20,.decel=20};
}
static void plant(PathSpec spec) {
    PathConfig c=config();PathState p={0};double actual[2]={spec.sx,spec.sy};
    double one[2]={0},two[2]={0},previous[2]={0},position[2]={spec.sx,spec.sy};
    assert(path_start(&p,spec,c,actual)==0);const double total=p.total;
    bool quadrants[4]={false,false,false,false};
    double following_squares=0.,following_max=0.;uint64_t samples=0;
    for(unsigned n=0;n<100000 && p.active;n++) {
        if(n%20==0){double progress=p.progress,elapsed=p.elapsed;
            uint64_t old_samples=p.quality[0].samples;
            assert(path_start(&p,spec,c,actual)==0 && p.progress==progress && p.elapsed==elapsed && p.quality[0].samples==old_samples);}
        assert(path_step(&p,actual,.001,true)==0 && !p.fault);
        double error=hypot(p.target[0]-actual[0],p.target[1]-actual[1]);
        following_squares+=error*error;following_max=fmax(following_max,error);samples++;
        assert(hypot(p.output[0]-previous[0],p.output[1]-previous[1])<=p.budget*.001+1e-8);
        for(unsigned i=0;i<2;i++) {
            assert(fabs(p.output[i])<=c.max_speed[i]);previous[i]=p.output[i];
            position[i]+=two[i]*.001;actual[i]=round(position[i]*1280.)/1280.;
            two[i]=one[i];one[i]=p.output[i];
        }
        if(spec.kind==1)assert(fabs((p.target[0]-spec.sx)*(spec.ey-spec.sy)-(p.target[1]-spec.sy)*(spec.ex-spec.sx))<1e-8);
        else {
            assert(fabs(hypot(p.target[0]-spec.cx,p.target[1]-spec.cy)-40.)<1e-8);
            double angle=atan2(p.target[1]-spec.cy,p.target[0]-spec.cx);
            unsigned q=(unsigned)(floor((angle+2.*PATH_PI)/(PATH_PI*.5)))%4;quadrants[q]=true;
        }
    }
    assert(p.finished && !p.active && !p.fault && p.progress==p.length && p.elapsed==total);
    assert(p.quality[0].samples==samples && p.quality[2].samples<=p.quality[1].samples && p.quality[1].samples<samples);
    assert(fabs(path_metric_rms(p.quality[0].following,samples)-sqrt(following_squares/samples))<1e-12);
    assert(fabs(p.quality[0].following.maximum-following_max)<1e-12);
    assert(fabs(actual[0]-spec.ex)<=.0101 && fabs(actual[1]-spec.ey)<=.0101);
    if(spec.kind==2 && fabs(spec.sweep)>=2.*PATH_PI-1e-12)for(unsigned q=0;q<4;q++)assert(quadrants[q]);
    assert(path_start(&p,spec,c,actual)==0 && p.finished && p.progress==p.length);
    assert(path_step(&p,actual,.001,true)==0 && p.finished && p.quality[0].samples==samples);
}
static void admission_and_faults(void) {
    PathConfig c=config();PathSpec s=line();PathState p={0};double actual[2]={100,100};
    assert(!path_validate(&s,&c));s.ey=s.sy;s.feed=100;assert(!strcmp(path_validate(&s,&c),"speed-limit"));
    s=circle(1,20);assert(!path_validate(&s,&c));s.feed=21;assert(!strcmp(path_validate(&s,&c),"acceleration-limit"));
    s=(PathSpec){.id=1,.kind=2,.sx=390,.sy=280,.ex=390,.ey=320,.cx=390,.cy=300,.sweep=PATH_PI,.feed=10,.accel=20,.decel=20};
    assert(!strcmp(path_validate(&s,&c),"soft-limit")); /* Endpoints fit; intermediatecardinaldoesnot. */
    s=line();s.ex=NAN;assert(!strcmp(path_validate(&s,&c),"geometry"));
    s=circle(1,10);s.cx=1.7e308;s.cy=-1.7e308;assert(!strcmp(path_validate(&s,&c),"geometry"));
    s=circle(1,10);s.cx=1e200;assert(!strcmp(path_validate(&s,&c),"geometry"));
    s=line();s.feed=.099;assert(!strcmp(path_validate(&s,&c),"speed-limit"));
    s=(PathSpec){.id=1,.kind=2,.sx=399,.sy=102,.ex=400,.ey=0,.cx=399,.cy=100,.feed=1,.accel=20,.decel=20};
    double end_angle=acos(1.005/2.);s.sweep=end_angle-PATH_PI/2.;s.ey=100+2*sin(end_angle);
    assert(!strcmp(path_validate(&s,&c),"soft-limit")); /* Analyticendpointoutside, declaredendpointinside. */
    s=line();actual[0]=100.011;assert(path_start(&p,s,c,actual)<0 && !strcmp(p.error,"start-mismatch"));
    p=(PathState){0};actual[0]=100;assert(path_start(&p,s,c,actual)==0);
    assert(path_step(&p,actual,.001,false)==0 && p.progress==0.);
    assert(path_step(&p,actual,.001,true)==0 && p.progress>0.);
    assert(path_step(&p,actual,.001,false)<0 && !strcmp(p.error,"drive"));
    assert(path_start(&p,s,c,actual)<0);s.id=2;assert(path_start(&p,s,c,actual)==0);
    s.ex+=.001;assert(path_start(&p,s,c,actual)<0 && !strcmp(p.error,"motion-invalid"));
    s=line();s.id=3;assert(path_start(&p,s,c,actual)==0);
    assert(path_step(&p,actual,.011,true)<0 && !strcmp(p.error,"cycle-gap"));
    s.id=4;assert(path_start(&p,s,c,actual)==0);actual[0]-=2.01;
    assert(path_step(&p,actual,.001,true)<0 && !strcmp(p.error,"following-error") && p.fault_axis==0);
    assert(p.output[0]==0. && p.output[1]==0.);
}
static void correction_vector_budget(void) {
    PathState p={0};PathSpec s=circle(1,20);PathConfig c=config();double actual[2]={s.sx,s.sy},old[2]={0};
    assert(path_start(&p,s,c,actual)==0);
    for(unsigned n=0;n<2000;n++) {
        actual[0]=p.target[0]-.5;actual[1]=p.target[1]-.5;
        assert(path_step(&p,actual,.001,true)==0 && !p.fault);
        assert(hypot(p.output[0]-old[0],p.output[1]-old[1])<=.02000001);
        old[0]=p.output[0];old[1]=p.output[1];
    }
    path_abort(&p,"stopped");assert(!p.active && !p.finished && !p.output[0] && !p.output[1]);
    assert(path_start(&p,s,c,actual)<0); /* SameIDneverreplaysanabortedpath. */
}
static void tuned_four_cycle_plant(PathSpec spec) {
    PathConfig c=config();c.tracking_tolerance[0]=c.tracking_tolerance[1]=.001;
    c.tolerance[0]=c.tolerance[1]=.002;
    PathState p={0};double position[2]={spec.sx,spec.sy},actual[2]={spec.sx,spec.sy};
    double delay[4][2]={{0}},previous[2]={0};unsigned head=0,n=0;
    assert(path_start(&p,spec,c,actual)==0);const double total=p.total;
    while(p.active && n<100000) {
        assert(path_step(&p,actual,.001,true)==0 && !p.fault);
        assert(hypot(p.output[0]-previous[0],p.output[1]-previous[1])<=p.budget*.001+1e-8);
        for(unsigned i=0;i<2;i++) {
            previous[i]=p.output[i];position[i]+=delay[head][i]*.001;
            actual[i]=round(position[i]*1280.)/1280.;
            delay[head][i]=(double)lrint(p.output[i]/100.*32767.)/32767.*100.;
        }
        head=(head+1)%4;n++;
    }
    assert(p.finished && !p.fault && n*.001<total+3.);
    assert(fabs(actual[0]-spec.ex)<=.002 && fabs(actual[1]-spec.ey)<=.002);
    for(unsigned d=0;d<4;d++)assert(delay[d][0]==0. && delay[d][1]==0.);
    for(unsigned i=0;i<50;i++){assert(path_step(&p,actual,.001,true)==0 && p.finished && !p.output[0] && !p.output[1]);}
}
static void tracking_and_settlement_are_separate(void) {
    PathConfig c=config();c.tracking_tolerance[0]=c.tracking_tolerance[1]=.001;
    c.tolerance[0]=c.tolerance[1]=.002;
    PathSpec s=line();s.ex=s.sx+.0011;s.ey=s.sy;s.feed=.1;
    PathState p={0};double actual[2]={s.sx-.0015,s.sy};bool corrected=false;
    assert(path_start(&p,s,c,actual)==0);
    for(unsigned n=0;n<200 && p.active;n++) {
        actual[0]=p.target[0]-.0015;
        assert(path_step(&p,actual,.001,true)==0);
        if(p.velocity>0. && p.correction[0]>0.)corrected=true;
    }
    assert(corrected && p.finished && !p.output[0] && fabs(p.target[0]-actual[0])<.002);
    c.tracking_tolerance[0]=.003;assert(!strcmp(path_validate(&s,&c),"motion-invalid"));
    c.tracking_tolerance[0]=NAN;assert(!strcmp(path_validate(&s,&c),"motion-invalid"));
}
static void quality_metrics(void) {
    PathMetric m={0};path_metric_add(&m,3.);path_metric_add(&m,4.);
    assert(fabs(path_metric_rms(m,2)-sqrt(12.5))<1e-12 && m.maximum==4.);
    m=(PathMetric){0};path_metric_add(&m,1e300);path_metric_add(&m,1e300);
    assert(isfinite(path_metric_rms(m,2)) && fabs(path_metric_rms(m,2)/1e300-1.)<1e-12);
    PathState p={0};p.spec=circle(1,10);p.radius=40.;p.length=80.*PATH_PI;p.ta=1.;p.tc=10.;p.velocity=10.;p.elapsed=2.;
    p.target[0]=240;p.target[1]=300;p.actual[0]=240.003;p.actual[1]=300;
    p.following[0]=-.003;p.following[1]=0.;p.correction[0]=3.;p.correction[1]=4.;
    path_quality_sample(&p);path_quality_correction(&p);
    p.elapsed=.5;p.actual[0]=240;p.actual[1]=300.004;p.following[0]=0;p.following[1]=-.004;
    p.correction[0]=0.;p.correction[1]=2.;path_quality_sample(&p);path_quality_correction(&p);
    p.elapsed=20.;p.velocity=0.;p.actual[0]=239.999;p.actual[1]=299.999;p.following[0]=.001;p.following[1]=.001;
    p.correction[1]=0.;path_quality_sample(&p);path_quality_correction(&p);
    assert(p.quality[0].samples==3 && p.quality[1].samples==2 && p.quality[2].samples==1);
    assert(fabs(path_metric_rms(p.quality[0].following,3)-.003)<1e-12);
    assert(fabs(path_metric_rms(p.quality[1].following,2)-sqrt(12.5)*.001)<1e-12);
    assert(fabs(path_metric_rms(p.quality[2].following,1)-.003)<1e-12);
    assert(fabs(p.quality[0].radial.maximum-.003)<1e-10 && p.quality[0].correction_max==5.);
    assert(fabs(p.endpoint_error-sqrt(2.)*.001)<1e-10 && p.endpoint_error==p.closure);
    p.actual[0]=p.actual[1]=1.7e308;path_quality_sample(&p);
    assert(p.quality_invalid==1 && p.quality[0].samples==3 && isfinite(p.endpoint_error));
    p=(PathState){0};p.spec=line();p.spec.sx=p.spec.sy=0.;p.spec.ex=3.;p.spec.ey=4.;p.length=5.;
    p.actual[0]=-.8;p.actual[1]=.6;p.target[0]=p.target[1]=0.;p.following[0]=.8;p.following[1]=-.6;
    path_quality_sample(&p);assert(fabs(p.quality[0].contour.maximum-1.)<1e-12);
    p=(PathState){0};PathSpec s=line();PathConfig c=config();double actual[2]={s.sx,s.sy};
    assert(path_start(&p,s,c,actual)==0);assert(path_step(&p,actual,.001,true)==0 && p.quality[0].samples==1);
    path_abort(&p,"stopped");assert(p.quality[0].samples==1);s.id++;
    assert(path_start(&p,s,c,actual)==0 && p.quality[0].samples==0 && !p.quality_invalid);
}
int main(void) {
    plant(line());plant(circle(1,10));plant(circle(-1,20));
    PathSpec quarter=circle(1,20);quarter.sweep=PATH_PI/2.;quarter.ex=200;quarter.ey=340;plant(quarter);
    quarter.sweep=-PATH_PI/2.;quarter.ey=260;plant(quarter);
    admission_and_faults();correction_vector_budget();
    tuned_four_cycle_plant(line());tuned_four_cycle_plant(circle(1,10));tuned_four_cycle_plant(circle(-1,20));
    tracking_and_settlement_are_separate();
    quality_metrics();
    puts("Coordinated XY line/arc geometry, vector acceleration, delayed plant, immutable IDs and bounded faults passed.");
    return 0;
}
