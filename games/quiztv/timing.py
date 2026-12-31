"""Measure nonempty Vulkan batch presents in a Quiz TV smoke log."""
import argparse
from bisect import bisect_left, bisect_right
import math
import re
from pathlib import Path
from statistics import median


def times(log):
    stamps, epochs = [], []
    for line in log.splitlines():
        stamp = re.search(r"\[quiztv-frame\] (\d+)", line)
        if stamp:
            stamps.append(int(stamp[1]) / 1e9)
        capture = re.search(r"frame dump complete .*elapsed_ms=([\d.]+)", line)
        if stamps and capture:
            epochs.append(stamps[-1] - float(capture[1])/1000)
    if len(stamps) < 2 or any(a >= b for a, b in zip(stamps, stamps[1:])):
        raise ValueError("Need increasing timestamps from a -Vulkan -FrameTimes run")
    # Sampling occurs just after the draw batch. Align to the renderer clock
    # when available, otherwise start at the first nonempty batch.
    start = median(epochs) if epochs else stamps[0]
    return [t-start for t in stamps]


WAIT_FIELDS = ("fence_subset_ms", "copy_wait_ms", "window_wait_ms", "acquire_ms")


def waits(log, start, stop):
    """Approximate phase boundaries using complete Vulkan profiler epochs."""
    elapsed = duration = 0
    totals = [0.0] * len(WAIT_FIELDS)
    for line in log.splitlines():
        if "[RSX vulkan] perf dt_ms=" not in line:
            continue
        row = dict(re.findall(r"(\w+)=([0-9.]+)", line))
        dt = float(row["dt_ms"]) / 1000
        if start <= elapsed and elapsed + dt <= stop:
            duration += dt
            for i, key in enumerate(WAIT_FIELDS):
                totals[i] += float(row[key])
        elapsed += dt
    if duration:
        return [v / duration for v in totals]


def clock(log, start, stop):
    """Report CPU wall time on the RSX thread. The window worker overlaps it."""
    elapsed = 0
    totals = [0.0] * 6
    fields = ("idle", "fifo", "display", "waits", "drains", "frames")
    for line in log.splitlines():
        if "[tv-clock] dt=" not in line:
            continue
        row = dict(re.findall(r"(\w+)=([0-9.]+)", line))
        dt = float(row["dt"]) / 1000
        if start <= elapsed and elapsed + dt <= stop:
            for i, key in enumerate(fields):
                totals[i] += float(row[key])
        elapsed += dt
    if totals[-1]:
        return [v / totals[-1] for v in totals[:-1]]


def park_counts(log, start, stop, marker, fields):
    """Match publication counters with the preceding complete clock epoch."""
    elapsed = frames = pending = 0
    totals = [0] * len(fields)
    for line in log.splitlines():
        if "[tv-clock] dt=" in line:
            row = dict(re.findall(r"(\w+)=([0-9.]+)", line))
            dt = float(row["dt"]) / 1000
            pending = int(row["frames"]) if start <= elapsed and elapsed + dt <= stop else 0
            elapsed += dt
        elif pending and marker in line:
            row = dict(re.findall(r"(\w+)=(\d+)", line))
            frames += pending
            for i, key in enumerate(fields):
                totals[i] += int(row[key])
            pending = 0
    if frames:
        return [v / frames for v in totals]


def park_signals(log, start, stop):
    counts = park_counts(log, start, stop, "[tv-dma] park_signals=", ["park_signals"])
    if counts:
        return counts[0]


def job_phases(log, start, stop):
    """Approximate phase costs from per-worker one-second job summaries.

    Bin by report time on the nearest preceding renderer epoch. Use the
    SDK's higher precision total average, since phases round to milliseconds.
    Worker times overlap and cannot be summed into frame latency.
    """
    elapsed = 0
    totals = {}
    for line in log.splitlines():
        if "[tv-clock] dt=" in line:
            elapsed += float(line.split("dt=")[1].split()[0]) / 1000
        if "[jobphase]" not in line or not start <= elapsed < stop:
            continue
        row = dict(re.findall(r"(\w+)=([0-9.]+)", line))
        image, n = int(row["image"]), int(row["n"])
        values = totals.setdefault(image, [0, 0, 0, 0, 0])
        values[0] += n
        for i, key in enumerate(("setup", "run", "post"), 1):
            values[i] += float(row[key])*1e6
        values[4] += float(row["average"])*n
    return {image: (n, *(value/n for value in times))
            for image, (n, *times) in sorted(totals.items()) if n}


