#!/usr/bin/env python3
"""Read a main-collected native log. Missing/partial/flipped output is never PASS."""
import re
import sys
from pathlib import Path

def verify(text):
    lines=[line[line.index('NV12_PROBE '):] for line in text.splitlines() if 'NV12_PROBE ' in line]
    def rows(prefix):return sorted(set(line for line in lines if line.startswith(prefix)))
    assert rows('NV12_PROBE BEGIN ') and any('class=NativeBridgeMetalDevice' in x and 'Adreno' in x for x in rows('NV12_PROBE BEGIN ')), 'missing actual device'
    assert rows('NV12_PROBE SUMMARY ')==['NV12_PROBE SUMMARY cases=6 expected=6 failed=0 result=PASS native_render=1'], 'missing/full-suite/host-only/failure summary'
    assert not any(re.search(r'NV12_PROBE (?:FAIL|CRASH|TIMEOUT|EXCEPTION)',line) for line in lines), 'explicit failure'
    expected={f'{fmt}_{w}x{h}_{mode}':(w,h,2 if fmt=='NV12_420f' else 1) for w,h in [(64,64),(4032,3024)] for fmt,mode in [('NV12_420f','plain'),('BGRA','plain'),('NV12_420f','extended')]}
    results=rows('NV12_PROBE RESULT ');assert len(results)==6,'not six unique results'
    seen=set()
    for line in results:
        assert line.startswith('NV12_PROBE RESULT PASS '),'non-PASS result'
        d=dict(re.findall(r'(\w+)=([^ ]+)',line));name=d['case'];assert name in expected and name not in seen;seen.add(name)
        w,h,tol=expected[name];assert int(d['pixels'])==w*h and int(d['tolerance_rgb'])==tol and int(d['maxerr'])<=tol
        for key in ['alpha_tolerance','bad_top','bad_bottom','untouched_top','untouched_bottom','black_top','black_bottom','source_changed','padding_bad','guard_bad']:assert int(d[key])==0,(name,key)
        assert d['status']=='4' and d['error']=='none'
        orientation=rows(f'NV12_PROBE ORIENTATION case={name} ')
        assert len(orientation)==1 and ' ROW0_IDENTITY ' in orientation[0] and ' identity_bad=0 ' in orientation[0],name
        half=rows(f'NV12_PROBE HALF case={name} ');assert len(half)==2
        assert all('alpha_bad=0' in x and 'tinted=0' in x for x in half)
        inputs=rows(f'NV12_PROBE INPUT {name} ');assert len(inputs)==(2 if name.startswith('NV12') else 1)
        assert all('active_bad=0 extended_bad=0' in x for x in inputs)
    return 'PASS: six complete native cases, identity orientation only, exact source/ext checks and output guards; no broad camera/colour claim.'

if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit('usage: verify_log.py MAIN_NATIVE_USB_LOG')
    try:print(verify(Path(sys.argv[1]).read_text(errors='replace')))
    except (AssertionError,KeyError,ValueError) as e:print('FAIL native log:',str(e));raise SystemExit(1)
