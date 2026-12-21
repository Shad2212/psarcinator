# SPDX-License-Identifier: GPL-3.0-or-later
"""Asserts the committed fixtures have the shapes the C tests rely on (uses the independent reader)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import psarc_ref

fx = sys.argv[1]
fails = 0
def check(cond, msg):
    global fails
    if not cond:
        print("FAIL:", msg); fails += 1

for name in ("basic_zlib_f3", "lzma_f3", "flags0", "empty", "evil", "dup_path", "trailing_nl", "crlf"):
    a = psarc_ref.read_archive(os.path.join(fx, name + ".psarc"))
    check(a["validation_errors"] == [], f"{name}: {a['validation_errors']}")

b = psarc_ref.read_archive(os.path.join(fx, "basic_zlib_f3.psarc"))
check(b["header"]["entries"] == 7, "basic has 7 TOC entries (manifest + 6)")
check(b["header"]["flags"] == 3 and b["header"]["block_size"] == 65536, "basic flags/block size")
by = {e["path"]: e for e in b["entries"]}
check(by["/dir/big.bin"]["offset"] == by["/dir/dup.bin"]["offset"], "dup shares offset with big")
check(by["/dir/big.bin"]["first_block"] == by["/dir/dup.bin"]["first_block"], "dup shares first block")
check(by["/a.txt"]["store"] == "raw", "a.txt raw")
check(by["/dir/big.bin"]["store"] == "compressed", "big compressed")
check(by["/dir/rand.bin"]["store"] == "raw", "rand raw")
check(by["/empty.txt"]["size"] == 0, "empty size 0")
check(by["/exact.bin"]["size"] == 131072, "exact size")
check(b["hash_rule"] == ("upper", True), f"basic hash rule {b['hash_rule']}")
l = psarc_ref.read_archive(os.path.join(fx, "lzma_f3.psarc"))
check(l["header"]["comp"] == b"lzma", "lzma tag")
f0 = psarc_ref.read_archive(os.path.join(fx, "flags0.psarc"))
check(f0["header"]["flags"] == 0 and f0["hash_rule"] == ("none", False), f"flags0 rule {f0['hash_rule']}")
e = psarc_ref.read_archive(os.path.join(fx, "empty.psarc"))
check(e["header"]["entries"] == 1 and len(e["entries"]) == 0, "empty archive")
# expected trees match decoded content
for name in ("basic_zlib_f3", "lzma_f3", "flags0"):
    a = psarc_ref.read_archive(os.path.join(fx, name + ".psarc"))
    for ent in a["entries"]:
        p = os.path.join(fx, name + ".expected", ent["path"].lstrip("/"))
        check(os.path.exists(p) and open(p, "rb").read() == ent["data"], f"{name}: expected tree mismatch {ent['path']}")
for name in ("trailing_nl", "crlf"):
    a = psarc_ref.read_archive(os.path.join(fx, name + ".psarc"))
    check([e["path"] for e in a["entries"]] == ["/a.txt", "/b/c.txt"], f"{name}: names")
sys.exit(1 if fails else 0)
