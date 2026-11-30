#!/usr/bin/env python3
"""Vita cost model: per-frame instruction / memory-access counts (QEMU plugin, ARM build of the core)
-> estimated milliseconds on the PS Vita (Cortex-A9 at 333 MHz, stock clocks).

    cycles = CPI * instructions     (CPI calibrated per phase on console logs, see CALIBRATION)

The counts are exact and deterministic; the conversion to milliseconds is an estimate. Compare
versions with the counts (instructions per frame), use the milliseconds for the 16.7 ms budget.
usage: model.py build-perf/NAME NAME"""
import os
import sys
import time

MHZ = 333.0
# Calibration from console logs (keep the history: refine when a new log comes):
#  0.2.3, jak_sith in game, steady windows: emulation 9.6-11.3 ms, drawing (one worker) 17.0-20.7 ms per frame.
#  Matched against this benchmark's averages for jak_sith (see build-perf/history.csv, "calibration" rows).
CALIBRATION = {"emu_cpi": 2.6, "draw_cpi": 2.6}
CAL_FILE = os.path.join(os.path.dirname(__file__), "calibration.txt")
if os.path.exists(CAL_FILE):
    for line in open(CAL_FILE):
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            CALIBRATION[k.strip()] = float(v)


def load(path):
    rows = [tuple(map(int, l.split())) for l in open(path) if l.strip() and not l.startswith(("F ", "P "))]
    return rows[1:]   # row 0: from process start to the first mark (loading)


def profile(path, total, top=12):
    funcs = []
    for l in open(path):
        if l.startswith("F "):
            _, n, sym = l.rstrip("\n").split(" ", 2)
            funcs.append((int(n), sym))
    funcs.sort(reverse=True)
    return [(sym, 100.0 * n / total) for n, sym in funcs[:top]]


def pct(v, p):
    s = sorted(v)
    return s[min(len(s) - 1, int(len(s) * p / 100))]


def main():
    base, name = sys.argv[1], sys.argv[2]
    emu = load(base + ".emu.txt")
    tot = load(base + ".draw.txt")
    n = min(len(emu), len(tot))
    ei = [emu[i][0] for i in range(n)]
    di = [max(0, tot[i][0] - emu[i][0]) for i in range(n)]
    em = [emu[i][1] for i in range(n)]
    ems = [i * CALIBRATION["emu_cpi"] / (MHZ * 1000) for i in ei]
    dms = [i * CALIBRATION["draw_cpi"] / (MHZ * 1000) for i in di]
    skip = 0 if "@" in name else min(120, n // 4)   # boot frames apart (none when starting from a state)
    e, d = ems[skip:], dms[skip:]
    over = sum(1 for x in e if x > 16.67)
    print(f"{name}: {n} frames (first {skip} not counted)")
    print(f"  emulation (core 0): {sum(ei[skip:]) / len(e) / 1e3:.0f} k instr/frame, {sum(em[skip:]) / len(e) / 1e3:.0f} k mem/frame"
          f" -> est. {sum(e) / len(e):.2f} ms avg, p95 {pct(e, 95):.2f}, max {max(e):.2f} ms; frames over 16.7 ms: {over} ({100 * over / len(e):.1f} %)")
    print(f"  drawing (cores 1+2): {sum(di[skip:]) / len(d) / 1e3:.0f} k instr/frame -> est. {sum(d) / len(d):.2f} ms avg, max {max(d):.2f} ms"
          f" (budget 33.3 ms with two workers)")
    tot_e = sum(sum(r) for r in [[x[0]] for x in load(base + ".emu.txt")]) or 1
    print("  emulation profile (share of ARM instructions):")
    for sym, p in profile(base + ".emu.txt", tot_e):
        print(f"    {p:5.1f} %  {sym}")
    print("  drawing profile (whole run, emulation included):")
    tot_d = sum(x[0] for x in load(base + ".draw.txt")) or 1
    for sym, p in profile(base + ".draw.txt", tot_d, 8):
        print(f"    {p:5.1f} %  {sym}")
    hist = os.path.join(os.path.dirname(base), "history.csv")
    new = not os.path.exists(hist)
    with open(hist, "a") as f:
        if new:
            f.write("date,name,frames,emu_kinstr_avg,emu_ms_avg,emu_ms_p95,emu_ms_max,over_budget_pct,draw_kinstr_avg,draw_ms_avg\n")
        f.write(f"{time.strftime('%Y-%m-%d %H:%M')},{name},{len(e)},{sum(ei[skip:]) / len(e) / 1e3:.1f},{sum(e) / len(e):.2f},"
                f"{pct(e, 95):.2f},{max(e):.2f},{100 * over / len(e):.1f},{sum(di[skip:]) / len(d) / 1e3:.1f},{sum(d) / len(d):.2f}\n")


if __name__ == "__main__":
    main()
