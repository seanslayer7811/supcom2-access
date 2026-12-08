r"""Static analysis helpers for SupremeCommander2.exe (32-bit, image base 0x400000).

py -3.12 tools\pe.py rtti <regex>        vtables for RTTI classes matching regex
py -3.12 tools\pe.py vt <vtable hex> [n] list the first n virtual function addresses
py -3.12 tools\pe.py dis <va hex> [n]    disassemble n instructions
py -3.12 tools\pe.py str <regex>         string addresses + code that references them
py -3.12 tools\pe.py xref <va hex>       code that references a dword immediate
"""
import re
import struct
import sys

import capstone

EXE = r"C:\Program Files (x86)\Steam\steamapps\common\Supreme Commander 2\bin\SupremeCommander2.exe"


class PE:
    def __init__(self, path=EXE):
        self.data = open(path, "rb").read()
        d = self.data
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        nsec = struct.unpack_from("<H", d, pe + 6)[0]
        optsz = struct.unpack_from("<H", d, pe + 20)[0]
        self.base = struct.unpack_from("<I", d, pe + 24 + 28)[0]
        self.secs = []
        off = pe + 24 + optsz
        for i in range(nsec):
            name = d[off:off + 8].rstrip(b"\0").decode()
            vsz, va, rsz, raw = struct.unpack_from("<IIII", d, off + 8)
            self.secs.append((name, self.base + va, vsz, raw, rsz))
            off += 40
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = False

    def sec(self, name):
        return [s for s in self.secs if s[0] == name][0]

    def off(self, va):
        for name, sva, vsz, raw, rsz in self.secs:
            if sva <= va < sva + max(vsz, rsz):
                if va - sva >= rsz:
                    return None
                return raw + va - sva
        return None

    def va(self, off):
        for name, sva, vsz, raw, rsz in self.secs:
            if raw <= off < raw + rsz:
                return sva + off - raw
        return None

    def u32(self, va):
        o = self.off(va)
        return None if o is None else struct.unpack_from("<I", self.data, o)[0]

    def cstr(self, va):
        o = self.off(va)
        e = self.data.index(b"\0", o)
        return self.data[o:e].decode("latin1")

    def is_code(self, va):
        name, sva, vsz, raw, rsz = self.sec(".text")
        return sva <= va < sva + vsz

    def dwords_equal(self, value, secnames=(".rdata", ".data")):
        pat = struct.pack("<I", value)
        out = []
        for name, sva, vsz, raw, rsz in self.secs:
            if name not in secnames:
                continue
            blob = self.data[raw:raw + rsz]
            i = blob.find(pat)
            while i >= 0:
                if i % 4 == 0:
                    out.append(sva + i)
                i = blob.find(pat, i + 1)
        return out

    def code_refs(self, value):
        """Every place in .text whose bytes contain the dword (operand or immediate)."""
        name, sva, vsz, raw, rsz = self.sec(".text")
        blob = self.data[raw:raw + rsz]
        pat = struct.pack("<I", value)
        out = []
        i = blob.find(pat)
        while i >= 0:
            out.append(sva + i)
            i = blob.find(pat, i + 1)
        return out

    def rtti(self, regex):
        rx = re.compile(regex)
        res = []
        for m in re.finditer(rb"\.\?AV[\w@?$]+@@", self.data):
            name = m.group().decode()
            if not rx.search(name):
                continue
            td = self.va(m.start() - 8)
            for col in self.dwords_equal(td, (".rdata",)):
                col -= 12
                if self.u32(col) != 0:
                    continue
                offset = self.u32(col + 4)
                for slot in self.dwords_equal(col, (".rdata",)):
                    res.append((name, offset, slot + 4))
        return res

    def vtable(self, vt, n=80):
        out = []
        for i in range(n):
            f = self.u32(vt + 4 * i)
            if f is None or not self.is_code(f):
                break
            out.append(f)
        return out

    def dis(self, va, n=40):
        o = self.off(va)
        code = self.data[o:o + n * 16]
        lines = []
        for ins in self.md.disasm(code, va):
            extra = ""
            for m in re.finditer(r"0x([0-9a-f]{6,8})", ins.op_str):
                v = int(m.group(1), 16)
                try:
                    if self.off(v) is not None and not self.is_code(v):
                        s = self.cstr(v)
                        if len(s) >= 3 and all(32 <= ord(c) < 127 for c in s):
                            extra = '  ; "%s"' % s[:80]
                except ValueError:
                    pass
            lines.append("%08x  %-8s %s%s" % (ins.address, ins.mnemonic, ins.op_str, extra))
            if len(lines) >= n:
                break
        return lines

    def func_start(self, va, limit=0x4000):
        """Walk back to the nearest int3/nop padding before a likely prologue."""
        o = self.off(va)
        for i in range(o, max(o - limit, 0), -1):
            if self.data[i - 1] in (0xCC, 0x90, 0xC3) and self.data[i] in (0x55, 0x83, 0x81, 0x6A, 0x8B, 0x56, 0x53, 0x57, 0x64, 0x51, 0xA1, 0x68):
                if self.data[i - 1] != 0xC3 or self.data[i - 2] in (0xCC, 0x90):
                    return self.va(i)
        return None


def main():
    p = PE()
    cmd = sys.argv[1]
    if cmd == "rtti":
        for name, off, vt in p.rtti(sys.argv[2]):
            fs = p.vtable(vt)
            print("%-48s off=%-4d vtable=%08x  slots=%d" % (name, off, vt, len(fs)))
    elif cmd == "vt":
        vt = int(sys.argv[2], 16)
        n = int(sys.argv[3]) if len(sys.argv) > 3 else 80
        for i, f in enumerate(p.vtable(vt, n)):
            print("[%2d] +%03x %08x" % (i, i * 4, f))
    elif cmd == "dis":
        va = int(sys.argv[2], 16)
        n = int(sys.argv[3]) if len(sys.argv) > 3 else 40
        print("\n".join(p.dis(va, n)))
    elif cmd == "str":
        rx = re.compile(sys.argv[2].encode())
        for m in re.finditer(rb"[\x20-\x7e]{3,}\0", p.data):
            s = m.group()[:-1]
            if rx.search(s):
                va = p.va(m.start())
                refs = p.code_refs(va)
                drefs = p.dwords_equal(va)
                print("%08x %r code=%s data=%s" % (va, s.decode(), ["%08x" % r for r in refs[:8]], ["%08x" % r for r in drefs[:8]]))
    elif cmd == "xref":
        v = int(sys.argv[2], 16)
        for r in p.code_refs(v):
            print("%08x  func~%s" % (r, "%08x" % (p.func_start(r) or 0)))
        for r in p.dwords_equal(v):
            print("data %08x" % r)


if __name__ == "__main__":
    main()
