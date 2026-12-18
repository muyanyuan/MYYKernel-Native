import importlib.util
import hashlib
from pathlib import Path
import struct
import sys
sys.dont_write_bytecode=True
spec=importlib.util.spec_from_file_location('audit',Path(__file__).resolve().parents[1]/'tools/audit_persistence_build.py')
a=importlib.util.module_from_spec(spec);spec.loader.exec_module(a)
def pack(entries):
    d=b''.join(struct.pack('<HBBII16sI',0x50aa,t,s,o,n,k.encode(),f) for k,(t,s,o,n,f) in entries)
    d+=b'\xeb\xeb'+b'\xff'*14+hashlib.md5(d).digest()
    return d+b'\xff'*(0xc00-len(d))
valid=pack(a.EXPECTED.items());assert a.parse_table(valid)==a.EXPECTED
bad=list(a.EXPECTED.items());bad[2]=('factory',(0,0,0x10000,0x400000,0))
for d in (pack(bad),valid[:-1],valid[:224]+bytes([valid[224]^1])+valid[225:],pack(list(a.EXPECTED.items())+[list(a.EXPECTED.items())[0]]),valid[:-1]+b'\x00'):
    try:a.parse_table(d)
    except ValueError:pass
    else:raise AssertionError('bad table accepted')
print('PASS build audit table parser: valid, legacy overlap, truncation, MD5, duplicate and tail rejection')
