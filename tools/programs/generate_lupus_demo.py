#!/usr/bin/env python3
"""Rebuild the bounded Lupus REV3 raster demo, using only Python's stdlib.

This is a source-specific demonstration generator, not a DXF importer/CAM.
The small audited contour snapshot records the original DXF hash. Every
horizontal cutter-centre interval is clipped against all boundary capsules,
so a radius-0.5 mm disk stays inside the original concave outline. No machine,
USB module or runtime setting is imported or modified.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import sys
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SNAPSHOT = Path(__file__).with_name('fixtures') / 'lupus-source-contours.json'
OUTPUT = ROOT / 'examples/lupus-demo.nc'
WIDTH = 80.0
RADIUS = 0.5
STEP = 0.6
MARGIN = 0.001  # Above the worst XY error from four-decimal NC rounding.
SAFE_Z = 2.0
DEPTH = -0.2


def edges(poly):
    return zip(poly, poly[1:] + poly[:1])


def merge(intervals):
    result = []
    for lo, hi in sorted(intervals):
        if not result or lo > result[-1][1] + 1e-10:
            result.append([lo, hi])
        else:
            result[-1][1] = max(result[-1][1], hi)
    return result


def polygon_intervals(poly, y):
    xs = []
    for (ax, ay), (bx, by) in edges(poly):
        if (ay <= y < by) or (by <= y < ay):
            xs.append(ax + (y - ay) * (bx - ax) / (by - ay))
    xs.sort()
    if len(xs) % 2:
        raise ValueError('Ambiguous polygon scanline')
    return list(zip(xs[::2], xs[1::2]))


def capsule_interval(a, b, radius, y):
    """Exact horizontal slice of a closed segment's radius-r neighbourhood."""
    ax, ay = a
    bx, by = b
    length = math.dist(a, b)
    if length < 1e-12:
        raise ValueError('Degenerate contour edge')
    nx, ny = -(by - ay) * radius / length, (bx - ax) * radius / length
    rectangle = [(ax + nx, ay + ny), (bx + nx, by + ny),
                 (bx - nx, by - ny), (ax - nx, ay - ny)]
    values = []
    for (px, py), (qx, qy) in edges(rectangle):
        if abs(py - y) < 1e-10:
            values.append(px)
        if (py < y < qy) or (qy < y < py):
            values.append(px + (y - py) * (qx - px) / (qy - py))
    for px, py in (a, b):
        dy = y - py
        if abs(dy) <= radius:
            half = math.sqrt(max(0, radius * radius - dy * dy))
            values.extend((px - half, px + half))
    return (min(values), max(values)) if values else None


def subtract(intervals, forbidden):
    result = []
    for lo, hi in intervals:
        cursor = lo
        for left, right in forbidden:
            if right < cursor:
                continue
            if left > hi:
                break
            if left > cursor:
                result.append((cursor, min(left, hi)))
            cursor = max(cursor, right)
            if cursor >= hi:
                break
        if cursor < hi:
            result.append((cursor, hi))
    return result


def point_segment_distance(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = max(0, min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy)
                       / (dx * dx + dy * dy)))
    return math.dist(p, (a[0] + t * dx, a[1] + t * dy))


