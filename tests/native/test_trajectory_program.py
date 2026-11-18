#!/usr/bin/env python3
"""Whole normal NC files through the compiler and delayed native plant; no IO."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import subprocess

ROOT=Path(__file__).resolve().parents[2]
CONFIG=dict(min=[0,0,0],max=[400,400,125],max_speed=[100,100,30],kv=[10,10,5],
            max_error=[2,2,2],tracking_tolerance=[.001,.001,.01],tolerance=[.002,.002,.01],
            acceleration=[250,250,125],deceleration=[250,250,125])

def exchange(command,query):
    peer=subprocess.run(shlex.split(command),input=json.dumps(query,allow_nan=False)+'\n',
                        text=True,capture_output=True,timeout=120)
    if peer.returncode:raise AssertionError(f'Pure CLI failed ({peer.returncode}): {peer.stdout[:2000]} {peer.stderr[:1000]}')
    result=json.loads(peer.stdout)
    if result.get('ok') is not True:raise AssertionError(result)
    return result

def run(compiler,planner):
    context=json.loads((ROOT/'tests/native/fixtures/programs.jsonl').read_text().splitlines()[0])['contexts']['standard']
    checks=[('haase-xyz-check-20mm.nc',[200,200,100],25),
            ('haase-fullspeed-axes.nc',[200,200,125],0),
            ('haase-sphere-burnin-100mm-1mm.nc',[200,200,62.5],62.5)]
    reports=[]
    for name,origin,final_z in checks:
        raw=(ROOT/'examples'/name).read_bytes();source=raw.decode()
        compiled=exchange(compiler,dict(action='program_compile',data=dict(source=source),**context))
        preview=compiled['result']['preview']
        query=dict(preview=preview,origin=origin,config=CONFIG,acceleration=100,deceleration=100,
                   rapid_speed_mm_s=30,simulate=True)
        report=exchange(planner,query);simulation=report['simulation']
        assert report['hardware_free'] and report['phase']=='complete',report
        assert report['source_motion_count']==preview['move_count']
        for key in ('source_motions_entered','source_motions_traversed','source_motions_sampled'):
            assert simulation[key]==preview['move_count'],(name,key,simulation[key])
        assert simulation['final_hold'] and simulation['native_quality_invalid_samples']==0
        assert simulation['post_completion_hold_delta_counts']==[0,0,0]
        assert simulation['max_output_vector_acceleration_mm_s2']<=100+1e-7
        assert max(abs(e) for e in simulation['final_endpoint_error_mm'])<=.01
        assert simulation['max_following_norm_mm']<2
        for i in range(3):
            assert simulation['max_output_velocity_mm_s'][i]<=CONFIG['max_speed'][i]+1e-8
            assert simulation['min_actual_mm'][i]>=CONFIG['min'][i]-1/1280-1e-9
            assert simulation['max_actual_mm'][i]<=CONFIG['max'][i]+1/1280+1e-9
            wanted=origin[i]+(final_z if i==2 else 0)
            assert abs(simulation['final_actual_mm'][i]-wanted)<=CONFIG['tolerance'][i]+1e-9
        if 'fullspeed' in name:
            assert all(v>=.99*cap for v,cap in zip(simulation['max_output_velocity_mm_s'],CONFIG['max_speed']))
        if 'burnin' in name:
            assert report['arc_count']==7944 and preview['move_count']==7948
            assert report['smooth_junctions']>7900
            assert report['maximum_blend_certificate_mm']<=.002+1e-12
            assert report['max_requested_feed_mm_s']==100
        report.update(program=name,source_sha256=hashlib.sha256(raw).hexdigest(),
                      configuration=CONFIG,test_scope='pure delayed quantized plant; no hardware or realtime timing')
        reports.append(report)
    return dict(format='pipnc-whole-gcode-software-test-v1',passed=True,programs=reports)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',required=True);parser.add_argument('--planner',required=True)
    parser.add_argument('--report',type=Path);args=parser.parse_args()
    report=run(args.compiler,args.planner)
    if args.report:args.report.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({'passed':True,'programs':[dict(program=p['program'],motions=p['source_motion_count'],
        planned_seconds=p['planned_motion_seconds'],plant_steps=p['simulation']['steps_including_hold_flush']) for p in report['programs']]},indent=2))

if __name__=='__main__':main()
