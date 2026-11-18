#!/usr/bin/env python3
"""Generate ordinary G17/G18/G19 G2/G3 G-code for six spherical helices.

Development tool only. The output contains no spindle/coolant ON command.
Coordinates are relative to the chosen sphere centre; start at that work zero.
The optional report records sampled approximation error, not measured accuracy.
"""
from __future__ import annotations
import argparse
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path

TAU=2*math.pi

@dataclass(frozen=True)
class Arc:
    lo:float
    hi:float
    start:tuple
    end:tuple
    centre:tuple
    radius:float
    angle:float
    sweep:float

def sphere_point(t,radius,turns):
    if t==0:return (0.,0.,-radius)
    if t==1:return (0.,0.,radius)
    radial=radius*math.sqrt(max(0.,4*t*(1-t)));angle=TAU*turns*t
    return radial*math.cos(angle),radial*math.sin(angle),radius*(2*t-1)

def fit_arc(lo,hi,radius,turns):
    p=sphere_point(lo,radius,turns);m=sphere_point((lo+hi)/2,radius,turns);q=sphere_point(hi,radius,turns)
    bx,by=m[0]-p[0],m[1]-p[1];cx,cy=q[0]-p[0],q[1]-p[1]
    determinant=2*(bx*cy-by*cx)
    if abs(determinant)<1e-20:return None
    b2=bx*bx+by*by;c2=cx*cx+cy*cy
    centre=(p[0]+(b2*cy-c2*by)/determinant,p[1]+(bx*c2-cx*b2)/determinant)
    r=math.hypot(p[0]-centre[0],p[1]-centre[1])
    angle=math.atan2(p[1]-centre[1],p[0]-centre[0]);middle=math.atan2(m[1]-centre[1],m[0]-centre[0]);end=math.atan2(q[1]-centre[1],q[0]-centre[0])
    sweep=(end-angle)%TAU
    if (middle-angle)%TAU>sweep+1e-12:sweep-=TAU
    if not r>0 or not abs(sweep)>1e-12:return None
    return Arc(lo,hi,p,q,centre,r,angle,sweep)

def approximation_error(arc,radius,turns,samples):
    maximum=0.
    for k in range(1,samples):
        q=k/samples;angle=arc.angle+arc.sweep*q
        point=(arc.centre[0]+arc.radius*math.cos(angle),arc.centre[1]+arc.radius*math.sin(angle),arc.start[2]+(arc.end[2]-arc.start[2])*q)
        maximum=max(maximum,math.dist(point,sphere_point(arc.lo+(arc.hi-arc.lo)*q,radius,turns)))
    return maximum

def approximate(radius,turns,tolerance):
    result=[]
    def split(lo,hi,depth=0):
        arc=fit_arc(lo,hi,radius,turns)
        if arc and approximation_error(arc,radius,turns,16)<=.7*tolerance:
            result.append(arc);return
        if depth>=32:raise ValueError('Arc subdivision did not converge')
        mid=(lo+hi)/2;split(lo,mid,depth+1);split(mid,hi,depth+1)
    for k in range(4*turns):split(k/(4*turns),(k+1)/(4*turns))
    if 6*len(result)+32>8192:raise ValueError('Requested approximation exceeds the bounded8192-block compiler')
    # Denser validation is intentionally independent of the subdivision grid.
    maximum=max(approximation_error(arc,radius,turns,257) for arc in result)
    if maximum>tolerance:raise ValueError('Dense geometry validation exceeds requested approximation')
    return result,maximum

def number(value):
    if abs(value)<.5e-8:value=0.
    return f'{value:.8f}'.rstrip('0').rstrip('.')

def permute(point,axis):
    out=[0.,0.,0.];u,v,w={'X':(1,2,0),'Y':(2,0,1),'Z':(0,1,2)}[axis]
    for i,x in zip((u,v,w),point):out[i]=x
    return out

