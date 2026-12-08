"""Read memory of the running SupremeCommander2.exe (32-bit) for investigation.

py -3.12 tools\\peek.py str <addr hex> [...]    MSVC std::string at each address
py -3.12 tools\\peek.py hex <addr hex> <len>     hex dump
"""
import ctypes
import ctypes.wintypes as wt
import struct
import subprocess
import sys

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.OpenProcess.restype = wt.HANDLE


def pid():
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq SupremeCommander2.exe", "/FO", "CSV", "/NH"], capture_output=True, text=True).stdout
    return int(out.split(",")[1].strip('"'))


h = k32.OpenProcess(0x0010 | 0x0400, False, pid())


def read(addr, n):
    buf = ctypes.create_string_buffer(n)
    got = ctypes.c_size_t()
    if not k32.ReadProcessMemory(h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)):
        return None
    return buf.raw[:got.value]


def std_string(addr):
    raw = read(addr, 0x1C)
    if not raw:
        return None
    size, cap = struct.unpack_from("<II", raw, 0x14)
    if size > 4096:
        return None
    if cap >= 16:
        ptr = struct.unpack_from("<I", raw, 4)[0]
        return read(ptr, size).decode("latin1")
    return raw[4:4 + size].decode("latin1")


if __name__ == "__main__":
    if sys.argv[1] == "str":
        for a in sys.argv[2:]:
            print(a, repr(std_string(int(a, 16))))
    elif sys.argv[1] == "hex":
        a, n = int(sys.argv[2], 16), int(sys.argv[3], 16)
        d = read(a, n)
        for i in range(0, len(d), 16):
            print("%08x  %s" % (a + i, " ".join("%02x" % b for b in d[i:i + 16])))