def cross(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def segment_distance(a, b, c, d):
    # A crossing has zero distance. Collinear/end-point cases are covered by
    # the four point/segment distances below.
    if cross(a, b, c) * cross(a, b, d) < 0 and cross(c, d, a) * cross(c, d, b) < 0:
        return 0.0
    return min(point_segment_distance(a, c, d), point_segment_distance(b, c, d),
               point_segment_distance(c, a, b), point_segment_distance(d, a, b))


def inside(p, poly):
    return any(a - 1e-9 <= p[0] <= b + 1e-9 for a, b in polygon_intervals(poly, p[1]))


def load_contours():
    data = json.loads(SNAPSHOT.read_text())
    scale = WIDTH / 400
    contours = [[((x - 200) * scale, (y - 200) * scale) for x, y in poly]
                for poly in data['contours']]
    assert len(contours) == 2 and all(len(p) == 16 for p in contours)
    return data, contours


def hatch(contours):
    result = []
    for island, poly in enumerate(contours):
        for row in range(math.ceil(WIDTH / STEP)):
            y = round(-WIDTH / 2 + STEP / 2 + row * STEP, 4)
            raw = polygon_intervals(poly, y)
            forbidden = merge([interval for a, b in edges(poly)
                               if (interval := capsule_interval(a, b, RADIUS + MARGIN, y))])
            intervals = subtract(raw, forbidden)
            if row % 2:
                intervals.reverse()
            for lo, hi in intervals:
                lo, hi = round(lo, 4), round(hi, 4)
                if hi - lo < 0.01:
                    continue
                a, b = ((hi, y), (lo, y)) if row % 2 else ((lo, y), (hi, y))
                result.append((island, a, b))
    return result


def source_for(chords):
    lines = [
        '(LUPUS DEMO - gefuellte Konturen aus Lupus REV3.dxf)',
        '(Nur Vorschau - keine freigegebenen Fraesparameter)',
        '(80 x 80 mm mittig - Werkzeug D1 - Raster 0.6 mm)',
        '(Eine Lage Z-0.2 - Freistellen Z2 zwischen allen Bahnen)',
        '(Augen ausgespart - kleine Spitzen bleiben Restmaterial)',
        '(Keine Spindel- oder Kuehlungseinschaltung)',
        'G21 G90 G17 G94', 'G0 Z2',
    ]
    current_island = None
    for island, a, b in chords:
        if current_island != island:
            lines.append(f'(Logohaelfte {island + 1})')
            current_island = island
        lines.extend((f'G0 X{a[0]:.4f} Y{a[1]:.4f}',
                      'G1 Z-0.2 F60',
                      f'G1 X{b[0]:.4f} Y{b[1]:.4f} F180',
                      'G0 Z2'))
    lines.extend(('G0 X0 Y0', 'M2'))
    return '\n'.join(lines) + '\n'


def area(poly):
    return abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in edges(poly))) / 2


def swept_area(chords, dy=0.02):
    # Midpoint integration of the exact union of all horizontal cutter
    # capsules. Quantified estimate of raster coverage, not an exact area.
    low = min(a[1] for _, a, _ in chords) - RADIUS
    high = max(a[1] for _, a, _ in chords) + RADIUS
    count = math.ceil((high - low) / dy)
    dy = (high - low) / count
    total = 0
    for i in range(count):
        y = low + (i + 0.5) * dy
        intervals = []
        for _, a, b in chords:
            if abs(y - a[1]) <= RADIUS:
                half = math.sqrt(max(0, RADIUS ** 2 - (y - a[1]) ** 2))
                intervals.append((min(a[0], b[0]) - half, max(a[0], b[0]) + half))
        total += sum(b - a for a, b in merge(intervals)) * dy
    return total


