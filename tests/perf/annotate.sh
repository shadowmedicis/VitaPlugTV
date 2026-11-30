#!/usr/bin/env bash
# Hottest ARM instructions of one function, with their execution counts (Vita cost model, inside the perf
# container): tests/perf/annotate.sh BINARY PCS_FILE FUNCTION [TOP]
BIN=$1; PCS=$2; FN=$3; TOP=${4:-60}
arm-linux-gnueabihf-objdump -d --no-show-raw-insn "$BIN" | awk -v fn="<$FN>:" '$2==fn{on=1;next} /^$/{on=0} on' > /tmp/fn.s
grep '^P ' "$PCS" | awk '{print $2, $3}' > /tmp/pcs.txt
python3 - "$TOP" <<'PY'
import sys
cnt = {}
for l in open('/tmp/pcs.txt'):
    a, n = l.split(); cnt[int(a, 16)] = int(n)
rows = []
for l in open('/tmp/fn.s'):
    p = l.split(':', 1)
    try: a = int(p[0].strip(), 16)
    except ValueError: continue
    rows.append((cnt.get(a, 0), a, p[1].strip()))
tot = sum(r[0] for r in rows) or 1
print(f"total {tot} executions in function")
for n, a, ins in sorted(rows, reverse=True)[:int(sys.argv[1])]:
    print(f"{100*n/tot:5.2f}%  {a:08x}  {ins}")
PY
