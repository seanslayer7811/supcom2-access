r"""Dump UserUnit objects of the running game by entity id (from the UI session map), for diffing.

py -3.12 tools\unitdump.py save <name> <id> [<id> ...]   saves analysis\units\<name>-<id>.bin (0x800 bytes)
py -3.12 tools\unitdump.py diff <a.bin> <b.bin> [...]     dwords that differ between groups (a,b,... each 'grp:file')
"""
import os
import struct
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0])
import peek

OUT = os.path.join(os.path.dirname(__file__), "..", "analysis", "units")


def u32(a):
    d = peek.read(a, 4)
    return struct.unpack("<I", d)[0] if d else None


def entity_map():
    session = u32(0x018CA63C)
    head = u32(session + 0x60)
    out = {}

    def walk(n, depth=0):
        if depth > 64 or not n:
            return
        nil = peek.read(n + 0x15, 1)
        if not nil or nil[0]:
            return
        walk(u32(n), depth + 1)
        out[u32(n + 0xC)] = u32(n + 0x10)
        walk(u32(n + 8), depth + 1)

    walk(u32(head + 4))
    return out


if sys.argv[1] == "save":
    os.makedirs(OUT, exist_ok=True)
    m = entity_map()
    for i in sys.argv[3:]:
        ent = m.get(int(i))
        if not ent:
            print(i, "not in map")
            continue
        open(os.path.join(OUT, "%s-%s.bin" % (sys.argv[2], i)), "wb").write(peek.read(ent, 0x800))
        print("saved", sys.argv[2], i, hex(ent))
elif sys.argv[1] == "diff":
    groups = {}
    for spec in sys.argv[2:]:
        g, f = spec.split(":", 1)
        groups.setdefault(g, []).append(open(f, "rb").read())
    names = sorted(groups)
    for off in range(0, 0x800, 4):
        vals = {g: [struct.unpack_from("<I", d, off)[0] for d in groups[g]] for g in names}
        # constant inside each group, different between groups
        if all(len(set(v)) == 1 for v in vals.values()) and len(set(v[0] for v in vals.values())) > 1:
            print("%03x  " % off + "  ".join("%s=%08x" % (g, vals[g][0]) for g in names))
