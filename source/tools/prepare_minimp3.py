#!/usr/bin/env python3
"""Prepare explicitly supplied upstream CC0 minimp3.h, or download on request."""
import argparse, pathlib, re, hashlib, urllib.request
p=argparse.ArgumentParser(); p.add_argument('header',nargs='?');p.add_argument('--download',action='store_true');a=p.parse_args()
if bool(a.header)==a.download:p.error('provide local minimp3.h OR --download')
url='https://raw.githubusercontent.com/lieff/minimp3/master/minimp3.h'
data=urllib.request.urlopen(url,timeout=40).read(512*1024) if a.download else pathlib.Path(a.header).read_bytes()
s=data.decode('utf-8'); pattern=r'(?m)^(\s*)mp3dec_scratch_t scratch;\s*$'
if 'https://github.com/lieff/minimp3' not in s or 'public domain' not in s or len(data)<50000 or s.count('mp3dec_decode_frame(')<2:raise SystemExit('Invalid upstream header')
s,n=re.subn(pattern,r'\1static MYY_MP3_SCRATCH_ATTR mp3dec_scratch_t scratch; /* MYY: single owner, static scratch */',s)
if n!=1:raise SystemExit('Unexpected scratch declaration; review upstream before use')
root=pathlib.Path(__file__).resolve().parents[1]/'third_party/minimp3';root.mkdir(parents=True,exist_ok=True)
(root/'minimp3_myy.h').write_text(s,encoding='utf-8');(root/'UPSTREAM_SHA256.txt').write_text(hashlib.sha256(data).hexdigest()+'  original minimp3.h\n'+url+'\n');print('Prepared',root/'minimp3_myy.h')