def verify(source, contours, chords, compiler):
    request = {'action': 'program_compile', 'data': {'source': source}}
    reply = subprocess.run([str(compiler)], input=json.dumps(request) + '\n',
                           text=True, capture_output=True, check=True, timeout=30)
    result = json.loads(reply.stdout)
    if not result.get('ok'):
        raise ValueError(result.get('error', 'C compiler rejected the generated source'))
    preview = result['result']['preview']
    instructions = preview['blocks']
    moves = [block for block in instructions if block['type'] in ('line', 'arc')]
    segments = preview['segments']
    assert len(instructions) <= 4000
    assert len(segments) <= 20000
    assert len(source.encode()) <= 131072
    assert not any(i['type'] in ('spindle', 'coolant') and i['enabled'] for i in instructions)
    clearance = math.inf
    for island, a, b in chords:
        poly = contours[island]
        assert inside(a, poly) and inside(b, poly)
        distance = min(segment_distance(a, b, c, d) for c, d in edges(poly))
        assert distance >= RADIUS, ('Cutter crosses boundary', distance, a, b)
        clearance = min(clearance, distance)
    horizontal_cuts = 0
    for move in moves:
        assert move['type'] == 'line'
        start, end = move['start'], move['end']
        if move['rapid'] and start[:2] != end[:2]:
            assert start[2] == SAFE_Z and end[2] == SAFE_Z
        if not move['rapid'] and start[2] == DEPTH and end[2] == DEPTH:
            horizontal_cuts += 1
    assert horizontal_cuts == len(chords)
    logo_area = sum(map(area, contours))
    covered = swept_area(chords)
    return {'contours': len(contours), 'contour_edges': sum(map(len, contours)),
            'width_mm': WIDTH, 'tool_diameter_mm': RADIUS * 2, 'stepover_mm': STEP,
            'depth_mm': DEPTH, 'clearance_z_mm': SAFE_Z,
            'raster_chords': len(chords), 'gcode_instructions': len(instructions),
            'sampled_segments_2mm': len(segments), 'source_bytes': len(source.encode()),
            'min_cutter_centre_boundary_distance_mm': round(clearance, 8),
            'logo_area_mm2': round(logo_area, 6),
            'estimated_swept_area_mm2': round(covered, 6),
            'estimated_remaining_area_mm2': round(logo_area - covered, 6),
            'estimated_coverage_percent': round(covered / logo_area * 100, 3),
            'area_estimate_integration_dy_mm': 0.02,
            'bounds': [preview['bounds']['low'], preview['bounds']['high']],
            'nc_sha256': hashlib.sha256(source.encode()).hexdigest()}


def svg_evidence(contours, chords):
    # Code-native vector evidence: grey source shape and actual cutter sweep.
    paths = ['M' + ' '.join(f'{x:.4f},{y:.4f}' for x, y in p) + 'Z' for p in contours]
    cuts = ''.join(f'<path d="M{a[0]},{a[1]} L{b[0]},{b[1]}"/>' for _, a, b in chords)
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="-44 -44 88 88">'
            '<rect x="-44" y="-44" width="88" height="88" fill="#000"/>'
            '<g transform="scale(1,-1)">'
            + ''.join(f'<path d="{d}" fill="#294021"/>' for d in paths)
            + '<g fill="none" stroke="#71ef45" stroke-width="1" stroke-linecap="round">'
            + cuts + '</g></g></svg>\n')


def update_frontend(path, source):
    text = path.read_text()
    block = ('// BEGIN GENERATED LUPUS DEMO\n'
             '  const DEMO_SOURCE=' + json.dumps(source, ensure_ascii=True) + ';\n'
             '  // END GENERATED LUPUS DEMO')
    updated, count = re.subn(r'// BEGIN GENERATED LUPUS DEMO\n.*?// END GENERATED LUPUS DEMO',
                            lambda _: block, text, count=1, flags=re.S)
    if count != 1:
        raise ValueError('Exactly one generated frontend block required')
    path.write_text(updated)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Validate reproducibility without writing')
    parser.add_argument('--compiler', type=Path, default=ROOT / 'build/program-cli',
                        help='Pure C compiler CLI built by make host-tools')
    parser.add_argument('--frontend', type=Path, help='Update an explicit generated DEMO_SOURCE block')
    args = parser.parse_args()
    data, contours = load_contours()
    chords = hatch(contours)
    source = source_for(chords)
    report = verify(source, contours, chords, args.compiler)
    report['original_dxf_sha256'] = data['source_sha256']
    evidence = ROOT / 'build/programs/lupus-demo'
    if args.check:
        assert OUTPUT.read_text() == source, 'Checked-in NC differs from generator'
    else:
        OUTPUT.write_text(source)
        evidence.mkdir(parents=True, exist_ok=True)
        (evidence / 'geometry-check.json').write_text(json.dumps(report, indent=2) + '\n')
        (evidence / 'cutter-sweep.svg').write_text(svg_evidence(contours, chords))
    if args.frontend:
        if args.check:
            text = args.frontend.read_text()
            match = re.search(r'const DEMO_SOURCE=("(?:[^"\\]|\\.)*");', text)
            assert match and json.loads(match.group(1)) == source
        else:
            update_frontend(args.frontend, source)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
