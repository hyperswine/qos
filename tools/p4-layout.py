"""Prepare (never program) an initial OTA install on the qualified 32 MiB P4."""
import hashlib
import struct
import sys
import zlib
from pathlib import Path

TABLE, APP, SELECT, FILES, END = 0x8000, 0xd10000, 0xee0000, 0xf00000, 0x1000000
FACTORY = [(1, 2, 0x9000, 0x6000, b'nvs'), (1, 1, 0xf000, 4096, b'phy_init'),
           (0, 0, 0x10000, 0x400000, b'factory'), (1, 129, 0x410000, 0x800000, b'storage')]
EXTRA = [(0, 16, APP, SELECT-APP, b'qos'), (1, 0, SELECT, 8192, b'otadata'),
         (1, 64, FILES, END-FILES, b'qosfiles')]


def table(rows):
    data = b''.join(struct.pack('<HBBII16sI', 0x50aa, *row, 0) for row in rows)
    return (data + b'\xeb\xeb' + b'\xff'*14 + hashlib.md5(data).digest()).ljust(4096, b'\xff')


def prepare(backup, image):
    if len(backup) != 32 << 20 or backup[TABLE:TABLE+4096] != table(FACTORY):
        raise ValueError('Unexpected factory layout')
    if backup[APP:END] != b'\xff'*(END-APP):
        raise ValueError('Target space is occupied')
    if not 0x10020 < len(image) <= SELECT-APP or image[0] != 0xe9 or image[23] != 1 or (
            image[12:14] != b'\x12\x00' or image[4:8] != struct.pack('<I', 0x4ff10000)
            or hashlib.sha256(image[:-32]).digest() != image[-32:]):
        raise ValueError('Invalid P4 application')
    seq = struct.pack('<I', 1)
    selector = seq + bytes(20) + struct.pack('<II', 0xffffffff, zlib.crc32(seq, 0xffffffff))
    return table(FACTORY + EXTRA), selector.ljust(4096, b'\xff')


if __name__ == '__main__':
    original, app = map(Path, sys.argv[1:])
    layout, selector = prepare(original.read_bytes(), app.read_bytes())
    for name, data in [('qos-table.bin', layout), ('selector.bin', selector),
                       ('factory-table.bin', table(FACTORY))]:
        with app.with_name(name).open('xb') as output:
            output.write(data)
