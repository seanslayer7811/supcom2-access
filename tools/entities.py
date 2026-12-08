r"""List the UI session's entity map (CWldSession at [018CA63C], std::map<int, UserEntity*> at +5C) in the
running game, with each entity's class (from its vtable's RTTI) and a few raw fields.

py -3.12 tools\entities.py [offset hex to dump, e.g. 0 100]
"""
import struct
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0])
import peek
from pe import PE

pe = PE()


def u32(a):
    d = peek.read(a, 4)
    return struct.unpack("<I", d)[0] if d else None


def rtti_name(vt):
    col = u32(vt - 4)
    if not col:
        return "?"
    td = u32(col + 12)
    d = peek.read(td + 8, 80)
    return d.split(b"\0")[0].decode("latin1") if d else "?"


session = u32(0x018CA63C)
head = u32(session + 0x60)
size = u32(session + 0x64)
print("session %08x head %08x size %d" % (session, head, size))
out = []


def walk(n, depth=0):
    if depth > 64 or n is None:
        return
    isnil = peek.read(n + 0x15, 1)
    if not isnil or isnil[0]:
        return
    walk(u32(n), depth + 1)
    out.append((u32(n + 0xC), u32(n + 0x10)))
    walk(u32(n + 8), depth + 1)


walk(u32(head + 4))
dump = [int(x, 16) for x in sys.argv[1:3]] if len(sys.argv) > 2 else None
for key, ent in out:
    vt = u32(ent)
    print("id %10d (%08x)  ent %08x  %s" % (key, key, ent, rtti_name(vt)))
    if dump:
        d = peek.read(ent + dump[0], dump[1])
        for i in range(0, len(d), 16):
            print("      +%03x  %s" % (dump[0] + i, " ".join("%08x" % struct.unpack_from("<I", d, i + j)[0] for j in range(0, 16, 4))))
