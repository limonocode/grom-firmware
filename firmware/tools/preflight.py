"""Read-only checks for a board-specific 16 MiB image and proposed ota_1 app."""
import argparse
from hashlib import md5, sha256
from pathlib import Path
import struct
import zlib

SLOT = 0x3f0000
PARTITIONS = (
    (1, 2, 0x9000, 0x4000, b"nvs"),
    (1, 0, 0xd000, 0x2000, b"otadata"),
    (1, 1, 0xf000, 0x1000, b"phy_init"),
    (0, 16, 0x20000, SLOT, b"ota_0"),
    (0, 17, 0x410000, SLOT, b"ota_1"),
    (1, 130, 0x800000, 0x800000, b"assets"),
)


BOX = "sp-esp32-s3-1.28-box"
TFT = "zhengchen-1.54tft-wifi"
LAYOUTS = {
    BOX: PARTITIONS,
    TFT: PARTITIONS[:3] + (
        (1, 130, 0x10000, 0xf0000, b"model"),
        (0, 16, 0x100000, 0x600000, b"ota_0"),
        (0, 17, 0x700000, 0x600000, b"ota_1"),
        (1, 130, 0xd00000, 0x300000, b"assets"),
    ),
}
PROJECTS = {BOX: "grok_board", TFT: "grom_zhengchen"}


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def check_app(image, original=False, board=BOX):
    require(144 <= len(image) <= LAYOUTS[board][-2][3], "Invalid app size")
    require(image[0] == 0xe9 and image[12:14] == b"\x09\0", "Expected an ESP32-S3 image")
    require(1 <= image[1] <= 16 and image[23] == 1, "Invalid segment count or missing SHA-256")
    require(image[32:36] == b"2T\xcd\xab", "Missing app descriptor")
    project = image[80:112].split(b"\0")[0]
    if original:
        require(project == b"xiaozhi" and image[48:54] == b"2.4.2\0", "Unexpected original app")
    else:
        require(project == PROJECTS[board].encode(), "Wrong candidate app")
    pos = 24
    checksum = 0xef
    for _ in range(image[1]):
        require(pos + 8 <= len(image), "Incomplete app header")
        size = struct.unpack_from("<I", image, pos + 4)[0]
        pos += 8
        require(pos + size <= len(image), "Incomplete segment")
        for value in image[pos:pos + size]:
            checksum ^= value
        pos += size
    end = (pos + 16) & ~15
    require(end + 32 <= len(image) and checksum == image[end - 1], "Bad segment checksum")
    require(sha256(image[:end]).digest() == image[end:end+32], "App SHA-256 mismatch")
    if not original:
        require(end + 32 == len(image), "Unexpected extra data after app")


def check_backup(data, board=BOX):
    require(len(data) == 16 << 20, "Expected a full 16 MiB backup")
    end = 0x8000
    for row in LAYOUTS[board]:
        expected = struct.pack("<HBBII16sI", 0x50AA, *row, 0)
        require(data[end:end+32] == expected, "Unexpected partition layout")
        end += 32
    require(data[end:end+16] == b"\xeb\xeb" + b"\xff"*14 and
            data[end+16:end+32] == md5(data[0x8000:end]).digest() and
            data[end+32:0x8c00] == b"\xff"*(0x8c00-end-32), "Unexpected partition table trailer")
    seq = data[0xd000:0xd004]
    require(seq == b"\x01\0\0\0" and data[0xd018:0xd01c] == b"\x02\0\0\0" and
            data[0xd01c:0xd020] == struct.pack("<I",zlib.crc32(seq,0xffffffff)) and
            data[0xe000:0xf000] == b"\xff"*4096, "Expected the original valid ota_0 selection")
    start = LAYOUTS[board][-3][2]
    offset, size = LAYOUTS[board][-2][2:4]
    require(data[offset:offset+size].count(255) == size, "ota_1 is not empty")
    check_app(data[start:offset], original=True, board=board)
    if board == TFT:
        require(TFT.encode() in data[start:offset], "Original board identification missing")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=LAYOUTS, default=BOX)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--backup", type=Path, required=True)
    parser.add_argument("--verify-copy", type=Path, required=True)
    args = parser.parse_args()
    try:
        require(not args.backup.samefile(args.verify_copy), "Provide two independent reads")
        backup = args.backup.read_bytes()
        digest = sha256(backup).hexdigest()
        require(digest == sha256(args.verify_copy.read_bytes()).hexdigest(), "Backup reads differ")
        check_backup(backup,args.board)
        image = args.image.read_bytes()
        check_app(image,board=args.board)
    except (OSError, ValueError) as error:
        parser.exit(1, f"STOP. {error}\n")
    print(f"Matching backup SHA-256 {digest}")
    print(f"App SHA-256 {sha256(image).hexdigest()}, {len(image)} bytes, {LAYOUTS[args.board][-2][3]-len(image)} spare")
    print("Offline layout checks passed. Device identity, freshness and authorization remain manual.")


if __name__ == "__main__":
    main()
