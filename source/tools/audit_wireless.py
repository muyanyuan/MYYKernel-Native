#!/usr/bin/env python3
"""Inventory local SDK Wi-Fi OSI slots, wireless archives and optional final ELF.
No link, no RF init. External = absent from inspected archive union, not proof
of unresolved final linkage. Run with the SDK's matching target nm executable.
"""
import argparse
import hashlib
import pathlib
import re
import subprocess
import sys

COMPONENTS = ('esp_wifi', 'bt', 'esp_coex', 'esp_phy')
RTOS = re.compile(r'^(?:xTask|vTask|uxTask|xQueue|vQueue|uxQueue|xSemaphore|vSemaphore|xEventGroup|vEventGroup|xTimer|vTimer|pvPortMalloc|vPortFree|xPort|vPort|ulTask|pcTask|eTask|pxPort|prvTask|prvIdleTask|esp_freertos|freertos_)')

def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda: f.read(65536), b''):
            h.update(b)
    return h.hexdigest()

def symbols(nm, path):
    out = subprocess.run([nm, '-g', '-P', str(path)], capture_output=True, text=True, check=True).stdout
    defined, strong, weak = set(), set(), set()
    for line in out.splitlines():
        fields = line.split()
        if len(fields) < 2 or len(fields[1]) != 1:
            continue
        name, typ = fields[:2]
        if typ == 'U': strong.add(name)
        elif typ in ('w', 'v'): weak.add(name)
        elif typ in 'ABCDGIRSTVWu': defined.add(name)
    return defined, strong, weak

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('idf', type=pathlib.Path)
    p.add_argument('--nm', default='riscv32-esp-elf-nm')
    p.add_argument('--out', type=pathlib.Path)
    p.add_argument('--elf', type=pathlib.Path, help='optional unstripped final native ELF')
    p.add_argument('--map', type=pathlib.Path, help='optional linker map; textual archive candidates only')
    a = p.parse_args()
    root = a.idf.resolve()
    adapter = root/'components/esp_wifi/esp32s31/esp_adapter.c'
    header = root/'components/esp_wifi/include/esp_private/wifi_os_adapter.h'
    if not adapter.is_file() or not header.is_file(): p.error('S31 adapter/header missing')
    s = adapter.read_text(errors='replace'); hs = header.read_text(errors='replace')
    m = re.search(r'\bg_wifi_osi_funcs\s*=\s*\{(.*?)\n\s*\};', s, re.S)
    if not m: p.error('g_wifi_osi_funcs initializer not found')
    version = re.search(r'^\s*#define\s+ESP_WIFI_OS_ADAPTER_VERSION\s+(\S+)', hs, re.M)
    lines = ['S31 wireless dependency inventory (not a link qualification)', 'RF=OFF', 'VENDOR_LINK=UNVERIFIED', 'ABI_VERSION='+ (version.group(1) if version else 'UNKNOWN'), 'HEADER_SHA256='+digest(header), 'ADAPTER_SHA256='+digest(adapter)]
    try: lines.append('GIT='+subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD'],text=True,stderr=subprocess.DEVNULL).strip())
    except (OSError,subprocess.CalledProcessError): lines.append('GIT=UNKNOWN')
    slots = re.findall(r'^\s*\.(\w+)\s*=\s*([^\n]+)',m.group(1),re.M)
    lines.append(f'ADAPTER_SLOT_COUNT_SOURCE={len(slots)} (includes conditional branches)')
    lines.extend(f'{k}: {v.strip().rstrip(chr(44))}' for k,v in slots)
    # Compare source initializers, not a configured ABI layout or call coverage.
    binding=pathlib.Path(__file__).resolve().parents[1]/'ports/s31/wifi_osi_contract.c'
    if binding.is_file():
        bm=re.search(r'\bsubset\s*=\s*\{(.*?)\n\s*\};',binding.read_text(errors='replace'),re.S)
        if bm:
            provided=set(re.findall(r'\.(\w+)\s*=',bm.group(1)))-{'_magic','_version'}
            vendor={k for k,v in slots}-{'_magic','_version'}
            lines.append(f'MYY_PARTIAL_CALLBACK_FIELDS={len(provided)} (RF-off, not runtime compatibility)')
            lines.extend('BOUND '+k for k in sorted(provided))
            lines.append(f'VENDOR_SOURCE_FIELDS_NOT_BOUND={len(vendor-provided)} (conditional union)')
            lines.extend('UNBOUND '+k for k in sorted(vendor-provided))
            lines.append(f'MYY_FIELDS_NOT_IN_VENDOR_SOURCE={len(provided-vendor)}')
            lines.extend('REVIEW '+k for k in sorted(provided-vendor))
    archives = []
    for comp in COMPONENTS:
        base=root/'components'/comp
        fs=sorted(f for f in base.rglob('*.a') if any('esp32s31' in part.lower() for part in f.relative_to(base).parts[:-1]))
        lines.append(f'COMPONENT {comp} ARCHIVES={len(fs)}')
        archives.extend(fs)
    lines.append(f'ARCHIVES={len(archives)}')
    all_def, all_u, all_w = set(), set(), set(); failed=0
    for f in archives:
        lines.append(f'\nARCHIVE {f.relative_to(root)} SHA256={digest(f)}')
        try: d,u,w=symbols(a.nm,f)
        except (OSError,subprocess.CalledProcessError) as e:
            failed+=1;lines.append(f'NM_FAILED {type(e).__name__}');continue
        if not (d or u or w):
            failed+=1;lines.append('NM_EMPTY_OR_UNSUPPORTED_OUTPUT');continue
        all_def.update(d);all_u.update(u);all_w.update(w)
        lines.append(f'DEFINED={len(d)} STRONG_UNDEFINED={len(u)} WEAK_UNDEFINED={len(w)}')
        lines.extend('U '+x for x in sorted(u));lines.extend('W '+x for x in sorted(w))
    external=all_u-all_def
    rtos=sorted(x for x in all_u|all_def|all_w if RTOS.match(x))
    lines.append(f'\nUNION_EXTERNAL_STRONG={len(external)}');lines.extend(sorted(external))
    lines.append(f'UNION_EXTERNAL_WEAK={len(all_w-all_def-all_u)}');lines.extend(sorted(all_w-all_def-all_u))
    lines.append(f'RTOS_SYMBOL_CANDIDATES={len(rtos)}');lines.extend(rtos)
    if a.elf:
        try:
            d,u,w=symbols(a.nm,a.elf);matches=sorted(x for x in d|u|w if RTOS.match(x))
            if not (d or u or w): raise ValueError('ELF has no visible global symbols')
            lines.append(f'ELF_GLOBAL_RTOS_CANDIDATES={len(matches)}');lines.extend(matches)
            lines.append(f'ELF_STRONG_UNDEFINED={len(u)}');lines.extend(sorted(u))
        except (OSError,subprocess.CalledProcessError,ValueError) as e: failed+=1;lines.append(f'ELF_NM_FAILED {type(e).__name__}')
    if a.map:
        try:
            # Paths stripped: only archive names; appearance is not proof of a linked member.
            map_text=a.map.read_text(errors='replace')
            arc_names=set(re.findall(r'(?i)[A-Za-z0-9_.+\-]+\.a(?=\(|\s|$)',map_text))
            candidates=sorted(x for x in arc_names if re.search(r'freertos|esp_wifi|esp_phy|esp_coex|libbt|libnet80211|libpp\.a',x,re.I))
            lines.append(f'MAP_ARCHIVE_NAME_CANDIDATES={len(candidates)} (text mentions, including discarded inputs)')
            lines.extend(candidates)
        except OSError as e: failed+=1;lines.append(f'MAP_READ_FAILED {type(e).__name__}')
    lines.append(f'NM_FAILURES={failed}')
    lines.append('Archive union includes unused members, weak symbols and optional variants. Missing components must be reviewed. No proof of RTOS absence, ABI completeness, or actual linkage.')
    output='\n'.join(lines)+'\n'
    if a.out: a.out.write_text(output,encoding='utf-8')
    else: sys.stdout.write(output)
    return 1 if failed or not archives else 0

if __name__=='__main__': sys.exit(main())
