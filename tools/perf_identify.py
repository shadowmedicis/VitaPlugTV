#!/usr/bin/env python3
"""Lists the dumps of a folder that the pre-installed drivers identify (by CRC32) and that the core
emulates: "set<TAB>path<TAB>machine spec" per line. Used by scripts/vitaperf_suite.sh."""
import glob, os, sys, zlib
drv = {}
for f in glob.glob(os.path.join(os.path.dirname(__file__), "..", "drivers", "*.ini")):
    cur = None
    for l in open(f):
        l = l.strip()
        if l.startswith("["):
            cur = {"set": l[1:-1]}
            continue
        if cur is None or "=" not in l or l.startswith(";"):
            continue
        k, v = l.split("=", 1)
        cur[k] = v
        if k == "machine":
            drv[int(cur["crc"], 16)] = cur
for p in sorted(glob.glob(os.path.join(sys.argv[1], "*"))):
    if not os.path.isfile(p):
        continue
    e = drv.get(zlib.crc32(open(p, "rb").read()))
    if e and not e["machine"].startswith("unsupported"):
        print("%s\t%s\t%s" % (e["set"], p, e["machine"]))
