r"""Decompress Supreme Commander 2 .bdf scene files and dump readable strings.

Usage: py -3.12 -I tools\bdf.py <file.bdf | folder> [outdir]
Each file holds a plain header/table part and one or more zlib streams.
"""
import os
import re
import sys
import zlib


def parts(data):
    """Return list of (offset, kind, bytes): plain gaps and inflated streams."""
    out = []
    i = 0
    plain_start = 0
    while i < len(data) - 1:
        if data[i] == 0x78 and data[i + 1] in (0x01, 0x5E, 0x9C, 0xDA):
            z = zlib.decompressobj()
            try:
                body = z.decompress(data[i:])
            except zlib.error:
                i += 1
                continue
            if z.eof and len(body) > 16:
                if i > plain_start:
                    out.append((plain_start, "plain", data[plain_start:i]))
                out.append((i, "zlib", body))
                i = len(data) - len(z.unused_data)
                plain_start = i
                continue
        i += 1
    if plain_start < len(data):
        out.append((plain_start, "plain", data[plain_start:]))
    return out


def strings(blob, n=3):
    return [m.group().decode("ascii") for m in re.finditer(rb"[\x20-\x7e]{%d,}" % n, blob)]


def main():
    src = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else None
    files = []
    if os.path.isdir(src):
        for root, _, names in os.walk(src):
            files += [os.path.join(root, n) for n in names if n.endswith(".bdf")]
    else:
        files = [src]
    for f in files:
        data = open(f, "rb").read()
        lines = []
        for k, (off, kind, blob) in enumerate(parts(data)):
            lines.append("== %s at 0x%x, %d bytes" % (kind, off, len(blob)))
            lines += strings(blob, 4 if kind == "plain" else 3)
            if out and kind == "zlib":
                os.makedirs(out, exist_ok=True)
                base = os.path.basename(f).replace(".win.bdf", "")
                open(os.path.join(out, "%s.%d.bin" % (base, k)), "wb").write(blob)
        if out:
            base = os.path.basename(f).replace(".win.bdf", "")
            open(os.path.join(out, base + ".txt"), "w").write("\n".join(lines))
        else:
            print(f)
            print("\n".join(lines))


if __name__ == "__main__":
    main()