def generate(diameter,pitch,tolerance,blend,feed,final_z):
    values=(diameter,pitch,tolerance,blend,feed,final_z)
    if any(not math.isfinite(x) for x in values) or min(diameter,pitch,tolerance,blend,feed)<=0:raise ValueError('Finite positive geometry/feed/tolerances required')
    turns=round(diameter/pitch)
    if not 1<=turns<=128 or abs(diameter/pitch-turns)>1e-9:raise ValueError('Diameter/pitch must yield an integer1..128 turns')
    radius=diameter/2;arcs,maximum=approximate(radius,turns,tolerance)
    lines=[f'(HAASE KUGEL-BURN-IN D{number(diameter)} PITCH{number(pitch)} - {turns} WINDUNGEN JE ABLAUF)',
           '(6 ABLAEUFE: X VOR/RUECK, Y VOR/RUECK, Z VOR/RUECK)',
           '(WERKSTUECKNULLPUNKT = KUGELMITTE; START EXAKT X0 Y0 Z0)',
           '(D100: EMPFOHLENE MITTE MASCHINE X200 Y200 Z62.5; VOLLER FREIRAUM ERFORDERLICH)',
           '(F IST ANGEFORDERTER MAXIMALVORSCHUB; NATIVE ACHS-/KURVENLIMITS BLEIBEN WIRKSAM)',
           f'(GEOMETRIENAEHERUNG ZIEL {number(tolerance)} MM; DICHT ABGETASTET MAX {maximum:.8f} MM)',
           '(NUR LUFTLAUF: SPINDEL UND KUEHLUNG AUS; VOR JEDER WIEDERHOLUNG AUFBAU PRUEFEN)',
           'G21 G90 G17 G91.1 G94','G61','M5','M9']
    for axis in 'XYZ':
        u,v,w={'X':(1,2,0),'Y':(2,0,1),'Z':(0,1,2)}[axis]
        plane={'X':19,'Y':18,'Z':17}[axis]
        for reverse in (False,True):
            selected=list(reversed(arcs)) if reverse else arcs
            start=permute(selected[0].end if reverse else selected[0].start,axis)
            lines.extend([f'({axis} {"RUECK" if reverse else "VOR"} - {turns} WINDUNGEN)',
                          'G61',f'G{plane}','G0 '+' '.join(f'{a}{number(x)}' for a,x in zip('XYZ',start)),
                          'G64 P'+number(blend),'F'+number(feed)])
            for arc in selected:
                p=arc.end if reverse else arc.start;q=arc.start if reverse else arc.end
                end=permute(q,axis);cw=(arc.sweep<0)!=reverse
                words=[f'G{2 if cw else 3}',*[f'{a}{number(x)}' for a,x in zip('XYZ',end)],
                       f'{"IJK"[u]}{number(arc.centre[0]-p[0])}',f'{"IJK"[v]}{number(arc.centre[1]-p[1])}']
                lines.append(' '.join(words))
    lines.extend(['G61','G17',f'G0 X0 Y0 Z{number(final_z)}','M5','M9','M2'])
    source='\n'.join(lines)+'\n'
    if len(source.encode())>768*1024:raise ValueError('Source exceeds768KiB')
    report=dict(format='haase-gcode-burnin-generation-v1',diameter_mm=diameter,axial_pitch_mm=pitch,turns_per_pass=turns,
                passes=[dict(axis=a,direction=d) for a in 'XYZ' for d in ('forward','reverse')],
                arcs_per_pass=len(arcs),requested_feed_mm_min=feed,source_blend_tolerance_mm=blend,
                requested_geometry_approximation_mm=tolerance,dense_sampled_maximum_error_mm=maximum,
                geometry_validation='257 subdivisions per accepted arc, sampled numerical result; not a formal continuum certificate',
                sampled_checks_per_forward_curve=len(arcs)*256,source_bytes=len(source.encode()),
                source_sha256=hashlib.sha256(source.encode()).hexdigest(),
                ideal_body_length_mm=sum(math.hypot(arc.radius*arc.sweep,arc.end[2]-arc.start[2]) for arc in arcs)*6,
                origin='sphere centre; explicit job origin does not change saved work offsets',final_z_relative_mm=final_z)
    return source,report

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--diameter',type=float,default=100.);parser.add_argument('--pitch',type=float,default=1.)
    parser.add_argument('--tolerance',type=float,default=.01);parser.add_argument('--blend',type=float,default=.002)
    parser.add_argument('--feed',type=float,default=6000.);parser.add_argument('--final-z',type=float,default=62.5)
    parser.add_argument('--output',type=Path,required=True);parser.add_argument('--report',type=Path)
    args=parser.parse_args()
    source,report=generate(args.diameter,args.pitch,args.tolerance,args.blend,args.feed,args.final_z)
    args.output.write_text(source)
    if args.report:args.report.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))

if __name__=='__main__':main()
