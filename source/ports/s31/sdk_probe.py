#!/usr/bin/env python3
"""Read-only, offline SDK inventory. No build, no flashing, no register writes."""
import argparse, hashlib, os, re, subprocess, sys
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--idf', default=os.environ.get('IDF_PATH'));p.add_argument('--out',default='S31-SDK-PROBE.txt');a=p.parse_args()
if not a.idf: p.error('set IDF_PATH or pass --idf')
root=Path(a.idf).expanduser().resolve(); comp=root/'components'; soc=comp/'soc/esp32s31'
if not soc.is_dir(): sys.exit('Missing ESP32-S31 SDK target')
try: rev=subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD'],text=True,stderr=subprocess.DEVNULL).strip()
except (OSError,subprocess.CalledProcessError): rev='unknown (not a git checkout)'
patterns=[('startup',r'\b(start_cpu0|start_cpu1|start_cpu_other_cores|call_start_cpu0|call_start_cpu1|esp_startup_start_app|esp_cpu_start|esp_cpu_unstall)\b'),('CLIC',r'\b(CLIC_EXT_INTR_NUM_OFFSET|SOC_INT_CLIC_SUPPORTED|mtvt|mintthresh|mcause|mstatus|mepc|mnxti|mret|interrupt_clic_ll_\w+)\b'),('timer',r'\b(systimer_ll_\w+|SYSTIMER_TARGET\w*|ETS_SYSTIMER_\w+)\b'),('IPI',r'\b(esp_crosscore_int_\w+|FROM_CPU_INTR\w*|ETS_FROM_CPU_INTR\w*|esp_rom_route_intr_matrix)\b'),('dma_cache',r'\b(esp_cache_msync|ESP_CACHE_MSYNC_FLAG_\w+|gdma_ll_\w+|dma2d_ll_\w+|ppa_ll_\w+|SOC_CACHE_\w+|SOC_GDMA_\w+|SOC_DMA_\w+|MALLOC_CAP_DMA|esp_ptr_dma_capable|esp_ptr_external_ram)\b'),('extension',r'\b(SOC_CPU_HAS_FPU|SOC_CPU_CORES_NUM|SOC_SIMD_INSTRUCTION_SUPPORTED|SOC_CPU_HAS_PIE|SOC_CPU_HAS_DSP|SOC_PSRAM_DMA_CAPABLE)\b')]
rx=[(k,re.compile(v,re.I)) for k,v in patterns]; found={k:0 for k,_ in rx}; files=set()
for rel in ['esp_system/port','riscv','soc/esp32s31','hal/esp32s31','hal/include/hal','esp_hal_systimer','esp_hal_interrupt','esp_hal_dma','esp_hal_ppa','esp_mm','esp_driver_gdma','esp_driver_i2s','esp_hw_support','freertos/FreeRTOS-Kernel/portable/riscv','esp_rom/include']:
    folder=comp/rel
    if not folder.is_dir(): continue
    for f in folder.rglob('*'):
        if not f.is_file() or f.suffix.lower() not in ('.c','.h','.s','.inc','.ld'): continue
        if rel=='esp_hw_support' and not re.search('cpu|intr|systimer|crosscore',f.name,re.I): continue
        if rel=='hal/include/hal' and not re.search('cpu|interrupt|systimer|dma|cache|ppa',f.name,re.I): continue
        if rel=='soc/esp32s31' and not re.search('soc|interrupt|systimer|cpu|dma|cache|ppa',f.name,re.I): continue
        files.add(f)
lines=['MYYKernel Native 0.04 S31 SDK inventory','SDK revision: '+rev,'Read-only symbol inventory; no hardware validation.','Paths relative to IDF root.']
for f in sorted(files):
    raw=f.read_bytes(); hits=[]
    for n,line in enumerate(raw.decode('utf-8',errors='replace').splitlines(),1):
        kinds=[k for k,r in rx if r.search(line)]
        if not kinds: continue
        for k in kinds: found[k]+=1
        hits.append(f'{n}: [{",".join(kinds)}] {line.strip()}')
    if hits: lines.extend(['',f'{f.relative_to(root)} sha256={hashlib.sha256(raw).hexdigest()}',*hits])
lines+=['','MATCH COUNTS: '+str(found),'Missing symbols require manual SDK inspection; counts are not proof of compatibility.']
Path(a.out).write_text('\n'.join(lines)+'\n',encoding='utf-8');print('Wrote',a.out,found)
