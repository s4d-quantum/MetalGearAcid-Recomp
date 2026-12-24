import struct
import sys
import unittest
import zlib
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "mga"))
from overlay_link import LinkError, archive_member, linked_words  # noqa: E402

TEXT, DATA = 0x09000000, 0x09000100
MAIN = (0x08804000, 0x0893E750)


def image(words):
    memory = dict(words)
    return SimpleNamespace(
        lo=TEXT, mem=bytes(0x200), seg_vaddr=[TEXT, DATA], sites={},
        r32=lambda address: memory.get(address, 0),
    )


def table(*entries):
    return b"".join(struct.pack("<II", *entry) for entry in entries)


def archive(*members):
    data = struct.pack("<I", len(members))
    for name, content in members:
        data += name.encode() + b"\0"
        data += bytes(-len(data) % 4) + struct.pack("<I", len(content))
        data += bytes(-len(data) % 16) + content + b"\0"
    return struct.pack("<I", len(data)) + zlib.compress(data)


class OverlayLinkTests(unittest.TestCase):
    def test_links_calls_and_addresses(self):
        prx = image({
            TEXT: 0x0C000010,           # jal main+0x40
            TEXT + 4: 0x3C040000,       # lui a0, %hi(main data + 0x18b0)
            TEXT + 8: 0x3C050000,       # lui a1, the same address
            TEXT + 12: 0x248418B0,      # addiu a0, a0, %lo(...)
            TEXT + 16: 0x00000020,      # a pointer kept in the code segment
        })
        words = linked_words(prx, table(
            (0, 0x4), (4, 0x10005), (8, 0x10005), (12, 0x10006), (16, 0x2),
            (0, 0x102),                 # data is left to the game
        ), MAIN)
        address = MAIN[1] + 0x18B0
        high = (address + 0x8000) >> 16
        self.assertEqual(words, {
            TEXT: 0x0C000000 | (MAIN[0] + 0x40) >> 2,
            TEXT + 4: 0x3C040000 | high,
            TEXT + 8: 0x3C050000 | high,
            TEXT + 12: 0x24840000 | address & 0xFFFF,
            TEXT + 16: MAIN[0] + 0x20,
        })

    def test_carries_into_the_high_half(self):
        prx = image({TEXT: 0x3C040000, TEXT + 4: 0x8C840000})
        words = linked_words(prx, table((0, 0x10005), (4, 0x10006)), MAIN)
        self.assertEqual(words[TEXT], 0x3C040894)       # 0x0894 << 16 - 0x18b0
        self.assertEqual(words[TEXT + 4], 0x8C84E750)

    def test_rejects_what_the_game_would_not_do(self):
        prx = image({})
        for entries, message in (
            (((0, 0x7),), "unknown type"),
            (((0, 0x20004),), "unknown segment"),
            (((0x400, 0x4),), "outside"),
        ):
            with self.assertRaisesRegex(LinkError, message):
                linked_words(prx, table(*entries), MAIN)
        with self.assertRaisesRegex(LinkError, "multiple of 8"):
            linked_words(prx, b"1234", MAIN)
        prx.sites[TEXT] = 4
        with self.assertRaisesRegex(LinkError, "already relocated"):
            linked_words(prx, table((0, 0x4)), MAIN)

    def test_finds_the_table_in_the_stage_archive(self):
        blob = archive(("data.cnf", b"abc"), ("st99.rlc", b"12345678"), ("x.dar", b""))
        self.assertEqual(archive_member(blob, ".rlc"), b"12345678")
        with self.assertRaisesRegex(LinkError, "0 members"):
            archive_member(blob, ".gcx")


if __name__ == "__main__":
    unittest.main()
