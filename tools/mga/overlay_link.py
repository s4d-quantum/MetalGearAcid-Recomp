"""The game's own link step for stage overlays, done before code generation.

After loading a stage overlay the main program patches it with a table from the
stage's `_zar` archive (`<stage>.rlc`): calls into the main program and
addresses of its data. The patched words only depend on where the main program
is loaded, so native code can be generated from the finished overlay.

Formats and algorithm: docs/re/overlay_abi.md and docs/re/formats/{zar,rlc}.md
of the acid-remix project.
"""

import struct
import zlib

R_MIPS_32, R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16 = 2, 4, 5, 6


class LinkError(ValueError):
    pass


def _aligned(value, alignment):
    return (value + alignment - 1) & ~(alignment - 1)


def archive_member(blob, suffix):
    """The one file of a `_zar` archive whose name ends in suffix."""
    (size,) = struct.unpack_from("<I", blob, 0)
    data = zlib.decompress(blob[4:])
    if len(data) != size:
        raise LinkError(f"_zar holds {len(data)} bytes, not {size}")
    (count,) = struct.unpack_from("<I", data, 0)
    offset = 4
    found = []
    for _ in range(count):
        end = data.index(b"\0", offset)
        name = data[offset:end].decode("ascii")
        header = _aligned(end + 1, 4)
        (length,) = struct.unpack_from("<I", data, header)
        start = _aligned(header + 4, 16)
        if start + length > len(data):
            raise LinkError(f"_zar member {name} is cut off")
        if name.lower().endswith(suffix):
            found.append(data[start:start + length])
        offset = start + length + 1
    if len(found) != 1:
        raise LinkError(f"_zar has {len(found)} members ending in {suffix}")
    return found[0]


def _signed16(value):
    return value - 0x10000 if value & 0x8000 else value


def linked_words(prx, table, main_bases):
    """Runs the game's linker on a relocated overlay image.

    prx: psp-recomp's prxload.Prx after relocate(). Returns {address: word} for
    the overlay's code segment; data words are left to the game.
    """
    if len(table) % 8:
        raise LinkError("link table size is not a multiple of 8")
    entries = list(struct.iter_unpack("<II", table))
    memory = {}

    def read(address):
        return memory[address] if address in memory else prx.r32(address)

    for index, (offset, info) in enumerate(entries):
        kind, target, source = info & 0xFF, info >> 8 & 0xFF, info >> 16 & 0xFF
        if target >= len(prx.seg_vaddr) or source >= len(main_bases):
            raise LinkError(f"entry {index}: unknown segment in 0x{info:08x}")
        address = prx.seg_vaddr[target] + offset
        if address & 3 or not prx.lo <= address <= prx.lo + len(prx.mem) - 4:
            raise LinkError(f"entry {index}: 0x{offset:x} is outside the overlay")
        if address in prx.sites and target == 0:
            raise LinkError(f"entry {index}: 0x{address:08x} is already relocated")
        word, base = read(address), main_bases[source]
        if kind == R_MIPS_32:
            word = (word + base) & 0xFFFFFFFF
        elif kind == R_MIPS_26:
            word = word & 0xFC000000 | (word + (base >> 2)) & 0x03FFFFFF
        elif kind == R_MIPS_LO16:
            word = word & 0xFFFF0000 | (word + base) & 0xFFFF
        elif kind == R_MIPS_HI16:
            low = next(
                (o for o, i in entries[index + 1:] if i & 0xFF == R_MIPS_LO16),
                offset,
            )
            # The table is read before its low half is patched.
            full = (word << 16) + _signed16(read(prx.seg_vaddr[target] + low) & 0xFFFF) + base
            word = word & 0xFFFF0000 | (full + 0x8000) >> 16 & 0xFFFF
        else:
            raise LinkError(f"entry {index}: unknown type {kind}")
        memory[address] = word

    code_end = prx.seg_vaddr[1] if len(prx.seg_vaddr) > 1 else prx.lo + len(prx.mem)
    return {a: w for a, w in memory.items() if a < code_end}
