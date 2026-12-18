"""Deterministic source/config fingerprint, not a binary hash."""
from pathlib import Path
import hashlib

VERSION = "0.15.12.53"
HEADER = "source/ports/s31/release_identity.h"

def fingerprint(root):
    root = Path(root)
    files = [root/"build_player.py", root/"release_identity.py",
             root/"build_reference/sdkconfig", root/"build_reference/player_flags.json"]
    for name in ("source", "sdk"):
        files += [f for f in (root/name).rglob("*") if f.is_file() and
                  "__pycache__" not in f.parts and f.suffix != ".pyc" and
                  f.relative_to(root).as_posix() != HEADER]
    digest = hashlib.sha256()
    for f in sorted(files):
        name=f.relative_to(root).as_posix().encode()
        data=f.read_bytes()
        digest.update(len(name).to_bytes(4,"big")+name)
        digest.update(len(data).to_bytes(8,"big")+data)
    return digest.hexdigest()

def generate(root):
    digest=fingerprint(root)
    stamp=f"MYYK RELEASE={VERSION} SRC={digest[:16]}"
    header=Path(root)/HEADER
    content=f'#ifndef MYY_RELEASE_IDENTITY_H\n#define MYY_RELEASE_IDENTITY_H\n#define MYY_RELEASE_STAMP "{stamp}"\n#endif\n'
    if not header.exists() or header.read_text()!=content:
        header.write_text(content)
    return stamp,digest

if __name__=="__main__":
    print(*generate(Path(__file__).resolve().parent))
