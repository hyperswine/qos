"""Synthetic backup and P4 image. No board or credentials required."""
import hashlib
import runpy
from pathlib import Path

layout = runpy.run_path(str(Path(__file__).resolve().parents[1]/'tools/p4-layout.py'))
backup = bytearray(b'\xff') * (32 << 20)
backup[0x8000:0x9000] = layout['table'](layout['FACTORY'])
image = bytearray(0x11000)
image[0] = 0xe9
image[4:8] = bytes.fromhex('0000f14f')
image[12] = 18
image[23] = 1
image.extend(hashlib.sha256(image).digest())
table, selector = layout['prepare'](backup, image)
assert table[:128] == backup[0x8000:0x8080]
assert len(table) == len(selector) == 4096
assert selector[28:32] == bytes.fromhex('9a984347')
for data, at in [(backup,0x8010), (backup,0xd10000), (backup,0xf00000), (image,-1)]:
    data[at] ^= 1
    try:
        layout['prepare'](backup, image)
    except ValueError:
        pass
    else:
        raise AssertionError('accepted corrupt input')
    data[at] ^= 1
print('P4 layout checks passed')
