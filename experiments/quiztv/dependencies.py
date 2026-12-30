"""Classify time between FIFO drains and overlap with SDK trace spans."""
from bisect import bisect_right
from collections import defaultdict
from pathlib import Path
import sys


def union(spans):
    result = []
    for a, b in sorted(spans):
        if b <= a:
            continue
        if result and result[-1][1] >= a:
            result[-1] = result[-1][0], max(result[-1][1], b)
        else:
            result.append((a, b))
    return result


def overlap(left, right):
    i = j = 0
    total = 0
    while i < len(left) and j < len(right):
        a, b = left[i]
        c, d = right[j]
        total += max(0, min(b, d) - max(a, c))
        if b <= d:
            i += 1
        else:
            j += 1
    return total


def report(path):
    events = defaultdict(list)
    with Path(path).open(encoding="utf-8", errors="replace") as stream:
        header = next(stream)
        if "dropped=0" not in header.split():
            raise ValueError("Check capture for dropped events")
        for line in stream:
            if not line[0].isdigit():
                continue
            kind, who, a, b, t, u = line.split()
            events[int(kind)].append((float(t), float(u), int(who), int(a,16), int(b,16)))
    flips = sorted(t for t, *_ in events[8])
    if len(flips) < 2 or not events[103]:
        raise ValueError("Need at least two FIFO flips and Quiz TV drain markers")
    lo, hi = flips[0], flips[-1]
    frames = len(flips)-1
    scale = 1000*frames
    print(f"{frames} complete flip intervals, {(hi-lo)/scale:.3f} ms/flip")
    puts = sorted(t for kind in (101,102) for t, *_ in events[kind])
    marks = {t: ("semaphore" if who == 1 else "park" if who == 2 else
                 "empty" if get == put else "pending")
             for t, _, who, get, put in events[103]}
    stamps = sorted(marks)
    gaps = defaultdict(list)
    drains = sorted(events[7])
    for (begin, end, *_), (start, *_) in zip(drains, drains[1:]):
        if not lo <= end < start <= hi:
            continue
        i = bisect_right(stamps, end)
        state = marks[stamps[i-1]] if i and stamps[i-1] >= begin else "unknown"
        if state == "empty":
            j = bisect_right(puts, end)
            if j < len(puts) and puts[j] < start:
                gaps["after PUT"].append((puts[j], start))
                start = puts[j]
        gaps[state].append((end, start))
    print("Gap classification (ms/flip)")
    for name, spans in gaps.items():
        print(f"{name:16} {sum(b-a for a,b in spans)/scale:7.3f}")
    idle = union(pair for spans in gaps.values() for pair in spans)
    totals = defaultdict(list)
    for k, rows in events.items():
        for t, u, who, a, b in rows:
            if u <= lo or t >= hi:
                continue
            if k == 15 and a == 0x373523D4:
                name = f"PPU {who} cellSpursEventFlagWait"
            elif k in (1,2,15):
                name = f"PPU {who} kind {k} LR {b:08x}"
            elif k == 16:
                name = f"job {a}"
            elif k in (5,7,18,19,20,21,23,24):
                name = {5:"semaphore",7:"FIFO",18:"JTS",19:"guard",20:"pool",
                        21:"list",23:"pool ready",24:"pool join"}[k]
            else:
                continue
            totals[name].append((max(t,lo), min(u,hi)))
    print("Elapsed, all gaps, empty before PUT, park (ms/flip, rows can overlap)")
    stats = []
    for name, spans in totals.items():
        merged = union(spans)
        stats.append((overlap(merged, idle)/scale, sum(b-a for a,b in merged)/scale,
                      name, overlap(merged, gaps["empty"])/scale, overlap(merged, gaps["park"])/scale))
    for blocked, elapsed, name, empty, park in sorted(stats, reverse=True):
        if elapsed >= .1:
            print(f"{name:34} {elapsed:7.3f} {blocked:7.3f} {empty:7.3f} {park:7.3f}")
    for kind, label in ((101, "PPU PUT"), (102, "SPU PUT"), (104, "park wake")):
        print(label, sum(lo <= t < hi for t, *_ in events[kind]))
    workers = defaultdict(set)
    for t, _, who, image, _ in events[16]:
        if lo <= t < hi:
            workers[image].add(who)
    print("Distinct threads per job image", {k: len(v) for k,v in sorted(workers.items())})


if __name__ == "__main__":
    report(sys.argv[1])
