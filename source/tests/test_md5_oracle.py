#!/usr/bin/env python3
"""Compare actual native FLAC MD5 with hashlib across alignments and chunk boundaries."""
import ctypes as C, hashlib, os, pathlib, random, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
class MD5(C.Structure):
    _fields_=[('h',C.c_uint32*4),('total',C.c_uint64),('used',C.c_uint),('buf',C.c_uint8*64)]
with tempfile.TemporaryDirectory() as td:
    so=pathlib.Path(td)/'md5.so'
    subprocess.run([os.environ.get('CC','cc'),'-O2','-Wall','-Wextra','-Werror','-shared','-fPIC','-fsanitize=undefined','-fno-sanitize-recover=all',str(root/'kernel/flac_md5.c'),'-o',str(so)],check=True)
    lib=C.CDLL(str(so));lib.flac_md5_init.argtypes=[C.POINTER(MD5)];lib.flac_md5_update.argtypes=[C.POINTER(MD5),C.c_void_p,C.c_uint];lib.flac_md5_final.argtypes=[C.POINTER(MD5),C.c_void_p]
    rng=random.Random(15122);count=0
    for n in list(range(0,130))+[255,256,257,4095,4096,8193,65536]:
        data=rng.randbytes(n); expected=hashlib.md5(data).digest()
        for align in range(4):
            buf=C.create_string_buffer(bytes(align)+data);addr=C.addressof(buf)+align
            for step in (1,7,63,64,65,256,4096):
                m=MD5();lib.flac_md5_init(C.byref(m));out=(C.c_uint8*16)()
                for i in range(0,n,step):lib.flac_md5_update(C.byref(m),addr+i,min(step,n-i))
                lib.flac_md5_final(C.byref(m),out);assert bytes(out)==expected,(n,align,step);count+=1
    print(f'PASS {count} hashlib MD5 oracle vectors; alignment 0..3, fragmented updates, padding boundaries')
