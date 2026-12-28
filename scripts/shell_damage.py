#!/usr/bin/env python3
"""Summarize a single-window Chromium JSON trace recorded with the viz category."""

import argparse
import json
import math
import re
import statistics
from collections import Counter


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=argparse.FileType("r", encoding="utf-8"))
    parser.add_argument("--start", type=float, default=0,
                        help="seconds from the first recorded root damage rectangle")
    parser.add_argument("--end", type=float, default=math.inf,
                        help="exclusive end in seconds from the same origin")
    args = parser.parse_args()
    if not 0 <= args.start < args.end:
        parser.error("expected 0 <= start < end")
    with args.trace:
        trace = json.load(args.trace)
    events = trace["traceEvents"]
    draws = [e for e in events if "root_damage_rect" in e.get("args", {})]
    if not draws:
        parser.error("missing root damage rectangles, record the viz category")
    origin = min(e["ts"] for e in draws)

    def selected(event):
        return args.start <= (event["ts"] - origin) / 1e6 < args.end

    rects = Counter()
    pixels = 0
    for event in draws:
        if selected(event):
            rect = event["args"]["root_damage_rect"]
            match = re.fullmatch(r"-?\d+,-?\d+ (\d+)x(\d+)", rect)
            if not match:
                parser.error("unexpected root damage rectangle format")
            rects[rect] += 1
            pixels += int(match[1]) * int(match[2])
    if not rects:
        parser.error("no draws in the selected interval")

    # A duration is either one complete event or a begin/end pair. Count
    # the start only, including when a swap spans the sampling boundary.
    swaps = Counter(e["name"] for e in events
                    if e.get("ph") in ("X", "B")
                    and e.get("name") in ("SoftwareRenderer::SwapBuffers",
                                          "SkiaRenderer::SwapBuffers")
                    and selected(e))
    for name, count in swaps.items():
        print(f"{name}  {count}")
    renderer = trace.get("metadata", {}).get("gpu-gl-renderer")
    if not renderer or renderer.lower() == "disabled":
        print("GL renderer unavailable")
    elif re.search("swiftshader|llvmpipe|softpipe|microsoft basic render", renderer, re.I):
        print("Software GL renderer detected")
    else:
        print("Check the active adapter and feature status in chrome://gpu")
    print(f"{rects.total()} draws, mean root damage {pixels / rects.total():,.0f} pixels")
    for rect, count in rects.most_common(5):
        print(f"{count:6}  {rect}")

    # Viz timestamps these events with presentation feedback. A swap can
    # return much earlier. Multiple frames may share one display timestamp.
    presented = sorted({e["ts"] for e in events
                        if e.get("name") == "Display::FrameDisplayed"
                        and e["ts"] > 0 and selected(e)})
    gaps = sorted((b - a) / 1000 for a, b in zip(presented, presented[1:]))
    if not gaps:
        print("Insufficient presentation feedback for frame intervals")
        return
    p95 = gaps[math.ceil(0.95 * len(gaps)) - 1]
    print(f"{len(gaps)} presentation intervals including idle time, "
          f"median {statistics.median(gaps):.2f} ms, p95 {p95:.2f} ms")


if __name__ == "__main__":
    main()
