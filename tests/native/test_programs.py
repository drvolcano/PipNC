#!/usr/bin/env python3
"""Hardware-free native program regressions; Python standard library only.

Build the independent CLI from the repository root:
  cc -std=c11 -O2 -Wall -Wextra -Werror src/backend/programs.c \
    tests/native/program_oracle_cli.c -lcjson -lcrypto -lm -o /tmp/program-cli
  python3 tests/native/test_programs.py --command /tmp/program-cli

--command may also be an SSH command. No Python production backend, historical
test suite, server, EtherCAT master, or hardware is loaded by this runner.
"""
from __future__ import annotations

import argparse
from copy import deepcopy
import json
import math
from pathlib import Path
import re
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / 'tests/native/fixtures/programs.jsonl'


def difference(expected, actual, path=''):
    if isinstance(expected, dict):
        if not isinstance(actual, dict) or expected.keys() != actual.keys():
            return f'{path}: object keys differ'
        for key, value in expected.items():
            error = difference(value, actual[key], path + '/' + key)
            if error:
                return error
    elif isinstance(expected, list):
        if not isinstance(actual, list) or len(expected) != len(actual):
            return f'{path}: array lengths differ'
        for index, (left, right) in enumerate(zip(expected, actual)):
            error = difference(left, right, path + f'/{index}')
            if error:
                return error
    elif isinstance(expected, (int, float)) and not isinstance(expected, bool):
        if (not isinstance(actual, (int, float)) or isinstance(actual, bool)
                or not math.isfinite(actual)
                or not math.isclose(expected, actual, rel_tol=1e-7, abs_tol=1e-7)):
            return f'{path}: expected {expected!r}, received {actual!r}'
    elif type(expected) is not type(actual) or expected != actual:
        return f'{path}: expected {expected!r}, received {actual!r}'
    return None


def load_cases():
    rows = [json.loads(line) for line in FIXTURES.read_text().splitlines() if line.strip()]
    metadata, fixtures = rows[0], rows[1:]
    if metadata['schema'] != 1:
        raise ValueError('Unsupported program fixture schema.')
    for case in fixtures:
        context = metadata['contexts'].get(case.pop('context', ''), {})
        case['query'] = context | case['query']
    return fixtures


def document_key(reply):
    try:
        key = reply['result']['preview']['document_key']
    except (KeyError, TypeError):
        return None
    return key if isinstance(key, str) and re.fullmatch(r'[0-9a-f]{64}', key) else None


def run(command, timeout):
    cases = load_cases()
    # These two retired-compiler rejections are now positive, independently
    # sampled cases in test_program_planes.py. Preserve the historical fixture.
    superseded = {'reject-non-XY-plane', 'reject-Z-local-offset'}
    cases = [case for case in cases if case['name'] not in superseded]
    for case in cases:
        if case['name'] == 'reject-expanded-instruction-quota':
            case['query']['data']['source'] = (
                'M98 P1 L1000\nM2\nO1\n' +
                ''.join(f'G1 X{k} F100\n' for k in range(1, 10)) + 'M99')
    fixture_count = len(cases)
    # Independent public quota boundaries; neither query is read from old code.
    for name, source in (
        ('reject-source-over-512-KiB', '(' + 'x' * 524287 + ')'),
        ('reject-source-over-8192-blocks', 'G90\n' * 8193),
    ):
        cases.append(dict(name=name, query=dict(action='program_compile', data=dict(source=source)),
                          expected=dict(ok=False)))
    # Hashes intentionally differ from the retired compiler. Test their actual
    # cache contract: well formed, repeatable, and sensitive to timing profile.
    base_index = next(i for i, case in enumerate(cases)
                      if case['query']['action'] == 'program_compile' and case['expected']['ok'])
    duplicate_index = len(cases)
    cases.append(deepcopy(cases[base_index]))
    cases[-1]['name'] = 'document-key-repeatability'
    changed_index = len(cases)
    changed = deepcopy(cases[base_index])
    changed['name'] = 'document-key-profile-sensitivity'
    changed['query']['profile']['acceleration'] += 1
    changed['expected'] = None
    cases.append(changed)
    payload = ''.join(json.dumps(case['query'], allow_nan=False) + '\n' for case in cases)
    peer = subprocess.run(shlex.split(command), input=payload, capture_output=True,
                          text=True, timeout=timeout)
    if peer.returncode:
        raise RuntimeError(f'Native program CLI exited {peer.returncode}: {peer.stderr[:2000]}')
    lines = peer.stdout.splitlines()
    if len(lines) != len(cases):
        raise RuntimeError(f'Native CLI returned {len(lines)} replies for {len(cases)} requests.')
    replies = [json.loads(line) for line in lines]
    failures = []
    for case, reply in zip(cases, replies):
        expected = case['expected']
        if not isinstance(reply, dict) or not isinstance(reply.get('ok'), bool):
            error = 'Malformed CLI response.'
        elif expected is None:
            error = None if reply['ok'] and document_key(reply) else 'Missing changed-profile result/key.'
        elif not expected['ok']:
            error = ('Rejected input was accepted.' if reply['ok'] else
                     None if isinstance(reply.get('error'), str) and reply['error'] else 'Missing error text.')
        elif not reply['ok']:
            error = 'Valid input rejected: ' + str(reply.get('error'))
        else:
            actual = deepcopy(reply.get('result'))
            if case['query']['action'] != 'sample':
                if not document_key(reply):
                    failures.append((case['name'], 'Invalid document_key.'))
                if isinstance(actual, dict) and isinstance(actual.get('preview'), dict):
                    actual['preview'].pop('document_key', None)
            error = difference(expected['result'], actual)
        if error:
            failures.append((case['name'], error))
    if document_key(replies[base_index]) != document_key(replies[duplicate_index]):
        failures.append(('document-key-repeatability', 'Identical requests produced different keys.'))
    if document_key(replies[base_index]) == document_key(replies[changed_index]):
        failures.append(('document-key-profile-sensitivity', 'Timing-profile change did not change the key.'))
    report = dict(fixture_requests=fixture_count,
                  superseded_rejections=len(superseded),
                  accepted=sum(case['expected']['ok'] for case in cases[:fixture_count]),
                  rejected=sum(not case['expected']['ok'] for case in cases[:fixture_count]),
                  trajectory_samples=sum(case['query']['action'] == 'sample' for case in cases[:fixture_count]),
                  boundary_requests=2, document_key_checks=3, differences=len(failures))
    return report, failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--command', required=True)
    parser.add_argument('--timeout', type=float, default=90.)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    try:
        report, failures = run(args.command, args.timeout)
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print(str(exc), file=sys.stderr)
        return 1
    print(json.dumps(report, indent=2))
    for name, reason in failures[:20]:
        print(name + ': ' + reason, file=sys.stderr)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + '\n')
    return int(bool(failures))


if __name__ == '__main__':
    raise SystemExit(main())
