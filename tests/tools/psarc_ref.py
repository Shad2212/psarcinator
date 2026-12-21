# SPDX-License-Identifier: GPL-3.0-or-later
"""Independent PSARC reference reader/validator (stdlib only). Written from the spec, not from the C code.

Usage: python3 -I psarc_ref.py validate ARCHIVE [ARCHIVE...]   (exit 0 only if everything checks out)
"""
import hashlib, lzma, struct, sys, zlib

RULES = [("upper", True), ("none", True), ("lower", True), ("upper", False), ("none", False), ("lower", False)]


def _apply(rule, path):
    case, slash = rule
    p = path.upper() if case == "upper" else path.lower() if case == "lower" else path
    if slash and not p.startswith("/"):
        p = "/" + p
    if not slash and p.startswith("/"):
        p = p[1:]
    return p


def block_width(bs):
    return 2 if bs <= 65536 else 3 if bs <= 16777216 else 4


def _decode_block(comp, raw, want):
    if len(raw) == want:
        return raw, "raw"
    if comp == b"zlib":
        out = zlib.decompress(raw)
    elif comp == b"lzma":
        out = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE).decompress(raw)
    else:
        raise ValueError("unknown compression %r" % comp)
    if len(out) != want:
        raise ValueError("decoded block has wrong length")
    return out, "compressed"


def read_archive(path):
    d = open(path, "rb").read()
    errs = []
    magic, ver, comp, toclen, esz, cnt, bs, flags = struct.unpack(">4sI4sIIIII", d[:32])
    if magic != b"PSAR":
        raise ValueError("bad magic")
    hdr = dict(version=(ver >> 16, ver & 0xFFFF), comp=comp, toc_length=toclen, entry_size=esz,
               entries=cnt, block_size=bs, flags=flags)
    raw = []
    for i in range(cnt):
        o = 32 + i * esz
        raw.append((d[o:o + 16], struct.unpack(">I", d[o + 16:o + 20])[0],
                    int.from_bytes(d[o + 20:o + 25], "big"), int.from_bytes(d[o + 25:o + 30], "big")))
    w = block_width(bs)
    table = d[32 + cnt * esz:toclen]
    bsz = [int.from_bytes(table[i:i + w], "big") for i in range(0, len(table), w)]

    def read_entry(e):
        _, bi, size, off = e
        out, p, rem, i, kinds = [], off, size, bi, set()
        while rem > 0:
            c = bsz[i] or bs
            want = min(bs, rem)
            blk, kind = _decode_block(comp, d[p:p + c], want)
            kinds.add(kind); out.append(blk); p += c; rem -= want; i += 1
        store = "empty" if size == 0 else "raw" if kinds == {"raw"} else "compressed" if kinds == {"compressed"} else "mixed"
        return b"".join(out), store

    manifest, _ = read_entry(raw[0]) if cnt else (b"", "empty")
    text = manifest.decode()
    if text.endswith("\n"):                      # tolerated: one trailing newline (LF or CRLF)
        text = text[:-1]
    names = [n[:-1] if n.endswith("\r") else n for n in text.split("\n")] if manifest else []
    if len(names) != max(cnt - 1, 0):
        errs.append("manifest has %d names for %d entries" % (len(names), cnt - 1))
    if cnt and raw[0][0] != bytes(16):
        errs.append("manifest digest is not zero")
    rule = None
    for r in RULES:
        if all(hashlib.md5(_apply(r, n).encode()).digest() == raw[i + 1][0] for i, n in enumerate(names)):
            rule = r; break
    if names and rule is None:
        errs.append("no hash rule matches")
    ents = []
    for i, n in enumerate(names):
        try:
            data, store = read_entry(raw[i + 1])
            if len(data) != raw[i + 1][2]:
                errs.append("size mismatch " + n)
        except Exception as ex:
            errs.append("%s: %s" % (n, ex)); data, store = b"", "error"
        ents.append(dict(path=n, size=raw[i + 1][2], offset=raw[i + 1][3], first_block=raw[i + 1][1], data=data, store=store))
    return dict(header=hdr, entries=ents, hash_rule=rule, validation_errors=errs)


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] != "validate":
        print(__doc__); sys.exit(2)
    bad = 0
    for p in sys.argv[2:]:
        try:
            a = read_archive(p)
            errs = a["validation_errors"]
        except Exception as ex:
            errs = [str(ex)]
        print(("OK   " if not errs else "FAIL ") + p + ("" if not errs else ": " + "; ".join(errs)))
        bad += bool(errs)
    sys.exit(1 if bad else 0)
