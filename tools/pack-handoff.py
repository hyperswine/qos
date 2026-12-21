"""Pack a fresh mkdisk QLog for the read-only Spectre game extent."""
import argparse
import ctypes
import ctypes.util
from pathlib import Path
import re
import struct
import zlib

PAGES = 1536
SECTORS = 6656
INDEX = PAGES * 4


def pack(source):
    data = source.read_bytes()
    header = re.match(rb"QLOG (\d+) v2 w0 c1 d(\d+) s\2 m0\n\0", data)
    if not header or not 1 < int(header[1]) < PAGES - 256:
        raise ValueError("expected a fresh, unpacked QLog with room for metadata")
    head = int(header[1])
    if len(data) < head * 4096 or any(data[head * 4096:]):
        raise ValueError("truncated or non-empty QLog tail")
    data = bytearray(data[:head * 4096])
    data[:4096] = f"QLOG {head} v2 w0 c1 d1280 s1280 m0\n".encode().ljust(4096, b"\0")
    lib = ctypes.CDLL(ctypes.util.find_library("lz4") or "liblz4.dylib")
    buf = ctypes.create_string_buffer(4200)
    out = bytearray(INDEX)
    for i in range(head):
        page = bytes(data[i * 4096:(i + 1) * 4096])
        n = lib.LZ4_compress_default(page, buf, 4096, len(buf))
        if n < 1:
            raise ValueError("LZ4 failed")
        block = buf.raw[:n] if n < 4096 else page
        struct.pack_into("<HH", out, 4 * i, len(out) // 512, len(block))
        out.extend(block)
        out.extend(bytes(-len(out) % 512))
    if len(out) > SECTORS * 512:
        raise ValueError("image exceeds game extent")
    print(f"{head} pages, {len(out)//512} sectors, CRC32={zlib.crc32(out):08x}")
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = pack(args.source)
    with args.output.open("xb") as target:
        target.write(result)
