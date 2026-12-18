#!/usr/bin/env python3
"""Generate one DIGITAL384 regression playlist + expected manifest. No device claims."""
import argparse,json,subprocess,sys
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('directory',type=Path)
    p.add_argument('--short-only',action='store_true',help='omit 62 s WAV and FLAC cases')
    a=p.parse_args(); out=a.directory.resolve();out.mkdir(parents=True,exist_ok=True)
    tools=Path(__file__).resolve().parent
    cases=[]
    if not a.short_only: cases.append(('wav',384000,32,62,0,0))
    cases.extend([('wav',384000,32,5,0,0),('flac',192000,24,5,4096,5),('flac',384000,24,5,1024,0),('flac',384000,24,5,4096,8),('flac',384000,24,5,4608,0)])
    if not a.short_only:cases.append(('flac',384000,24,62,4608,5))
    manifest=out/'expected_batch.json'; paths=[]
    for i,(fmt,rate,bits,sec,block,level) in enumerate(cases,1):
        name=f'{i:02d}_{fmt.upper()}_{rate}_{bits}b_{sec}s'+(f'_B{block}_C{level}' if block else '')+'.'+fmt
        path=out/name;paths.append(path)
    if manifest.exists() or any(x.exists() or x.with_suffix('.json').exists() for x in paths):p.error('choose an empty output directory; existing files will not be overwritten')
    records=[]
    for path,(fmt,rate,bits,sec,block,level) in zip(paths,cases):
        cmd=[sys.executable,str(tools/('make_hires_stress_'+fmt+'.py')),'--rate',str(rate),'--seconds',str(sec),'--output',str(path)]
        cmd+=['--bits',str(bits)] if fmt=='wav' else ['--blocksize',str(block),'--compression',str(level)]
        subprocess.run(cmd,check=True)
        record=json.loads(path.with_suffix('.json').read_text()); record['format']=fmt.upper();records.append(record)
    manifest.write_text(json.dumps(records,indent=2)+'\n',encoding='utf-8')
    print('EXPECTED playlist:',manifest)
if __name__=='__main__':main()
