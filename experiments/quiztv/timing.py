"""Measure nonempty Vulkan batch presents in a Quiz TV smoke log."""
import argparse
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


def metrics(stamps, start, stop):
    if start < stamps[0]-1 or stop > stamps[-1]+1 or start >= stop:
        raise ValueError("Requested range outside measured frames")
    spans = sorted((b-a)*1000 for a,b in zip(stamps, stamps[1:])
                   if start <= a and b <= stop)
    if not spans:
        raise ValueError("No complete frames in range")
    mean = sum(spans)/len(spans)
    return len(spans), 1000/mean, mean, spans[math.ceil(.95*len(spans))-1], spans[-1]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("ranges", nargs="+", help="start-stop in renderer seconds")
    args = parser.parse_args()
    stamps = times(args.log.read_text(errors="replace"))
    print("seconds     intervals    FPS   mean_ms    p95_ms    max_ms")
    for item in args.ranges:
        values = metrics(stamps, *map(float, item.split("-")))
        print(f"{item:12s} %8d %7.2f %9.2f %9.2f %9.2f" % values)
