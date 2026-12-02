#!/usr/bin/env python3
"""Recompute from saved, local native logs only. Does not collect anything."""
import csv
import hashlib
import io
import json
from pathlib import Path
import re
import sys

ROOT=Path(__file__).resolve().parents[4]
OUT=ROOT/'artifacts/ziyi-hakios/camera/perf-v1'


def main():
    build=sys.argv[1] if len(sys.argv)>1 else 'build-v4'
    assert re.fullmatch('build-[A-Za-z0-9_-]+',build)
    inputs={};excerpts=[]
    def read(rel):
        data=(ROOT/rel).read_bytes();inputs[rel]=hashlib.sha256(data).hexdigest()
        return data.decode('utf-8','replace').split('\n') # same line numbers as rg -a -n
    runs=[]
    for name in ('dazz-native-metal-v3','dazz-live-v2'):
        rel=f'artifacts/ziyi-hakios/{name}/native-usb.log';lines=read(rel)
        intervals=[];previous=None;photos=[];stills=[];shapes=[];stops=[]
        for i,line in enumerate(lines,1):
            if 'DAZZTRACE PHOTOS transaction CALLBACK' in line:
                photos.append(dict(line=i,text=line));excerpts.append(f'{rel}:{i}: {line}')
            if 'hakios: camera: StillImage:' in line and 'made of every pixel' in line:
                ms=re.search(r'in (\d+) ms',line)
                stills.append(dict(line=i,render_ms=int(ms[1])));excerpts.append(f'{rel}:{i}: {line}')
            if 'PrimaryScaler: the first picture given' in line:
                shapes.append(dict(line=i,text=line));excerpts.append(f'{rel}:{i}: {line}')
            if not line.startswith('['):continue # raw console + timestamped replay are duplicates
            tm=re.match(r'\[\s*(\d+)\.(\d{6})\]: (.*)',line)
            if not tm:continue # do not silently parse the older logger's 7-digit fraction as seconds
            t=int(tm[1])*1000000+int(tm[2]);message=tm[3]
            if message.startswith('ziyi-stream: start '):previous=None
            if message.startswith('ziyi-stream: stop '):
                stops.append(dict(line=i,text=message));previous=None
            m=re.match(r'ziyi-stream: (?:frame (\d+) .*|first frame .*)fll=(\d+)',message)
            if not m:continue
            frame=int(m[1] or 1);fll=int(m[2]);excerpts.append(f'{rel}:{i}: {line}')
            if previous:
                pf,pt,pl,pi=previous
                if frame>pf and t>pt and fll==pl:
                    dt=(t-pt)/(frame-pf)
                    intervals.append(dict(from_line=pi,to_line=i,frames=frame-pf,elapsed_us=t-pt,
                        average_completion_interval_us=dt,fll=fll,nominal_sensor_period_us=fll*4921/1000,
                        sensor_periods_per_completion=dt/(fll*4921/1000),capture_fps=1e6/dt))
            previous=(frame,t,fll,i)
        runs.append(dict(name=name,intervals=intervals,photo_callbacks=photos,stills=stills,preview_shapes=shapes,stops=stops))
    single='artifacts/ziyi-hakios/camera/frame-v5/native-usb.log';lines=read(single);done=None;halt=None
    for i,line in enumerate(lines,1):
        tm=re.match(r'\[\s*(\d+\.\d{6})\]: ziyi-frame: (.*)',line)
        if not tm:continue
        if tm[2].startswith('done='):done=float(tm[1]);excerpts.append(f'{single}:{i}: {line}')
        if tm[2].startswith('RDI0 halted='):halt=float(tm[1]);excerpts.append(f'{single}:{i}: {line}')
    assert done is not None and halt is not None
    deployed='artifacts/ziyi-hakios/dazz-native-metal-v3/ram-tree/lib/libhakios.media.dylib'
    prebuilt='sources/hakios/prebuilt/userland/libhakios.media.dylib'
    for rel in (deployed,prebuilt): inputs[rel]=hashlib.sha256((ROOT/rel).read_bytes()).hexdigest()
    assert inputs[deployed]==inputs[prebuilt]
    proof='artifacts/ziyi-hakios/overnight-20261031/integrated-source-0435/bsd/dev/ziyi_camera_stream.inc'
    current='ports/ziyi-hakios/camera/stream/ziyi_camera_stream.inc'
    for rel in (proof,current):inputs[rel]=hashlib.sha256((ROOT/rel).read_bytes()).hexdigest()
    assert inputs[proof]==inputs[current]
    refs='artifacts/ziyi-hakios/camera/capture/reference'
    for item in json.loads((ROOT/refs/'source-files.json').read_text()):
        if Path(item['path']).name in ('cam_ife_csid_hw_ver1.c','cam_ife_csid_lite480.h','cam_vfe_bus_ver3.c'):
            p=ROOT/refs/'micode'/item['path'];assert hashlib.sha256(p.read_bytes()).hexdigest()==item['sha256']
            inputs[str(p.relative_to(ROOT))]=item['sha256']
    bench=(OUT/build/'logs/host-isp-bench.txt').read_text()
    records=list(csv.DictReader(io.StringIO(bench)))
    report=dict(status='HOST_ONLY_NATIVE_CANDIDATE_UNTESTED',inputs=inputs,runs=runs,
        nominal_sensor_period_ns=6772*4921,nominal_sensor_fps=1e9/(6772*4921),
        single_frame_done_log_to_halted_log_ms=(halt-done)*1000,
        single_frame_timing_limit='Includes intervening status logging and teardown entry; not a timed stream halt call',
        workload=dict(raw_payload_bytes=2560*1536,raw_copy_bytes_with_header=2560*1536+120,
            cache_lines_64b=2560*1536//64,measurement_cells=256*192,
            preview_output_pixels=1504*1128,preview_bgra_bytes=1504*1128*4,
            source_cell_grid=[1024,768],cell_calls_per_upscaled_preview=1504*1128*4,
            raw_values_per_upscaled_preview=1504*1128*4*4,
            still_output_pixels=4032*3024,still_nv12_bytes=4032*3024*3//2),
        host_cpu=(OUT/build/'logs/host-description.txt').read_text().strip(),host_benchmark=records,
        native_preview_isp_ms=None,native_halt_split_ms=None,native_display_fps=None,
        changes_to_phone=0,continuous_dma_qualified=False)
    (OUT/'evidence.json').write_text(json.dumps(report,indent=2)+'\n')
    (OUT/'native-excerpts.txt').write_text('\n'.join(excerpts)+'\n')
    print(json.dumps({k:report[k] for k in ('nominal_sensor_period_ns','nominal_sensor_fps','single_frame_done_log_to_halted_log_ms','workload')},indent=2))


if __name__=='__main__':main()