def pacing(stamps, start, stop):
    """Count complete one-second windows, including windows with zero presents."""
    first = math.ceil(max(start, stamps[0]))
    last = math.floor(min(stop, stamps[-1]))
    counts = [bisect_left(stamps, second+1) - bisect_left(stamps, second)
              for second in range(first, last)]
    if counts:
        slow = sum(b-a > 1/30 for a, b in zip(stamps, stamps[1:]) if start <= a and b <= stop)
        return min(counts), median(counts), max(counts), slow


def intervals_ms(stamps, start, stop):
    if start < stamps[0]-1 or stop > stamps[-1]+1 or start >= stop:
        raise ValueError("Requested range outside measured frames")
    spans = sorted((b-a)*1000 for a,b in zip(stamps, stamps[1:])
                   if start <= a and b <= stop)
    if not spans:
        raise ValueError("No complete frames in range")
    return spans


def metrics(stamps, start, stop):
    spans = intervals_ms(stamps, start, stop)
    mean = sum(spans)/len(spans)
    return len(spans), 1000/mean, mean, spans[math.ceil(.95*len(spans))-1], spans[-1]


def budget(stamps, start, stop, target):
    if not math.isfinite(target) or target <= 0:
        raise ValueError("Target FPS must be finite and positive")
    spans = intervals_ms(stamps, start, stop)
    limit = 1000/target
    # Allow for rounding when subtracting timestamps in seconds.
    within = bisect_right(spans, limit + 1e-6)
    return sum(spans)/len(spans)-limit, spans[math.ceil(.99*len(spans))-1], within


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("ranges", nargs="+", help="start-stop in renderer seconds")
    parser.add_argument("--waits", action="store_true", help="print per-second GPU wait counters")
    parser.add_argument("--target-fps", type=float, help="compare frame intervals with a target FPS")
    args = parser.parse_args()
    log = args.log.read_text(errors="replace")
    # A live runner may have flushed only the first digits of a timestamp.
    if not log.endswith("\n"):
        log = log.rpartition("\n")[0]
    stamps = times(log)
    print("seconds     intervals    FPS   mean_ms    p95_ms    max_ms")
    for item in args.ranges:
        values = metrics(stamps, *map(float, item.split("-")))
        print(f"{item:12s} %8d %7.2f %9.2f %9.2f %9.2f" % values)
    if args.target_fps is not None:
        print(f"seconds     mean_minus_budget_ms    p99_ms  frames_within_{args.target_fps:g}fps_budget")
        for item in args.ranges:
            row = budget(stamps, *map(float, item.split("-")), args.target_fps)
            print(f"{item:12s} %19.2f %9.2f %9d" % row)
    if args.waits:
        print("seconds     min_FPS median_FPS max_FPS (1s bins) frames_over_33.33ms")
        for item in args.ranges:
            row = pacing(stamps, *map(float, item.split("-")))
            if row:
                print(f"{item:12s} %7d %10.1f %7d %29d" % row)
        print("ms/s         fence    copy  window acquire (may overlap)")
        for item in args.ranges:
            row = waits(log, *map(float, item.split("-")))
            if row:
                print(f"{item:12s}" + "".join(f"{n:7.2f}" for n in row))

    if "[tv-clock] dt=" in log:
        print("per flip       idle_ms  fifo_ms  present_ms   waits  drains")
        for item in args.ranges:
            row = clock(log, *map(float, item.split("-")))
            if row:
                print(f"{item:12s}" + "".join(f"{n:9.3f}" for n in row))

    if "[tv-dma] park_signals=" in log:
        print("DMA park signals per flip")
        for item in args.ranges:
            value = park_signals(log, *map(float, item.split("-")))
            if value is not None:
                print(f"{item:12s} {value:8.3f}")

    if "[tv-park] checked=" in log:
        fields = ["checked", "changed"]
        if any("[tv-park]" in line and "armed=" in line for line in log.splitlines()):
            fields.append("armed")
        print("per flip       parked  changed" + ("    armed" if len(fields) == 3 else ""))
        for item in args.ranges:
            row = park_counts(log, *map(float, item.split("-")), "[tv-park]", fields)
            if row:
                print(f"{item:12s}" + "".join(f"{n:9.3f}" for n in row))

    if "[jobphase]" in log:
        print("Approximate worker times per job (us)")
        print("seconds      image     count    setup      run     post    total")
        for item in args.ranges:
            for image, row in job_phases(log, *map(float, item.split("-"))).items():
                n, *costs = row
                print(f"{item:12s} {image:5d} {n:9d}" + "".join(f"{v:9.2f}" for v in costs))
