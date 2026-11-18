# Native program regression fixtures

`programs.jsonl` contains 168 fixed development references: 98 complete compiler,
generator or rejected-input results and 70 independent trajectory samples.
The first line holds schema, shared request contexts and provenance. Each later
line is one named request and its expected response.

The expected values were captured from the previously verified Python reference
compiler before its removal. The metadata records the capture commit and SHA256
of its program modules; Git history retains that implementation. No old backend
code is included or imported by these tests. Fixtures must not be regenerated
from the C implementation under test.

Coverage includes analytic G41/G42 line/arc and arc/arc joins, tangent circle
entries/departures, adjacent-contour clearance rejection, inches and incremental
modes, G52 offsets, nested/repeated subroutines and invalid call graphs, tool
events/revisions, clockwise/counterclockwise arcs and helices, rotated repeated
rounded-pocket generation in clear/contour mode, preview geometry and mappings,
bounds, timing, and UTF-8 labels. Trajectory samples cover acceleration, cruise,
deceleration, triangular short moves, rapid, arcs/helices, dwell and events.

Complete result objects are compared with numeric tolerance 1e-7; German error
wording is retained as reference context but only rejection and nonempty error
text are required. The C compiler intentionally has its own `document_key` hash.
The runner separately checks its format, repeatability and profile sensitivity,
and adds source-size/block-count quota cases.

From the repository root:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror src/backend/programs.c \
  tests/native/program_oracle_cli.c -lcjson -lcrypto -lm -o /tmp/program-cli
python3 tests/native/test_programs.py --command /tmp/program-cli
```

The runner uses only Python's standard library and may call an SSH-hosted test
binary via `--command`. Both the runner and CLI are development tools. They do
not open services, an EtherCAT master, or hardware, and are not runtime needs.
