#!/usr/bin/env python3
"""Verify reported source identity from a serial capture, not hardware attestation."""
import argparse
from pathlib import Path
import re
from release_identity import fingerprint, VERSION

def verify(text, expected):
    stamps=set(re.findall(r"MYYK RELEASE=([0-9.]+) SRC=([0-9a-f]{16})",text))
    if not stamps:
        return 2, "UNCONFIRMED: no release stamp captured"
    if stamps != {expected}:
        return 1, "MISMATCH_OR_MIXED: "+repr(sorted(stamps))
    return 0, "MATCH: release="+expected[0]+" source="+expected[1]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log",type=Path)
    args=parser.parse_args()
    root=Path(__file__).resolve().parent
    expected=(VERSION,fingerprint(root)[:16])
    code,msg=verify(args.log.read_text(errors="replace"),expected)
    print(msg)
    return code

if __name__=="__main__":
    raise SystemExit(main())
