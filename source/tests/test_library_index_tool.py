import pathlib, tempfile, struct, zlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'tools'))
from build_library_index import build
with tempfile.TemporaryDirectory() as d:
    root = pathlib.Path(d)
    for dirname in ('Music', 'Other'):
        (root / dirname).mkdir()
        (root / dirname / '音楽.WaV').write_bytes(b'abc')
    (root / 'ignored.txt').write_bytes(b'data')
    count, n, skipped, path = build(root)
    raw = path.read_bytes()
    magic, tracks, crc = struct.unpack_from('<8sII', raw)
    assert magic == b'MYYLIDX1' and tracks == count == 2 and n == len(raw) and crc == zlib.crc32(raw[16:])
    offset = 16
    entries = []
    for i in range(tracks):
        length, size = struct.unpack_from('<HQ', raw, offset)
        offset += 10
        entries.append((raw[offset:offset+length].decode(), size)); offset += length
    assert entries == [('Music/音楽.WaV', 3), ('Other/音楽.WaV', 3)] and offset == len(raw)
    (root / 'Music' / '音楽.WaV').unlink()
    assert build(root)[0] == 1
    assert (root / 'Other' / '音楽.WaV').read_bytes() == b'abc'
print('PASS PC generator: UTF-8 paths, duplicate basenames, CRC, atomic replacement, rebuild, no music modification')
