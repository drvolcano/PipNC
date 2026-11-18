#!/usr/bin/env python3
"""Independent ordinary-NC event compiler checks, no server or hardware.

python3 tests/native/test_program_events.py --command ./build/program-cli
"""
import argparse
import json
import math
import shlex
import subprocess


def run(command):
    accepted = [
        ('event-only-order', 'M3\nM8\nG4 P0.25\nM0\nM9\nM5\nM2\n'),
        ('motion-boundaries', 'G1 X2 F600\nM0\nG1 X4\nM0\nM2\n'),
        ('m0-preserves-spindle-state', 'M3\nM8\nM0\nS1000\nG4 P0.5\nM2\n'),
        ('subroutine-events', 'O1\nM98 P10 L2\nM2\nO10\nG4 P0.1\nM0\nM99\n'),
        ('numbered-commented-stop', 'N10 M0 (operator stop)\nM2\n'),
    ]
    rejected = ['M0 X1', 'G1 M0 F600', 'M0 P1', 'M0 M8', 'M0 T1', 'M0 M0', 'M0.5', 'M1']
    queries = [dict(action='program_compile', data=dict(source=source),
                    profile=dict(max_speed=50, acceleration=20)) for _, source in accepted]
    queries += [dict(action='program_compile', data=dict(source=source)) for source in rejected]
    queries.append(dict(action='program_compile', data=dict(source='M0\n' * 8193)))
    payload = ''.join(json.dumps(query, allow_nan=False) + '\n' for query in queries)
    child = subprocess.run(shlex.split(command), input=payload, text=True, capture_output=True, timeout=30)
    if child.returncode:
        raise AssertionError(f'Compiler exit {child.returncode}: {child.stderr[:1000]}')
    replies = [json.loads(line) for line in child.stdout.splitlines()]
    assert len(replies) == len(queries)
    results = {}
    for (name, source), reply in zip(accepted, replies):
        assert reply['ok'], (name, reply)
        assert reply['result']['source'] == source
        results[name] = reply['result']['preview']
    for source, reply in zip(rejected + ['expanded-stop-budget'], replies[len(accepted):]):
        assert not reply['ok'] and reply.get('error'), (source, reply)
    p = results['event-only-order']
    assert p['move_count'] == 0 and p['segment_count'] == 0 and p['segments'] == []
    assert p['start'] == p['end'] == [0, 0, 0]
    blocks = p['blocks']
    assert [b['type'] for b in blocks] == ['spindle', 'coolant', 'dwell', 'program_stop',
                                          'coolant', 'spindle', 'spindle', 'coolant']
    assert [b['source_line'] for b in blocks] == [1, 2, 3, 4, 5, 6, 7, 7]
    assert blocks[0]['enabled'] is True and blocks[1]['enabled'] is True
    assert blocks[3]['code'] == 0
    assert blocks[4]['enabled'] is False and blocks[5]['enabled'] is False
    assert p['duration_estimate']['manual_stops'] == 1
    assert math.isclose(p['duration_estimate']['dwell_seconds'], .25)
    assert any('M0' in note for note in p['duration_estimate']['notes'])
    p = results['motion-boundaries']
    assert [b['type'] for b in p['blocks']] == ['line', 'program_stop', 'line', 'program_stop', 'spindle', 'coolant']
    assert [b['end'] for b in p['blocks'] if b['type'] == 'line'] == [[2, 0, 0], [4, 0, 0]]
    assert p['duration_estimate']['manual_stops'] == 2
    p = results['m0-preserves-spindle-state']
    after = p['blocks'][3]
    assert after['type'] == 'spindle' and after['enabled'] is True and after['rpm'] == 1000
    p = results['subroutine-events']
    waits = [b for b in p['blocks'] if b['type'] == 'program_stop']
    assert len(waits) == 2 and all(b['source_line'] == 6 and b['source_calls'] == [2] for b in waits)
    assert [b['source_occurrence'] for b in waits] == [1, 2]
    assert p['duration_estimate']['manual_stops'] == 2
    assert math.isclose(p['duration_estimate']['dwell_seconds'], .2)
    assert results['numbered-commented-stop']['blocks'][0]['type'] == 'program_stop'
    print(f'{len(queries)} independent event compiler cases passed (ordinary NC, no server/hardware).')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--command', required=True)
    run(parser.parse_args().command)
