#!/usr/bin/env python3
"""Rebuild the single PLAYER image using the restored, activated local ESP-IDF."""
import os, pathlib, subprocess, sys, json, shutil, hashlib
root=pathlib.Path(__file__).resolve().parent
from release_identity import generate
stamp,source_digest=generate(root)
print('Release identity:',stamp,'full source SHA256:',source_digest,flush=True)
if not os.environ.get('IDF_PATH'):
    raise SystemExit('BLOCKED: activate the original ESP-IDF v6.1-dirty environment (IDF_PATH unset)')
idf=pathlib.Path(os.environ['IDF_PATH']).resolve()
if not (idf/'tools/idf.py').is_file(): raise SystemExit('BLOCKED: missing SDK: '+str(idf))
if not shutil.which('riscv32-esp-elf-gcc'): raise SystemExit('BLOCKED: missing original riscv32-esp-elf-gcc')
head=subprocess.check_output(['git','-C',str(idf),'rev-parse','HEAD'],text=True).strip()
if head!='fff9895c82d744c7237be8847347bdd1b07c6643': raise SystemExit('Wrong SDK commit: '+head)
subprocess.run(['git','-C',str(idf),'apply','--reverse','--check',str(root/'sdk/idf-local.patch')],check=True)
for name,h in json.loads((root/'sdk/untracked_hashes.json').read_text()).items():
    p=idf/name
    if not p.is_file() or hashlib.sha256(p.read_bytes()).hexdigest()!=h: raise SystemExit('Original AAC source mismatch: '+name)
print('Check SDK submodule snapshot against recovery notes before building.',flush=True)
subprocess.run(['riscv32-esp-elf-gcc','--version'],check=True)
b=root/'output'/'build'; b.mkdir(parents=True,exist_ok=True)
cfg=b/'sdkconfig'; shutil.copyfile(root/'build_reference/sdkconfig',cfg)
cmd=[sys.executable,str(idf/'tools/idf.py'),'-C',str(root/'source/ports/s31/idf_probe'),'-B',str(b),'-D','SDKCONFIG='+str(cfg),'-D','IDF_TARGET=esp32s31','-D','CCACHE_ENABLE=False','-D','PYTHON_DEPS_CHECKED=1']
for k,v in sorted(json.loads((root/'build_reference/player_flags.json').read_text()).items()): cmd+=['-D',k+'='+v]
env=dict(os.environ,IDF_COMPONENT_MANAGER='0')
with (root/'output/build.log').open('w') as log:
    with subprocess.Popen(cmd+['build'],env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,errors='replace') as p:
        for line in p.stdout: print(line,end='',flush=True);log.write(line)
        if p.wait(): raise SystemExit('Build failed')
if (b/'config/sdkconfig.h').read_bytes()!=(root/'build_reference/sdkconfig.h').read_bytes(): raise SystemExit('Generated sdkconfig.h differs from archived build')
f=b/'myy_s31_native_probe.bin'; subprocess.run([sys.executable,'-m','esptool','--chip','esp32s31','image-info',str(f)],check=True)
image=f.read_bytes()
for token in (stamp, "STAGE=QUAL AUDIO_FIXTURE=OFF", "STAGE=READY NORMAL=", "SD MUSIC VERIFY RESULT=", "REUSED=%u"):
    if token.encode() not in image: raise SystemExit("Missing release marker: "+token)
nm=subprocess.check_output(['riscv32-esp-elf-nm',str(b/'myy_s31_native_probe.elf')],text=True)
for token in ('wide_fixture','perf_fixture','perf_high_fixture','myy_wav_flac32_overlap_work','myy_wav_flac32_perf'):
    if token in nm: raise SystemExit('Embedded audio fixture symbol: '+token)
if ((len(image)+16383)//16384)*16384>606208: raise SystemExit("Image exceeds verified flash-transfer boundary")
dst=root/'output/MYYKernel_0_15_12_53_LOCAL_IDF_PLAYER.bin';shutil.copyfile(f,dst)
print('SHA256:',hashlib.sha256(dst.read_bytes()).hexdigest())
