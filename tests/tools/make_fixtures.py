# SPDX-License-Identifier: GPL-3.0-or-later
"""Generates the synthetic PSARC fixtures (independent of the C library).

Usage: python3 -I make_fixtures.py OUTDIR [standard|evil|dup-path]

NOTE: flags0.psarc encodes an ASSUMPTION (digest = MD5 of the path as stored, relative paths); it is not
evidence from a real archive. LZMA blocks use the .lzma "alone" container; also unverified against real archives.
"""
import hashlib, lzma, os, random, struct, sys, zlib


def block_width(bs):
    return 2 if bs <= 65536 else 3 if bs <= 16777216 else 4


def digest(path, flags):
    p = path.upper() if flags & 1 else path
    return hashlib.md5(p.encode()).digest()


def compress(comp, data, level=9):
    if comp == "zlib":
        return zlib.compress(data, level)
    return lzma.compress(data, format=lzma.FORMAT_ALONE, preset=6)


def build(entries, comp="zlib", flags=3, bs=65536, version=(1, 4), force_raw=(), raw_digest=None, eol="\n", trailing_eol=False):
    """entries: list of (path, data, share_with_index_or_None). Returns archive bytes.
    Paths are stored exactly as given. raw_digest: optional override fn(path)->16 bytes."""
    names = [e[0] for e in entries]
    manifest = (eol.join(names) + (eol if trailing_eol and names else "")).encode()   # eol/trailing_eol: odd-but-tolerated manifests
    w = block_width(bs)
    sizes, blob = [], bytearray()
    state = {}

    def put(data, raw_only):
        first = len(sizes); off = len(blob)
        for i in range(0, len(data), bs):
            chunk = data[i:i + bs]
            c = chunk if raw_only else compress(comp, chunk)
            if len(c) >= len(chunk):
                c = chunk
            sizes.append(0 if len(c) == bs else len(c))
            blob.extend(c)
        return first, off

    mf = put(manifest, False)
    toc = [(bytes(16), mf[0], len(manifest), mf[1])]
    placed = {}
    for idx, (path, data, share) in enumerate(entries):
        if share is not None:
            first, off = placed[share]
        else:
            raw_only = len(data) < 100 or path in force_raw
            first, off = put(data, raw_only)
        placed[idx] = (first, off)
        d = raw_digest(path) if raw_digest else digest(path, flags)
        toc.append((d, first, len(data), off))
    n = len(toc)
    table = b"".join(s.to_bytes(w, "big") for s in sizes)
    toclen = 32 + n * 30 + len(table)
    hdr = struct.pack(">4sI4sIIIII", b"PSAR", (version[0] << 16) | version[1], comp.encode(), toclen, 30, n, bs, flags)
    body = b"".join(d + struct.pack(">I", f) + s.to_bytes(5, "big") + (o + toclen).to_bytes(5, "big") for d, f, s, o in toc)
    return hdr + body + table + bytes(blob)


def write_set(outdir, name, entries, expected=True, **kw):
    open(os.path.join(outdir, name + ".psarc"), "wb").write(build(entries, **kw))
    if not expected:      # hostile paths must never be materialised by the generator itself
        return
    exp = os.path.join(outdir, name + ".expected")
    for path, data, share in entries:
        p = os.path.join(exp, path.lstrip("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(data)


def pattern(n):
    line = b"PSARC fixture pattern line %d\n"
    out = b"".join(line % (i % 50) for i in range(n // 20 + 8))
    return out[:n]


def standard(outdir):
    rnd = random.Random(7)
    rnd2 = random.Random(11)
    big = pattern(150000)
    basic = [
        ("/a.txt", b"hello\n", None),
        ("/dir/big.bin", big, None),
        ("/dir/rand.bin", bytes(rnd.getrandbits(8) for _ in range(70000)), None),
        ("/dir/dup.bin", big, 1),
        ("/empty.txt", b"", None),
        ("/exact.bin", bytes(rnd2.getrandbits(8) for _ in range(131072)), None),
    ]
    write_set(outdir, "basic_zlib_f3", basic, comp="zlib", flags=3)
    write_set(outdir, "lzma_f3", [("/one.txt", pattern(3000), None), ("/two/b.bin", pattern(90000), None)], comp="lzma", flags=3)
    # flags 0: relative paths, digest = MD5 of path as stored (ASSUMPTION, see header note)
    write_set(outdir, "flags0", [("x.txt", pattern(500), None), ("sub/Y.bin", pattern(70000), None)], comp="zlib", flags=0)
    write_set(outdir, "empty", [], comp="zlib", flags=3)
    # the same path listed twice (the wiki notes some archives do this)
    write_set(outdir, "dup_path", [("/same.txt", b"one", None), ("/other.txt", b"two", None), ("/same.txt", b"three", None)],
              comp="zlib", flags=3, expected=False)
    # manifests some tools write: one trailing newline, and CRLF line ends
    two = [("/a.txt", b"hello\n", None), ("/b/c.txt", pattern(2000), None)]
    write_set(outdir, "trailing_nl", two, comp="zlib", flags=3, trailing_eol=True)
    write_set(outdir, "crlf", two, comp="zlib", flags=3, eol="\r\n", trailing_eol=True)
    # paths that must never be extracted outside the destination
    write_set(outdir, "evil", [("/../escape.txt", b"pwned", None), ("/x/../../escape2.txt", b"pwned2", None),
                               ("/ok.txt", b"fine", None)], comp="zlib", flags=3, expected=False)


if __name__ == "__main__":
    out = sys.argv[1]
    what = sys.argv[2] if len(sys.argv) > 2 else "standard"
    os.makedirs(out, exist_ok=True)
    if what == "standard":
        standard(out)
    else:
        print("unknown set", what); sys.exit(2)
