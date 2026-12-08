r"""List the Lua functions the executable registers, by Lua state list.

Each registration is a small init function:  mov eax,[LIST] ... mov [rec+4],name ; mov [rec+8],class ;
mov [rec+C],description ; mov [LIST],eax ; mov [rec+14],function.  LIST 01528298 is the UI (user) state,
0152933C the sim state, 01528288 both/core.
py -3.12 tools\luafuncs.py [list hex] > analysis\lua-functions.txt
"""
import re
import struct
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0])
from pe import PE

p = PE()
name, sva, vsz, raw, rsz = p.sec(".text")
code = p.data[raw:raw + rsz]
want = int(sys.argv[1], 16) if len(sys.argv) > 1 else None
lists = {0x01528298: "user", 0x0152933C: "sim", 0x01528288: "core"}
rows = []
# mov eax, [imm32]  = A1 imm32
for m in re.finditer(rb"\xA1(....)", code, re.S):
    lst = struct.unpack("<I", m.group(1))[0]
    if lst not in lists and (want is None or lst != want):
        continue
    if want is not None and lst != want:
        continue
    start = m.start()
    window = code[start:start + 80]
    # the name/class/description moves: C7 05 addr imm32
    imms = [struct.unpack_from("<II", window, i + 2) for i in range(len(window) - 10) if window[i] == 0xC7 and window[i + 1] == 0x05]
    strs = []
    for addr, imm in imms[:4]:
        try:
            s = p.cstr(imm)
        except Exception:
            continue
        if s and all(32 <= ord(c) < 127 for c in s):
            strs.append(s)
    if len(strs) >= 3:
        rows.append((lists.get(lst, "%08x" % lst), strs[1], strs[0], strs[2]))
for r in sorted(set(rows)):
    print("%-5s %-16s %-40s %s" % r)
