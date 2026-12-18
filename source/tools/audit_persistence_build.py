#!/usr/bin/env python3
"""Check a real IDF build before first partition migration (read-only)."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

EXPECTED = {
    'nvs': (1, 2, 0x9000, 0x6000, 0),
    'phy_init': (1, 1, 0xf000, 0x1000, 0),
    'factory': (0, 0, 0x10000, 0x300000, 0),
    'myy_store': (1, 0x40, 0x310000, 0x100000, 0),
    'cdrom': (1, 66, 0x410000, 0x1f0000, 0),
    'font': (1, 65, 0x600000, 0x600000, 0),
    'ota_0': (0, 0x10, 0xc00000, 0x400000, 0),
}

def require(condition, message):
    if not condition:
        raise ValueError(message)

def parse_table(data):
    require(len(data) >= 0xc00, 'partition table truncated')
    data = data[:0xc00]
    found = {}
    for off in range(0, len(data), 32):
        ent = data[off:off+32]
        if ent[:2] == b'\xeb\xeb':
            require(ent[2:16] == b'\xff'*14 and ent[16:32] == hashlib.md5(data[:off]).digest(), 'partition MD5 mismatch')
            require(data[off+32:] == b'\xff'*(len(data)-off-32), 'unexpected partition tail')
            require(found == EXPECTED, 'layout differs from the guarded 16 MiB map')
            return found
        magic, typ, sub, addr, size, rawname, flags = struct.unpack('<HBBII16sI', ent)
        require(magic == 0x50aa, 'missing MD5 or invalid entry')
        name = rawname.split(b'\0',1)[0].decode('ascii')
        require(name not in found, 'duplicate partition')
        found[name] = (typ, sub, addr, size, flags)
    raise ValueError('missing partition MD5')

def audit_elf(elf, readelf):
    sections = subprocess.check_output([readelf, '-W', '-S', str(elf)], text=True)
    names = {int(i): n for i,n in re.findall(r'^\s*\[\s*(\d+)\]\s+(\S+)',sections,re.M)}
    symbols = subprocess.check_output([readelf, '-W', '-s', str(elf)], text=True)
    by_name = {}
    for line in symbols.splitlines():
        fields = line.split()
        if len(fields) >= 8 and fields[0].endswith(':') and fields[6].isdigit():
            by_name.setdefault(fields[7], set()).add(names.get(int(fields[6]),''))
    for sym,part in [('myy_player_flash_render_checkpoint','.iram'),('pf_request','.dram'),('pf_parked','.dram'),('pf_online','.dram'),('pf_bounce','.dram'),('pf_table','.dram'),('esp_flash_noos_functions','.dram')]:
        matches = {section for name,ss in by_name.items() if name==sym or name.startswith(sym+'.') for section in ss}
        require(bool(matches) and all(s.startswith(part) for s in matches), f'{sym}: expected {part}, found {sorted(matches)}')
        print(f'PASS ELF {sym}: {", ".join(sorted(matches))}')

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('build', type=Path)
    ap.add_argument('--readelf',default=shutil.which('riscv32-esp-elf-readelf') or shutil.which('readelf'))
    args=ap.parse_args()
    try:
        b=args.build
        files=json.loads((b/'flasher_args.json').read_text())['flash_files']
        offsets={int(a,0): b/p for a,p in files.items()}
        require(0x8000 in offsets and 0x10000 in offsets,'flash manifest lacks partition table/factory app')
        parse_table(offsets[0x8000].read_bytes())
        print('PASS partition layout, offsets and MD5')
        image=offsets[0x10000].read_bytes()
        require(24<=len(image)<=0x300000 and image[0]==0xe9,'factory image invalid or exceeds 3 MiB')
        print(f'PASS factory image bytes={len(image)}')
        for addr,p in offsets.items():
            require(addr+p.stat().st_size<=0x1000000,'flash image exceeds 16 MiB')
            require(not (addr<0x410000 and addr+p.stat().st_size>0x310000),'flash artifact overlaps persistent store')
        require(bool(args.readelf),'readelf not found')
        audit_elf(b/'myy_s31_native_probe.elf',args.readelf)
        print('PASS static build checks. Does not prove runtime SDK/cache/Flash safety.')
    except (OSError,ValueError,KeyError,subprocess.CalledProcessError) as e:
        print(f'FAIL: {e}',file=sys.stderr)
        return 1
    return 0
if __name__=='__main__':
    raise SystemExit(main())
