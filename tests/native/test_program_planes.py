#!/usr/bin/env python3
"""Independent all-plane/helix compiler tests, standard library only.

Uses the existing pure C stdin/stdout adapter, never a server or EtherCAT:
  python3 tests/native/test_program_planes.py --command /path/to/program-cli
Build CLI with src/backend/programs.c + tests/native/program_oracle_cli.c as documented
in test_programs.py. Expected geometry is generated independently below.
"""
from __future__ import annotations
import argparse
from copy import deepcopy
import json
import math
from pathlib import Path
import shlex
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
AXES=('X','Y','Z')
# Right-handed ordered plane axes, followed by its linear/helical normal.
PLANES={17:(0,1,2),18:(2,0,1),19:(1,2,0)}
CENTRE_WORDS={0:'I',1:'J',2:'K'}
PROFILE={'max_speed':50.,'acceleration':20.}
TOOLS={'revision':'independent-plane-tests','tools':[{'number':1,'name':'4mm','diameter':4.,'diameter_correction':0.}]}


def coords(values,relative_to=None):
    return ' '.join(a+format(v-(relative_to[i] if relative_to is not None else 0.),'.12g') for i,(a,v) in enumerate(zip(AXES,values)))


def quarter(plane,clockwise=False,relative=False,full=False,center=None):
    u,v,w=PLANES[plane];center=list(center or [10.,20.,30.]);radius=5.;pitch=7.
    start=center.copy();start[u]+=radius
    end=start.copy() if full else center.copy()
    if not full:end[v]+= -radius if clockwise else radius
    end[w]=start[w]+pitch
    offsets={u:-radius,v:0.}
    words=' '.join(CENTRE_WORDS[a]+format(offsets[a],'.12g') for a in (u,v))
    source=f'G21 G90 G{plane} G94 G40 G91.1\nG0 {coords(start)}\n'
    if relative:source+='G91\n'
    source+=f'G{2 if clockwise else 3} {coords(end,start if relative else None)} {words} F600\n'
    return dict(name=f'G{plane}-'+('cw' if clockwise else 'ccw')+('-relative' if relative else '-absolute')+('-full-helix' if full else '-quarter-helix'),
        source=source,plane=plane,start=start,end=end,center=center,radius=radius,
        angle=0.,sweep=(-1 if clockwise else 1)*(2*math.pi if full else math.pi/2),pitch=pitch)


def compile_query(source):return dict(action='program_compile',data=dict(source=source),tools=deepcopy(TOOLS),profile=deepcopy(PROFILE))


def near(a,b,label,tol=1e-6):
    if isinstance(a,(list,tuple)) and isinstance(b,(list,tuple)):
        if len(a)!=len(b):raise AssertionError(label+': coordinate count differs')
        for i,(x,y) in enumerate(zip(a,b)):near(x,y,label+'/'+str(i),tol)
        return
    if type(a) not in (int,float) or not math.isfinite(a) or not math.isclose(a,b,rel_tol=1e-7,abs_tol=tol):
        raise AssertionError(f'{label}: {a!r} != {b!r}')


def oracle_point(case,fraction):
    if fraction<=0:return case['start']
    if fraction>=1:return case['end']
    u,v,w=PLANES[case['plane']];p=case['center'].copy();theta=case['angle']+case['sweep']*fraction
    p[u]+=case['radius']*math.cos(theta);p[v]+=case['radius']*math.sin(theta)
    p[w]=case['start'][w]+(case['end'][w]-case['start'][w])*fraction
    return p


def oracle_duration(length,speed=10.,acceleration=20.):
    return length/speed+speed/acceleration if length>=speed*speed/acceleration else 2*math.sqrt(length/acceleration)


