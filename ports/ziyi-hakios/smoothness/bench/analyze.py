#!/usr/bin/env python3
"""Summarize existing HakiOS timestamps without dropping slow frames.

This reports CPU/GLES/presenter proxy timings, NOT photon or unique-panel FPS.
The benchmark markers bound the workload; the upstream frames.py convention
of dropping gaps over 100ms is deliberately not used for a stall benchmark.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path


def stats(values):
    s = sorted(values)
    if not s:
        return {"n": 0}
    def p(frac):
        return round(s[min(len(s)-1, int((len(s)-1)*frac))], 3)
    return {"n": len(s), "mean": round(sum(s)/len(s), 3),
            "p50": p(.5), "p95": p(.95), "p99": p(.99), "max": s[-1]}


def analyze(path, foreground=False):
    raw = Path(path).read_bytes()
    text = raw.decode("utf-8", "replace")
    # Console and the terminal kernel log can contain the same event twice.
    def events(pattern):
        return sorted(set(tuple(map(int, m)) for m in re.findall(pattern, text)))
    starts = events(r"SCROLLBENCH BEGIN t_us=(\d+) expected_ms=(\d+)")
    ends = events(r"SCROLLBENCH END t_us=(\d+) input_rc=(\d+)")
    result = {"source": str(path), "sha256": hashlib.sha256(raw).hexdigest(),
              "scope": "software pipeline; not unique visible panel updates or physical touch latency",
              "FD644": bool(re.search(r"created ES\d context:.*; FD644;", text)),
              "software_fallback": bool(re.search(r"created ES\d context:.*(?:softpipe|llvmpipe)", text)),
              "settings_foreground_verified": foreground or "SCROLLBENCH RESULT input=PASS settings_verified=1" in text,
              "log_dropped_notice": [l for l in text.splitlines() if "dropped" in l.lower() and "log" in l.lower()],
              "windows": []}
    swaps = dict(events(r"tl: s (\d+) at (\d+)"))
    shows = events(r"tl: v (\d+) ready (\d+) shown (\d+) done (\d+)")
    draws = events(r"tl: g (\d+) began (\d+) ended (\d+) (\d+)")
    reads = events(r"tl: i (\d+) posted (\d+) read (\d+) sent (\d+)")
    period_lines = sorted(set(re.findall(
        r"\[\s*([\d.]+)\]: MiniIOMobileFramebuffer: (\d+) frames in (\d+) ms \((\d+) a second\), (\d+) us each in the driver, after (\d+) us waiting for the GPU", text)))
    for start, expected_ms in starts:
        end_rc = next(((end, rc) for end, rc in ends if end > start), None)
        if end_rc is None:
            result["windows"].append({"start": start, "incomplete": True})
            continue
        end, rc = end_rc
        selected = sorted((s for s in shows if start <= s[3] <= end), key=lambda s: s[3])
        drawn = [s for s in draws if start <= s[2] <= end]
        input_reads = [s for s in reads if start <= s[1] <= s[3] <= end]
        gaps = [(b[3]-a[3])/1000 for a,b in zip(selected, selected[1:])]
        periods = []
        for stamp, count, ms, fps, copy, gpu in period_lines:
            finish = float(stamp)*1e6
            if start <= finish-int(ms)*1000 and finish <= end:
                periods.append({"ended_us": round(finish), "duration_ms": int(ms), "copies": int(count),
                                "copies_per_s": round(int(count)*1000/int(ms), 3),
                                "copy_average_us": int(copy), "GPU_wait_at_presenter_average_us": int(gpu)})
        result["windows"].append({
            "start_us": start, "end_us": end, "expected_ms": expected_ms, "input_rc": rc,
            "logged_presenter_frames": len(selected), "logged_gles_frames": len(drawn),
            "logged_presenter_frames_per_workload_second": round(len(selected)*1e6/(end-start), 3),
            "logged_trace_span_ms": (selected[-1][3]-selected[0][3])/1000 if len(selected)>1 else 0,
            "complete_driver_summary_periods_inside_workload": periods,
            "leading_unobserved_ms": (selected[0][3]-start)/1000 if selected else (end-start)/1000,
            "trailing_unobserved_ms": (end-selected[-1][3])/1000 if selected else (end-start)/1000,
            "presenter_interval_ms_ALL_gaps": stats(gaps),
            "gaps_over_34_5ms": sum(g>34.5 for g in gaps), "gaps_over_100ms": sum(g>100 for g in gaps),
            "cpu_draw_copy_ms": stats([(s[3]-s[2])/1000 for s in selected]),
            "presenter_pacing_ms": stats([(s[2]-s[1])/1000 for s in selected]),
            "queue_plus_fence_ms": stats([(s[1]-swaps[s[0]])/1000 for s in selected if s[0] in swaps and swaps[s[0]]<=s[1]]),
            "gles_begin_to_finish_ms_CPU_and_GPU": stats([(s[2]-s[1])/1000 for s in drawn]),
            "synthetic_input_post_to_read_ms": stats([(s[2]-s[1])/1000 for s in input_reads]),
            "synthetic_input_read_to_dispatch_ms": stats([(s[3]-s[2])/1000 for s in input_reads]),
        })
    reasons = []
    if not result["FD644"] or result["software_fallback"]:
        reasons.append("hardware GLES not exclusively established")
    if not result["settings_foreground_verified"]:
        reasons.append("Settings foreground not independently verified")
    if not starts or not ends:
        reasons.append("missing workload markers")
    if result["log_dropped_notice"]:
        reasons.append("log loss: proxy counts require independent coverage check")
    result["qualification"] = "UNQUALIFIED" if reasons else "PROXY_TIMINGS_ONLY"
    result["qualification_reasons"] = reasons
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("log")
    p.add_argument("--foreground-verified", action="store_true", help="use only with separate actual foreground evidence")
    a = p.parse_args()
    print(json.dumps(analyze(a.log, a.foreground_verified), indent=2))
