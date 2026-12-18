#!/usr/bin/env python3
"""Read ELF32 LE section headers; show linked allocations, NOT free heap.
No SDK Python packages required. Optional GNU linker map region listing.
"""
import argparse
import pathlib
import re
import struct

def sections(path):
    b = pathlib.Path(path).read_bytes()
    if b[:6] != b'\x7fELF\x01\x01' or len(b) < 52:
        raise ValueError('expected ELF32 little endian')
    off, = struct.unpack_from('<I', b, 32)
    entsize, count, names = struct.unpack_from('<HHH', b, 46)
    if entsize < 40 or not count or names >= count or off + entsize*count > len(b):
        raise ValueError('unsupported or corrupt ELF section table')
    sh = [struct.unpack_from('<10I', b, off+i*entsize) for i in range(count)]
    st = sh[names]
    if st[4]+st[5] > len(b):
        raise ValueError('corrupt string table')
    strings = b[st[4]:st[4]+st[5]]
    result = []
    for n,t,f,a,o,z,*_ in sh:
        if not f&2 or not z: continue  # SHF_ALLOC
        end = strings.find(b'\0', n)
        if end < 0: raise ValueError('invalid section name')
        result.append((strings[n:end].decode('ascii','replace'),a,z,'NOBITS' if t==8 else 'FILE'))
    return result

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=pathlib.Path)
    p.add_argument('--map',type=pathlib.Path)
    a=p.parse_args()
    print('MYYK LINK AUDIT: allocated ELF sections (bytes; VMA; storage)')
    for name,addr,size,kind in sorted(sections(a.elf),key=lambda x:x[1]):
        print(f'{name:34s} 0x{addr:08x} {size:10d} {kind}')
    if a.map:
        m=a.map.read_text(errors='replace')
        r=re.search(r'Memory Configuration\s*\n(.*?)(?=\n\s*Linker script and memory map|\Z)',m,re.S)
        print('\nLINKER REGIONS (configured virtual ranges, NOT free heap):')
        print(r.group(1).strip() if r else 'Memory Configuration not found')
    print('\nDo not sum aliased virtual regions or infer heap free from physical capacity.')
    print('Use idf.py size / size-components with the same build; native heap is not initialized.')
if __name__=='__main__':
    main()