def oracle_fraction(length,elapsed,speed=10.,acceleration=20.):
    peak=min(speed,math.sqrt(length*acceleration));ramp=peak/acceleration;total=oracle_duration(length,speed,acceleration)
    if elapsed<=0:return 0.
    if elapsed>=total:return 1.
    if elapsed<ramp:return .5*acceleration*elapsed*elapsed/length
    if elapsed<=total-ramp:return (.5*peak*ramp+peak*(elapsed-ramp))/length
    return 1.-.5*acceleration*(total-elapsed)**2/length


def request_batch(command,queries,timeout):
    payload=''.join(json.dumps(q,allow_nan=False)+'\n' for q in queries)
    child=subprocess.run(shlex.split(command),input=payload,text=True,capture_output=True,timeout=timeout)
    if child.returncode:raise RuntimeError(f'Native CLI exit{child.returncode}: '+child.stderr[:1800])
    replies=[json.loads(line) for line in child.stdout.splitlines()]
    if len(replies)!=len(queries):raise RuntimeError(f'Expected{len(queries)} replies, got{len(replies)}')
    return replies


def cases():
    accepted=[];rejected=[]
    for plane in PLANES:
        for cw in (False,True):
            for relative in (False,True):accepted.append(quarter(plane,cw,relative))
            accepted.append(quarter(plane,cw,full=True))
        # Standard I/J/K omission means zero on the unused centre component.
        one=quarter(plane);u,v,w=PLANES[plane]
        one['source']=one['source'].replace(' '+CENTRE_WORDS[v]+'0','')
        one['name']=f'G{plane}-one-nonzero-center-word';accepted.append(one)
        base=quarter(plane)
        motion=base['source'].splitlines()[-1]
        no_centres=' '.join(word for word in motion.split() if word[0] not in 'IJK')
        bad_zero=' '.join(word for word in motion.split() if word[0] not in 'IJK')+' '+CENTRE_WORDS[v]+'0'
        for label,changed in (('missing-center',no_centres),('missing-nonzero-center',bad_zero),
                              ('out-of-plane-center',motion+' '+CENTRE_WORDS[w]+'0')):
            rejected.append((f'G{plane}-{label}',base['source'].replace(motion,changed)))
        rejected.append((f'G{plane}-center-on-line',f'G21 G90 G{plane}\nG1 X1 Y2 Z3 {CENTRE_WORDS[u]}1 F600'))
        # Full-circle cardinal extrema must rotate with the selected plane.
        centre=[0.,0.,0.];centre[w]=10.
        extremum=quarter(plane,full=True,center=centre);extremum['name']=f'G{plane}-full-circle-world-bounds';extremum['check_bounds']=True;accepted.append(extremum)
    return accepted,rejected


