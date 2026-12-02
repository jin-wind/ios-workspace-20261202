#!/usr/bin/env python3
"""Read native USB text including NULs; count observed events, never infer panel FPS."""
import argparse
import hashlib
import json
from pathlib import Path
import re

def analyze(data):
    lines = data.decode('utf-8', 'replace').splitlines()
    def matches(pattern):
        return [{'line': i, 'text': s} for i, s in enumerate(lines, 1) if re.search(pattern, s)]
    windows = matches(r'MiniIOMobileFramebuffer: \d+ frames in ')
    queue_timeouts = [int(re.search(r'(\d+) gave up', r['text'])[1]) for r in windows]
    stats = matches(r'hakios-gl: after \d+ frames:')
    ds = {}
    for line in lines:
        m = re.search(r'ds: (wait|copy) (\d+) layer (\d+) sid (\d+) f (\d+)/(\d+) seed (\d+)/(\d+)', line)
        if m:
            phase, seq, layer, sid, f0, f1, s0, s1 = m.groups()
            ds.setdefault((seq, layer), {})[phase] = list(map(int, (sid, f0, f1, s0, s1)))
    changed_wait = changed_beat = changed_copy = 0
    for phase in ds.values():
        w, c = phase.get('wait'), phase.get('copy')
        if w: changed_wait += (w[1] != w[2] or w[3] != w[4])
        if c: changed_copy += (c[1] != c[2] or c[3] != c[4])
        if w and c: changed_beat += (w[2] != c[1] or w[4] != c[3])
    return {
        'sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data),
        'nul_bytes': data.count(b'\0'),
        'surface_gpu_wait_timeouts': matches(r'the GPU is not done with surface'),
        'reported_queue_timeouts': sum(queue_timeouts), 'display_stat_windows': windows,
        'gpu_no_answer_or_ring_full': matches(r'(?:HakiosGPU|adreno|gpu).*?(?:no answer|the ring is full)'),
        'GL_summaries_work_time_not_display_fps': stats,
        'unsupported_draw_path_lines_separate_issue': matches(r'a draw with no program'),
        'surface_layer_samples': len(ds),
        'metadata_changes_during_wait': changed_wait,
        'metadata_changes_between_wait_and_copy': changed_beat,
        'metadata_changes_during_copy': changed_copy,
        'diagnostic_failed_wait_frames': matches(r'ds: cpu .* failed [1-9]\d*'),
        'interpretation': [
            'Zero observed timeout messages is not proof every fence was current or every log survived the kernel ring.',
            'Metadata change can be read-only GPU access; stable metadata does not prove pixels immutable.',
            'CPU-copy completion and software timer are not DPU/DSI/panel completion.',
            'No tearing diagnosis is inferred from unsupported CA draws or GL work times.',
        ],
    }

if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('log', type=Path)
    args = p.parse_args()
    print(json.dumps(analyze(args.log.read_bytes()), indent=2))
