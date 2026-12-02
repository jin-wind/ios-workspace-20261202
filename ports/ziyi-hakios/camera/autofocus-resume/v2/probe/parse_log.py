#!/usr/bin/env python3
"""Check already-saved kernel text, locally. No I/O tool, no profile generation.

AF checksum and raw fields are independently recomputed. Module checksum uses
the kernel-reported sum, since unrelated module serial/fuse bytes are NOT logged.
Duplicate identical loader/printf lines are accepted; conflicting records refuse.
"""
import json
import re
import sys
from pathlib import Path


def parse(text):
    def one(pattern):
        found=set(re.findall(r'ziyi-ee-v2: '+pattern,text))
        if len(found)!=1:
            raise ValueError('missing/conflicting record: '+pattern.split(' ')[0])
        return next(iter(found))
    if 'ziyi-ee-v2: REFUSED' in text or 'ziyi-ee-v2: THREAD_FAIL' in text:
        raise ValueError('probe refused/did not start')
    m=one(r'M0 flag=(\w+) vendor=(\w+) lens=(\w+) sum=(\d+) got=(\w+) want=(\w+) ok=(\d+)')
    flag,vendor,lens,msum,mg,mw,mok=[int(v,16 if i in (0,1,2,4,5) else 10) for i,v in enumerate(m)]
    if any(x>255 for x in (flag,vendor,lens,mg,mw)) or msum>35*255 or mw!=msum%255+1:
        raise ValueError('module summary invalid')
    if mok!=int(flag==1 and mg==mw):raise ValueError('module status mismatch')
    n,raw,fnv=one(r'AF27 len=(\d+) hex=([0-9a-f]+) fnv=([0-9a-f]+)')
    af=bytes.fromhex(raw)
    if int(n)!=29 or len(af)!=29:raise ValueError('AF block length must be exactly 29')
    digest=2166136261
    for b in af:digest=((digest^b)*16777619)&0xffffffff
    if int(fnv,16)!=digest:raise ValueError('AF transport digest mismatch')
    inf,macro,delta,asum,ag,aw,aok,bits=one(r'PAIR inf=(\d+) macro=(\d+) delta=(-?\d+) sum=(\d+) got=(\w+) want=(\w+) af_ok=(\d+) bits10=(\d+) NO_FOCUS')
    values=tuple(int(v,16 if i in (4,5) else 10) for i,v in enumerate((inf,macro,delta,asum,ag,aw,aok,bits)))
    inf=int.from_bytes(af[10:12],'big');macro=int.from_bytes(af[6:8],'big');s=sum(af[1:28]);want=s%255+1
    aok=af[0]==1 and af[28]==want;bits=inf<=1023 and macro<=1023 and inf!=macro
    if values!=(inf,macro,macro-inf,s,af[28],want,int(aok),int(bits)):
        raise ValueError('PAIR disagrees with raw AF block')
    end=one(r'END read_ok=(\d+) attempted=(\d+) confirmed_bytes=(\d+) vio_attempted=(\d+) vio_restore=(\d+) reset_needed=(\d+) reset_rc=(-?\d+) stage=([^\r\n]+?) NO_FOCUS')
    read_ok,attempts,count,va,vr,rn,rr=[int(v) for v in end[:7]]
    complete=(read_ok,attempts,count,va)==(1,2,66,1) and end[7]=='reads complete'
    cleanup=vr==1 and rn in (0,1) and rr==0
    good=complete and cleanup and mok==1 and vendor==1 and aok and bits
    interior=0<inf<1023 and 0<macro<1023
    mapping_good=good and lens==0xed and interior
    return {'source_evidence':'saved text only; native provenance must be supplied by main',
            'synthetic_marker_present':'SYNTHETIC HOST FIXTURE' in text,
            'read_complete':complete,'cleanup_ok':cleanup,
            'module_checksum':'kernel-reported PASS' if mok else 'FAIL',
            'AF_checksum':'recomputed PASS' if aok else 'FAIL',
            'vendor_hex':f'{vendor:02x}','lens_hex':f'{lens:02x}',
            'variant':'wide_i' if vendor==1 and lens==0xed else 'UNRESOLVED (retain literal wide_ii selector)',
            'AF_0027_0043_hex':raw,'infinity_be16':inf,'macro_be16':macro,
            'delta_macro_minus_infinity':macro-inf,
            'code_direction_inf_to_macro':('increasing' if macro>inf else 'decreasing') if good else 'UNQUALIFIED',
            'endpoint_mapping_candidate':{'domain':[0,1],'offset':inf,'slope':macro-inf,
                'formula':'DAC(t) = infinity + t * (macro - infinity); no extrapolation'} if mapping_good else None,
            'interior_endpoints':interior,
            'physical_motion_or_mechanical_limits_proven':False,'profile_ready':False,'focus':'NO_FOCUS'}


if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit('usage: parse_log.py EXISTING_LOCAL_KERNEL_LOG')
    print(json.dumps(parse(Path(sys.argv[1]).read_text(errors='strict')),indent=2,ensure_ascii=False))