def run(command,timeout):
    accepted,rejected=cases();failures=[];sample_queries=[];sample_expectations=[]
    for plane in (18,19):
        for comp in (41,42):
            rejected.append((f'G{plane}-reject-G{comp}',f'G21 G90 G{plane} G94 G40\nT1\nG{comp} D1\nG1 X10 Y0 Z0 F600\nG40\nG1 X20 Y0 Z0'))
    # Endpoints of all four arcs are intentionally different, proving modal
    # plane switching neither resets machine position nor reuses XY centres.
    switching='G21 G90 G17 G94 G40\nG0 X5 Y0 Z0\nG3 X0 Y5 I-5 J0 F600\nG18 G3 X5 Z-5 I0 K-5\nG19 G3 X8 Y0 Z0 J-5 K0\nG17 G2 X3 Y-5 Z2 I-5 J0\n'
    offsets='G21 G90 G17 G94 G40\nG52 X10 Y20 Z30\nG0 X0 Y0 Z0\nG1 X5 Y6 Z7 F600\nG91\nG1 X1 Y-2 Z3\nG90\nG52 Z4\nG1 X0 Y0 Z0\nG52 X0 Y0 Z0\nG1 X1 Y2 Z3\n'
    offset_arc='G21 G90 G18 G94 G40\nG52 X10 Y20 Z30\nG0 X5 Y0 Z0\nG2 X0 Y7 Z5 I-5 K0 F600\n'
    blend='G21 G90 G17 G94\nG64 P0.01\nG1 X10 F600\nG1 X20\nG4 P0.25\nG1 X25\nG61\nG1 X30\n'
    inches='G20 G90 G17 G94\nG64 P0.001\nG1 X1 F60\n'
    extras=[('switching',switching),('offsets',offsets),('offset-arc',offset_arc),('blend',blend),('blend-inch-units',inches)]
    rejected += [('G64-no-P','G64\nG1 X1 F600'),('G64-zero-P','G64 P0\nG1 X1 F600'),('G64-negative-P','G64 P-0.01\nG1 X1 F600'),
                 ('G64-mixed-motion','G64 P0.01 G1 X1 F600'),('G64-mixed-coordinates','G64 P0.01 X1'),
                 ('G61-with-P','G61 P0.01\nG1 X1 F600'),('bare-P-not-blend','G1 X1 F600\nP0.01')]
    queries=[compile_query(c['source']) for c in accepted]+[compile_query(source) for _,source in extras]+[compile_query(source) for _,source in rejected]
    replies=request_batch(command,queries,timeout)
    def check(name,work):
        try:work()
        except (AssertionError,KeyError,TypeError,ValueError) as error:failures.append(dict(name=name,error=str(error)))
    for case,reply in zip(accepted,replies):
        def inspect(case=case,reply=reply):
            if not reply.get('ok'):raise AssertionError('Valid program rejected: '+str(reply.get('error')))
            preview=reply['result']['preview'];arcs=[b for b in preview['blocks'] if b.get('type')=='arc']
            if len(arcs)!=1:raise AssertionError('Expected exactly one analytic arc')
            block=arcs[0];u,v,w=PLANES[case['plane']]
            if block.get('plane',17)!=case['plane']:raise AssertionError('Wrong/default plane tag')
            near(block['start'],case['start'],'start');near(block['end'],case['end'],'end')
            near(block['centre'],[case['center'][u],case['center'][v]],'right-handed centre order')
            if block['clockwise']!=(case['sweep']<0):raise AssertionError('CW/CCW changed')
            length=math.hypot(case['radius']*case['sweep'],case['pitch'])
            near(preview['length_mm'],math.sqrt(sum(x*x for x in case['start']))+length,'3D helix length')
            if case.get('check_bounds'):
                low=[0.,0.,0.];high=[0.,0.,0.]
                low[u]=low[v]=-case['radius'];high[u]=high[v]=case['radius'];high[w]=case['end'][w]
                near(preview['bounds']['low'],low,'full-circle world low');near(preview['bounds']['high'],high,'full-circle world high')
            duration=oracle_duration(length)
            for portion in (0.,.1,.25,.5,.75,.9,1.,1.1):
                elapsed=portion*duration
                sample_queries.append(dict(action='sample',block=deepcopy(block),profile=deepcopy(PROFILE),elapsed=elapsed,position=[999,999,999]))
                sample_expectations.append(dict(name=case['name']+f'-sample-{portion}',duration=duration,point=oracle_point(case,oracle_fraction(length,elapsed))))
        check(case['name'],inspect)
    extra_replies=dict(zip((n for n,_ in extras),replies[len(accepted):len(accepted)+len(extras)]))
    def extra(name):
        reply=extra_replies[name]
        if not reply.get('ok'):raise AssertionError('Valid program rejected: '+str(reply.get('error')))
        return reply['result']['preview']['blocks']
    def inspect_switch():
        blocks=[b for b in extra('switching') if b['type']=='arc']
        if [b.get('plane',17) for b in blocks]!=[17,18,19,17]:raise AssertionError('Modal plane sequence wrong')
        starts=[[5,0,0],[0,5,0],[5,5,-5],[8,0,0]];ends=[[0,5,0],[5,5,-5],[8,0,0],[3,-5,2]]
        for b,start,end in zip(blocks,starts,ends):near(b['start'],start,'switch start');near(b['end'],end,'switch end')
    check('switching',inspect_switch)
    def inspect_offsets():
        blocks=[b for b in extra('offsets') if b['type']=='line']
        ends=[[10,20,30],[15,26,37],[16,24,40],[10,20,4],[1,2,3]]
        if len(blocks)!=len(ends):raise AssertionError('G52 silently emitted/missed motion')
        for b,end in zip(blocks,ends):near(b['end'],end,'G52 XYZ endpoint')
    check('offsets',inspect_offsets)
    def inspect_offset_arc():
        block=next(b for b in extra('offset-arc') if b['type']=='arc')
        near(block['start'],[15,20,30],'offset arc start');near(block['end'],[10,27,35],'offset arc end')
        near(block['centre'],[30,10],'G52 must not add offset twice to I/K')
        case=dict(plane=18,start=[15,20,30],end=[10,27,35],center=[10,20,30],radius=5,angle=math.pi/2,sweep=-math.pi/2,pitch=7)
        length=math.hypot(5*math.pi/2,7);seconds=oracle_duration(length)
        sample_queries.append(dict(action='sample',block=block,profile=PROFILE,elapsed=seconds/2,position=[999,999,999]))
        sample_expectations.append(dict(name='offset-arc-sample-half',duration=seconds,point=oracle_point(case,.5)))
    check('offset-arc',inspect_offset_arc)
    def inspect_blend():
        blocks=extra('blend');moves=[b for b in blocks if b['type']=='line']
        if len(moves)!=4:raise AssertionError('Unexpected modal blend instruction count')
        for b in moves[:3]:near(b.get('blend_tolerance_mm'),.01,'explicit G64 tolerance')
        if 'blend_tolerance_mm' in moves[-1]:raise AssertionError('G61 did not restore legacy exact stop')
        dwell=[b for b in blocks if b['type']=='dwell']
        if len(dwell)!=1:raise AssertionError('G64 stole G4 P')
        near(dwell[0]['seconds'],.25,'dwell seconds')
    check('blend',inspect_blend)
    def inspect_inches():
        block=next(b for b in extra('blend-inch-units') if b['type']=='line')
        near(block.get('blend_tolerance_mm'),.0254,'G64 tolerance in active G20 units')
    check('blend-inch-units',inspect_inches)
    for (name,_),reply in zip(rejected,replies[len(accepted)+len(extras):]):
        if reply.get('ok') is not False or not isinstance(reply.get('error'),str) or not reply['error']:
            failures.append(dict(name=name,error='Invalid/unsupported centre/plane/comp/blend accepted without concrete error'))
    sample_replies=request_batch(command,sample_queries,timeout)
    for expected,reply in zip(sample_expectations,sample_replies):
        def inspect_sample(reply=reply,expected=expected):
            if not reply.get('ok'):raise AssertionError('Sampling rejected')
            near(reply['result']['duration'],expected['duration'],'exact-stop segment duration')
            near(reply['result']['position'],expected['point'],'independent world helix sample')
        check(expected['name'],inspect_sample)
    return dict(accepted_compile_cases=len(accepted)+len(extras),rejected_compile_cases=len(rejected),
                sample_cases=len(sample_queries),planes=[17,18,19],differences=len(failures)),failures


def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--command',required=True);parser.add_argument('--timeout',type=float,default=90.);parser.add_argument('--report',type=Path)
    args=parser.parse_args(argv)
    try:report,failures=run(args.command,args.timeout)
    except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired) as error:print(str(error),file=sys.stderr);return 1
    print(json.dumps(report,indent=2))
    for failure in failures[:25]:print(failure['name']+': '+failure['error'],file=sys.stderr)
    if args.report:args.report.write_text(json.dumps(dict(report=report,failures=failures),indent=2)+'\n')
    return int(bool(failures))

if __name__=='__main__':raise SystemExit(main())
