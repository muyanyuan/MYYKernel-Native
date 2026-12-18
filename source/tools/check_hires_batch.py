#!/usr/bin/env python3
"""Offline serial log acceptance audit. Does not exercise or control the device."""
import argparse,json,re,sys
from pathlib import Path

def fields(line):return dict(re.findall(r'\b([A-Z][A-Z0-9_]*)=([^\s]+)',line))
def assess(expected,log):
    events=[]; last=None
    for line in log.splitlines():
        if re.search(r'MYYK (WAV|FLAC) RESULT=',line):
            fmt=re.search(r'MYYK (WAV|FLAC) RESULT=',line).group(1)
            last={'format':fmt,'result':fields(line)};events.append(last)
        elif last is not None and 'MYYK FLAC INTEGRITY ' in line:last['integrity']=fields(line)
        elif last is not None and 'MYYK HIRES PIPE RESULT=' in line:last['pipe']=fields(line)
    # Ordered playlist; retries, other songs and partial captures must not count as a pass.
    cursor=0; rows=[]
    for x in expected:
        matched=None
        for j in range(cursor,len(events)):
            e=events[j];r=e['result']
            if e['format']!=x['format'] or any(r.get(k)!=str(x[m]) for k,m in [('RATE','rate'),('BITS','bits'),('CH','channels')]):continue
            if x['format']=='FLAC' and e.get('integrity',{}).get('MAX_BLOCK')!=str(x['blocksize']):continue
            if r.get('RESULT')=='PASS' and r.get('REASON')=='EOF' and all(r.get(k)==str(x[m]) for k,m in [('FRAMES','frames'),('RETIRED','retired'),('DATA_CRC','data_crc'),('SLOT_CRC','slot_crc')]) and all(r.get(k)=='0' for k in ('CRC_ERR','UNDERRUN','IRQ_FAULT','WAV_ERR')) and r.get('RESTORE_48')=='1' and (x['format']!='FLAC' or e.get('integrity',{}).get('MD5')=='PASS') and (x['rate']<352800 and x['format']=='WAV' or e.get('pipe',{}).get('RESULT')=='EOF' and e['pipe'].get('CACHE_ONLY')=='1'):
                matched=j;break
        if matched is None:rows.append((x['file'],'NOT VERIFIED'))
        else:cursor=matched+1;rows.append((x['file'],'PASS'))
    return rows

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('manifest',type=Path);p.add_argument('log',type=Path);a=p.parse_args()
    expected=json.loads(a.manifest.read_text(encoding='utf-8'));rows=assess(expected,a.log.read_text(encoding='utf-8',errors='replace'))
    for name,status in rows:print(status,name)
    print(f'EOF/CRC qualified {sum(s=="PASS" for _,s in rows)}/{len(rows)}; ordered matching, no wire/analog/CPU qualification')
    return 0 if rows and all(s=='PASS' for _,s in rows) else 1
if __name__=='__main__':sys.exit(main())
