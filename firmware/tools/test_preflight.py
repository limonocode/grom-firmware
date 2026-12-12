"""Host safety checks, using synthetic non-deployable fixtures."""
from hashlib import md5, sha256
import struct
import unittest
from preflight import LAYOUTS, BOX, TFT, check_backup, check_app, SLOT


def app(project, version):
    image = bytearray(128)
    image[0:2] = b"\xe9\x01"
    image[12] = 9
    image[23] = 1
    image[28:32] = struct.pack("<I", 80)
    image[32:36] = b"2T\xcd\xab"
    image[48:48+len(version)] = version
    image[80:80+len(project)] = project
    image[127] = 0xef
    for byte in image[32:112]:
        image[127] ^= byte
    return image + sha256(image).digest()


def flash(board=BOX):
    data = bytearray(b"\xff") * (16 << 20)
    end = 0x8000
    for row in LAYOUTS[board]:
        struct.pack_into("<HBBII16sI", data, end, 0x50AA, *row, 0)
        end += 32
    data[end:end+2] = b"\xeb\xeb"
    data[end+16:end+32] = md5(data[0x8000:end]).digest()
    data[0xd000:0xd004] = b"\x01\0\0\0"
    data[0xd018:0xd020] = bytes.fromhex("020000009a984347")
    start = LAYOUTS[board][-3][2]
    data[start:start+160] = app(b"xiaozhi", b"2.4.2")
    data[start+160:start+160+len(board)] = board.encode()
    return data


class TestGate(unittest.TestCase):
    def test_square_board(self):
        dump = flash(TFT)
        check_backup(dump, TFT)
        image = app(b"grom_zhengchen", b"test")
        check_app(image, board=TFT)
        for args in [(dump, BOX), (flash(), TFT)]:
            with self.assertRaises(ValueError):
                check_backup(*args)
        for board, candidate in [(BOX, image), (TFT, app(b"grok_board", b"test"))]:
            with self.assertRaises(ValueError):
                check_app(candidate, board=board)
        for pos in (0x8080, 0xd000, 0xe001, 0x100030, 0x1000a0, 0x700000, 0xcfffff):
            dump[pos] ^= 1
            with self.assertRaises(ValueError):
                check_backup(dump, TFT)
            dump[pos] ^= 1

    def test_candidate(self):
        image = app(b"grok_board", b"bench")
        check_app(image)
        for offset in (0, 12, 32, 50, 80, 127, 150):
            bad = image.copy()
            bad[offset] ^= 1
            with self.assertRaises(ValueError):
                check_app(bad)
        with self.assertRaises(ValueError):
            check_app(image + bytes(SLOT))

    def test_backup(self):
        data = flash()
        check_backup(data)
        for offset in (0x8004,0x8068,0x80db,0xd000,0xd018,0xd01c,0xe000,0x20030,0x410000,0x7fffff):
            data[offset] ^= 1
            with self.assertRaises(ValueError):
                check_backup(data)
            data[offset] ^= 1


if __name__ == "__main__":
    unittest.main()
