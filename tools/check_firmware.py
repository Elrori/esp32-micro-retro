"""Validate the actual packed ESP32 partition table, sizes and boot order."""
from pathlib import Path
import hashlib
import struct

ROOT = Path(__file__).resolve().parents[1]
images = list((ROOT / "build/retro-go").glob("*.img"))
assert len(images) == 1, "Expected exactly one merged image"
image = images[0].read_bytes()
assert len(image) <= 16 * 1024 * 1024
entries = []
for offset in range(0x8000, 0x9000, 32):
    magic, kind, subtype, start, size, label, flags = struct.unpack_from("<HBBII16sI", image, offset)
    if magic != 0x50AA:
        break
    name = label.rstrip(b"\0").decode()
    assert start + size <= 16 * 1024 * 1024
    entries.append((start, start + size, name))
    if kind == 0:
        app = ROOT / "build/retro-go" / name / "build" / (name + ".bin")
        binary = app.read_bytes()
        assert len(binary) <= size
        assert image[start:start + len(binary)] == binary
        if subtype == 0x10:
            assert name == "launcher", "First boot must start launcher"
        print(f"PASS {name}: offset=0x{start:x} bytes={len(binary)} partition={size}")
for previous, current in zip(sorted(entries), sorted(entries)[1:]):
    assert previous[1] <= current[0], "Overlapping partitions"
assert {item[2] for item in entries} >= {"launcher", "retro-core", "gbsp"}
print(f"PASS image={images[0].name} bytes={len(image)} sha256={hashlib.sha256(image).hexdigest()}")
