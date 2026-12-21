# SPDX-License-Identifier: GPL-3.0-or-later
"""End-to-end tests of the psarc command-line tool. Usage: test_cli.py PSARC_EXE FIXTURES_DIR [REF_PY]"""
import os, shutil, subprocess, sys, tempfile, unittest

EXE, FX = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
REF = sys.argv[3] if len(sys.argv) > 3 else None
del sys.argv[1:]

def run(*args, env=None, cwd=None, stdin=None):
    e = dict(os.environ); e.pop("COLUMNS", None)
    if env: e.update(env)
    p = subprocess.run([EXE, *args], capture_output=True, text=True, env=e, cwd=cwd, timeout=120)
    return p.returncode, p.stdout, p.stderr

def tree(root):
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            full = os.path.join(d, f); out[os.path.relpath(full, root).replace(os.sep, "/")] = open(full, "rb").read()
    return out

class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="psarc_cli_")
        self.cfg = os.path.join(self.tmp, "cfg", "config.ini")
        self.env = {"PSARC_CONFIG": self.cfg}
    def tearDown(self): shutil.rmtree(self.tmp, ignore_errors=True)
    def fx(self, n): return os.path.join(FX, n)
    def validate(self, path):
        if REF:
            r = subprocess.run([sys.executable, "-I", REF, "validate", path], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

class Branding(Base):
    def test_version(self):
        rc, out, err = run("--version", env=self.env)
        self.assertEqual((rc, out.strip()), (0, "PSARCinator 1.0.0"), err)

    def test_help_names_the_tool(self):
        rc, out, _ = run("--help", env=self.env)
        self.assertEqual(rc, 0); self.assertTrue(out.startswith("Usage: psarcinator"), out[:60])

    def test_errors_use_the_new_name(self):
        rc, out, err = run("-l", "/nonexistent/x.psarc", env=self.env)
        self.assertEqual(rc, 1); self.assertTrue(err.startswith("psarcinator: "), err)
        rc, out, err = run("--bogus", env=self.env)
        self.assertEqual(rc, 2); self.assertTrue(err.startswith("psarcinator: "), err); self.assertIn("psarcinator --help", err)

    def test_executable_name(self):
        self.assertTrue(os.path.basename(EXE).startswith("psarcinator"), EXE)

    def test_license_headers(self):
        root = os.path.abspath(os.path.join(FX, "..", ".."))
        bad = []
        for sub in ("lib", "cli", "gui", "tests", ".github"):
            for d, dirs, files in os.walk(os.path.join(root, sub)):
                if "fixtures" in d.split(os.sep): continue
                for f in files:
                    if f.endswith((".c", ".h", ".cpp", ".py", ".yml")):
                        head = open(os.path.join(d, f), encoding="utf-8").read(400).splitlines()[:2]
                        if not any("SPDX-License-Identifier: GPL-3.0-or-later" in l for l in head): bad.append(os.path.relpath(os.path.join(d, f), root))
        self.assertEqual(bad, [])
        self.assertTrue(open(os.path.join(root, "LICENSE")).read().startswith("                    GNU GENERAL PUBLIC LICENSE"))

class CliChanges(Base):
    def test_help_has_no_verbose_flag(self):
        out = run("--help", env=self.env)[1]
        self.assertNotIn("-v ", out); self.assertNotIn("verbose", out)
        self.assertIn("-ie", out); self.assertIn("--arc-version", out)

    def test_command_help_exits_zero(self):
        for cmd in ("-l", "-e", "-c", "-cf"):
            rc, out, _ = run(cmd, "--help", env=self.env); self.assertEqual(rc, 0, cmd); self.assertIn("Usage: psarcinator", out)

    def test_dump_short_has_no_entry_lines(self):
        out = run("-i", self.fx("basic_zlib_f3.psarc"), env=self.env)[1]
        self.assertIn("hash rule:", out); self.assertIn("shared entries: 2", out)
        self.assertNotIn("/dir/big.bin", out); self.assertNotIn("compressed", out)

    def test_dump_entries(self):
        for args in (("-ie",), ("dump", "--entries"), ("-i", "--entries")):
            rc, out, err = run(*args, self.fx("basic_zlib_f3.psarc"), env=self.env)
            self.assertEqual(rc, 0, err)
            lines = [l for l in out.splitlines() if l.split(" ", 1)[0].isdigit()]
            self.assertEqual(len(lines), 6, out)
            by = {l.split(" ", 4)[4]: l.split(" ", 4)[:4] for l in lines}
            self.assertEqual(by["/dir/big.bin"], ["1", "150000", "compressed", "shared"])
            self.assertEqual(by["/a.txt"][2:], ["raw", "-"]); self.assertEqual(by["/empty.txt"][2], "empty")

    def test_create_arc_version(self):
        d = os.path.join(self.tmp, "src"); os.makedirs(d); open(os.path.join(d, "f.txt"), "wb").write(b"hi")
        a = os.path.join(self.tmp, "v.psarc")
        rc, _, err = run("-c", a, d, "--arc-version", "1.3", env=self.env); self.assertEqual(rc, 0, err)
        self.assertEqual(open(a, "rb").read(8)[4:8], b"\x00\x01\x00\x03")
        self.assertIn("version: 1.3", run("-i", a, env=self.env)[1])
        self.assertEqual(run("-c", a + "2", d, "--arc-version", "x", env=self.env)[0], 2)
        self.assertEqual(run("-c", a + "2", d, "--arc-version", "2.0", env=self.env)[0], 1)

    def test_extract_directory_prefix(self):
        out = os.path.join(self.tmp, "o")
        rc, so, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", out, "/dir", env=self.env); self.assertEqual(rc, 0, err)
        self.assertEqual(sorted(tree(out)), ["dir/big.bin", "dir/dup.bin", "dir/rand.bin"])
        out2 = os.path.join(self.tmp, "o2")
        rc, so, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", out2, "/di", env=self.env)
        self.assertEqual(rc, 1); self.assertIn("/di", err); self.assertFalse(os.path.exists(out2))

    def test_remove_directory(self):
        d = os.path.join(self.tmp, "w"); os.makedirs(d); a = os.path.join(d, "a.psarc"); shutil.copy(self.fx("basic_zlib_f3.psarc"), a)
        rc, out, err = run("-r", a, "/dir", env=self.env); self.assertEqual(rc, 0, err); self.assertIn("removed 3", out)
        self.assertEqual(sorted(l.split(" ", 1)[1] for l in run("-l", a, env=self.env)[1].splitlines()), ["/a.txt", "/empty.txt", "/exact.bin"])
        self.validate(a)

    def test_double_dash(self):
        rc, _, err = run("-e", "--", self.fx("basic_zlib_f3.psarc"), "-weird-name", env=self.env)
        self.assertEqual(rc, 1); self.assertIn("-weird-name", err)

    def test_config_all_keys(self):
        for k, v in (("extract-dir", "/e"), ("build-dir", "/b"), ("save-mode", "build_dir"), ("log-enabled", "0"),
                     ("expand-levels", "-1"), ("size-units", "decimal")):
            self.assertEqual(run("-cf", "set", k, v, env=self.env)[0], 0, k)
            rc, out, _ = run("-cf", "get", k.replace("-", "_"), env=self.env); self.assertEqual((rc, out.strip()), (0, v), k)
        show = run("-cf", "show", env=self.env)[1]
        for k in ("extract-dir", "build-dir", "save-mode", "log-enabled", "expand-levels", "size-units"): self.assertIn(k + ":", show)
        self.assertEqual(run("-cf", "set", "expand-levels", "11", env=self.env)[0], 2)
        self.assertEqual(run("-cf", "set", "size-units", "furlongs", env=self.env)[0], 2)
        self.assertEqual(run("-cf", "unset", "expand-levels", env=self.env)[0], 0)
        self.assertEqual(run("-cf", "get", "expand-levels", env=self.env)[1].strip(), "2")

class ReadCommands(Base):
    def test_list(self):
        for cmd in ("-l", "list"):
            rc, out, err = run(cmd, self.fx("basic_zlib_f3.psarc"), env=self.env)
            self.assertEqual(rc, 0, err)
            lines = out.strip().splitlines()
            self.assertEqual(len(lines), 6)
            self.assertIn("150000 /dir/big.bin", lines)
            self.assertIn("0 /empty.txt", lines)

    def test_dump(self):
        rc, out, err = run("-i", self.fx("basic_zlib_f3.psarc"), env=self.env)
        self.assertEqual(rc, 0, err)
        for want in ("hash rule: upper, leading slash", "entries: 6", "compression: zlib", "block size: 65536", "flags: 3"):
            self.assertIn(want, out)
        self.assertNotIn("unverified", out.lower())
        rc, out, _ = run("-i", self.fx("flags0.psarc"), env=self.env)
        self.assertIn("unverified", out.lower()); self.assertIn("hash rule: as stored, no leading slash", out)

    def test_extract_matches_expected(self):
        out = os.path.join(self.tmp, "o")
        rc, so, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", out, env=self.env)
        self.assertEqual(rc, 0, err)
        want = tree(self.fx("basic_zlib_f3.expected"))
        self.assertEqual(tree(out), want)

    def test_extract_selected(self):
        out = os.path.join(self.tmp, "o")
        rc, so, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", out, "/a.txt", env=self.env)
        self.assertEqual(rc, 0, err)
        self.assertEqual(list(tree(out)), ["a.txt"])
        rc, so, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", out, "/nope.txt", env=self.env)
        self.assertEqual(rc, 1); self.assertIn("nope.txt", err)

    def test_errors_and_usage(self):
        self.assertEqual(run("-l", os.path.join(self.tmp, "missing.psarc"), env=self.env)[0], 1)
        self.assertEqual(run(env=self.env)[0], 2)
        self.assertEqual(run("-zz", "x", env=self.env)[0], 2)
        self.assertEqual(run("-l", env=self.env)[0], 2)
        rc, out, err = run("--help", env=self.env); self.assertEqual(rc, 0); self.assertIn("-ch", out)
        bad = os.path.join(self.tmp, "bad.psarc"); open(bad, "wb").write(b"not an archive at all, just text.....")
        rc, out, err = run("-l", bad, env=self.env); self.assertEqual(rc, 1); self.assertIn("psarc", err)

class Config(Base):
    def test_set_get_unset(self):
        self.assertEqual(run("-cf", "set", "extract-dir", "/some/where", env=self.env)[0], 0)
        rc, out, _ = run("-cf", "get", "extract-dir", env=self.env); self.assertEqual((rc, out.strip()), (0, "/some/where"))
        rc, out, _ = run("-cf", "show", env=self.env); self.assertIn("/some/where", out); self.assertIn(self.cfg, out)
        self.assertEqual(run("-cf", "unset", "extract-dir", env=self.env)[0], 0)
        rc, out, _ = run("-cf", "get", "extract-dir", env=self.env); self.assertEqual((rc, out.strip()), (0, ""))
        self.assertEqual(run("-cf", "set", "bogus", "x", env=self.env)[0], 2)
        self.assertEqual(run("-cf", "get", "bogus", env=self.env)[0], 2)
        self.assertEqual(run("-cf", "set", "build-dir", env=self.env)[0], 2)
        self.assertEqual(run("-cf", env=self.env)[0], 2)

    def test_default_extract_dir(self):
        d = os.path.join(self.tmp, "defaults")
        run("-cf", "set", "extract-dir", d, env=self.env)
        rc, _, err = run("-e", self.fx("basic_zlib_f3.psarc"), env=self.env); self.assertEqual(rc, 0, err)
        self.assertEqual(tree(os.path.join(d, "basic_zlib_f3")), tree(self.fx("basic_zlib_f3.expected")))
        explicit = os.path.join(self.tmp, "explicit")
        rc, _, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", explicit, env=self.env); self.assertEqual(rc, 0, err)
        self.assertEqual(tree(explicit), tree(self.fx("basic_zlib_f3.expected")))     # -o wins, no stem folder
        self.assertFalse(os.path.exists(os.path.join(explicit, "basic_zlib_f3")))

    def test_fallback_is_cwd_stem(self):
        work = os.path.join(self.tmp, "work"); os.makedirs(work)
        rc, _, err = run("-e", self.fx("basic_zlib_f3.psarc"), env=self.env, cwd=work); self.assertEqual(rc, 0, err)
        self.assertEqual(tree(os.path.join(work, "basic_zlib_f3")), tree(self.fx("basic_zlib_f3.expected")))

class WriteCommands(Base):
    def copy_fx(self, name="basic_zlib_f3.psarc"):
        d = os.path.join(self.tmp, "work"); os.makedirs(d, exist_ok=True)
        dst = os.path.join(d, name); shutil.copy(self.fx(name), dst); return dst

    def info(self, path):
        rc, out, err = run("-i", path, env=self.env); self.assertEqual(rc, 0, err)
        keep = ("compression:", "block size:", "flags:")
        return [l for l in out.splitlines() if l.startswith(keep)]

    def test_create_bare_name_uses_build_dir(self):
        bd = os.path.join(self.tmp, "builds")
        run("-cf", "set", "build-dir", bd, env=self.env)
        src = self.fx("basic_zlib_f3.expected")
        rc, _, err = run("-c", "out.psarc", src, env=self.env, cwd=self.tmp); self.assertEqual(rc, 0, err)
        self.assertTrue(os.path.isfile(os.path.join(bd, "out.psarc")))
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "out.psarc")))
        sub = os.path.join(self.tmp, "x", "sub", "out.psarc")
        rc, _, err = run("-c", sub, src, env=self.env); self.assertEqual(rc, 0, err)
        self.assertTrue(os.path.isfile(sub))
        rel = os.path.join(self.tmp, "w"); os.makedirs(rel)
        rc, _, err = run("-c", "sub/out.psarc", src, env=self.env, cwd=rel); self.assertEqual(rc, 0, err)
        self.assertTrue(os.path.isfile(os.path.join(rel, "sub", "out.psarc")))
        self.assertFalse(os.path.exists(os.path.join(bd, "sub")))

    def test_create_defaults_and_valid(self):
        out = os.path.join(self.tmp, "n.psarc")
        rc, so, err = run("-c", out, self.fx("basic_zlib_f3.expected"), env=self.env); self.assertEqual(rc, 0, err)
        self.assertEqual(self.info(out), ["compression: zlib", "flags: 3 ignorecase absolute", "block size: 65536"])
        self.validate(out)
        ex = os.path.join(self.tmp, "ex")
        self.assertEqual(run("-e", out, "-o", ex, env=self.env)[0], 0)
        self.assertEqual(tree(ex), tree(self.fx("basic_zlib_f3.expected")))

    def test_create_tuning(self):
        out = os.path.join(self.tmp, "n.psarc")
        rc, _, err = run("-c", out, self.fx("basic_zlib_f3.expected"), "--comp", "lzma", "--block-size", "32768", env=self.env)
        self.assertEqual(rc, 0, err)
        self.assertEqual(self.info(out), ["compression: lzma", "flags: 3 ignorecase absolute", "block size: 32768"])
        self.assertIn("unverified", err.lower())
        self.validate(out)

    def test_add_lists_and_keeps_settings(self):
        a = self.copy_fx("flags0.psarc"); before = self.info(a)
        f = os.path.join(self.tmp, "new.txt"); open(f, "w").write("hello")
        rc, _, err = run("-a", a, f, "--dest", "/extra", env=self.env, cwd=self.tmp); self.assertEqual(rc, 0, err)
        self.assertIn("5 extra/new.txt", run("-l", a, env=self.env)[1].replace(" /extra", " extra"))
        self.assertEqual(self.info(a), before)
        self.validate(a)

    def test_add_in_place_even_with_build_dir(self):
        bd = os.path.join(self.tmp, "builds"); run("-cf", "set", "build-dir", bd, env=self.env)
        a = self.copy_fx(); f = os.path.join(self.tmp, "new.txt"); open(f, "w").write("hello")
        rc, _, err = run("-a", a, f, env=self.env); self.assertEqual(rc, 0, err)
        self.assertIn("/new.txt", run("-l", a, env=self.env)[1])
        self.assertFalse(os.path.exists(bd)); self.validate(a)

    def test_add_directory(self):
        a = self.copy_fx(); d = os.path.join(self.tmp, "tree"); os.makedirs(os.path.join(d, "s"))
        open(os.path.join(d, "s", "q.txt"), "w").write("q")
        rc, _, err = run("-a", a, d, "--dest", "/t", env=self.env); self.assertEqual(rc, 0, err)
        self.assertIn("/t/s/q.txt", run("-l", a, env=self.env)[1])

    def test_add_existing_fails(self):
        a = self.copy_fx(); orig = open(a, "rb").read()
        f = os.path.join(self.tmp, "big.bin"); open(f, "w").write("x")
        rc, _, err = run("-a", a, f, "--dest", "/dir", env=self.env)
        self.assertEqual(rc, 1); self.assertIn("use replace", err); self.assertEqual(open(a, "rb").read(), orig)

    def test_remove_keeps_shared_copy(self):
        a = self.copy_fx()
        rc, _, err = run("-r", a, "/dir/big.bin", env=self.env); self.assertEqual(rc, 0, err)
        lst = run("-l", a, env=self.env)[1]
        self.assertNotIn("/dir/big.bin", lst); self.assertIn("/dir/dup.bin", lst)
        ex = os.path.join(self.tmp, "ex"); self.assertEqual(run("-e", a, "/dir/dup.bin", "-o", ex, env=self.env)[0], 0)
        want = tree(self.fx("basic_zlib_f3.expected"))["dir/dup.bin"]
        self.assertEqual(tree(ex)["dir/dup.bin"], want); self.validate(a)

    def test_remove_missing_fails(self):
        a = self.copy_fx(); rc, _, err = run("-r", a, "/nope", env=self.env); self.assertEqual(rc, 1); self.assertTrue(err)

    def test_replace_changes_content(self):
        a = self.copy_fx(); f = os.path.join(self.tmp, "nf"); open(f, "wb").write(b"brand new content")
        names = [l.split(" ", 1)[1] for l in run("-l", a, env=self.env)[1].splitlines()]
        target = [n for n in names if n.endswith("rand.bin")][0]
        rc, _, err = run("-re", a, target, f, env=self.env); self.assertEqual(rc, 0, err)
        ex = os.path.join(self.tmp, "ex"); run("-e", a, target, "-o", ex, env=self.env)
        self.assertEqual(tree(ex)[target.lstrip("/")], b"brand new content"); self.validate(a)

    def test_tuning_on_edit_is_usage_error(self):
        a = self.copy_fx(); f = os.path.join(self.tmp, "f"); open(f, "w").write("x")
        self.assertEqual(run("-a", a, f, "--comp", "lzma", env=self.env)[0], 2)

    def test_output_option_leaves_original(self):
        a = self.copy_fx(); orig = open(a, "rb").read(); f = os.path.join(self.tmp, "f"); open(f, "w").write("x")
        out = os.path.join(self.tmp, "o", "edited.psarc")
        rc, _, err = run("-a", a, f, "-o", out, env=self.env); self.assertEqual(rc, 0, err)
        self.assertEqual(open(a, "rb").read(), orig); self.assertTrue(os.path.isfile(out))

    def test_check_clean_and_corrupt(self):
        a = self.copy_fx(); rc, out, err = run("-ch", a, env=self.env); self.assertEqual(rc, 0, out + err)
        self.assertIn("entries checked: 6", out); self.assertIn("failed: 0", out); self.assertIn("content identical: yes", out)
        rc, out, _ = run("-ch", a, "--no-rebuild", env=self.env); self.assertEqual(rc, 0)
        good = open(a, "rb").read()
        b = bytearray(good); toc = int.from_bytes(good[12:16], "big")
        i = good.index(b"\x78", toc + 40)            # a zlib stream start past the manifest
        for k in range(i + 2, i + 10): b[k] ^= 0xFF
        open(a, "wb").write(bytes(b))
        rc, out, err = run("-ch", a, env=self.env); self.assertEqual(rc, 3, out + err); self.assertIn("FAILED", out)
        open(a, "wb").write(good[:len(good) // 2])      # truncated: cannot even be opened
        rc, out, err = run("-ch", a, env=self.env); self.assertEqual(rc, 3, out + err)

    @unittest.skipIf(os.name == "nt" or (hasattr(os, "geteuid") and os.geteuid() == 0), "needs a non-root POSIX user")
    def test_failed_save_leaves_original(self):
        a = self.copy_fx(); orig = open(a, "rb").read(); f = os.path.join(self.tmp, "f"); open(f, "w").write("x")
        ro = os.path.join(self.tmp, "ro"); os.makedirs(ro); os.chmod(ro, 0o500)
        try:
            rc, _, err = run("-a", a, f, "-o", os.path.join(ro, "x.psarc"), env=self.env)
        finally: os.chmod(ro, 0o700)
        self.assertEqual(rc, 1); self.assertEqual(open(a, "rb").read(), orig)
        self.assertEqual(os.listdir(ro), [])

@unittest.skipIf(os.name == "nt", "pty is POSIX only")
class Progress(Base):
    def run_pty(self, *args):
        import pty
        m, s = pty.openpty()
        e = dict(os.environ, **self.env, COLUMNS="70")
        p = subprocess.Popen([EXE, *args], stderr=s, stdout=subprocess.DEVNULL, env=e)
        os.close(s); data = b""
        while True:
            try: chunk = os.read(m, 4096)
            except OSError: break
            if not chunk: break
            data += chunk
        p.wait(); os.close(m)
        return p.returncode, data.decode(errors="replace")

    def test_bar_on_terminal(self):
        rc, err = self.run_pty("-e", self.fx("basic_zlib_f3.psarc"), "-o", os.path.join(self.tmp, "o"))
        self.assertEqual(rc, 0); self.assertIn("\r", err); self.assertIn("100%", err); self.assertIn("#", err)

    def test_no_progress_flag(self):
        rc, err = self.run_pty("-e", self.fx("basic_zlib_f3.psarc"), "-o", os.path.join(self.tmp, "o"), "--no-progress")
        self.assertEqual(rc, 0); self.assertNotIn("%", err); self.assertNotIn("\r", err)

    def test_nothing_drawn_when_piped(self):
        rc, out, err = run("-e", self.fx("basic_zlib_f3.psarc"), "-o", os.path.join(self.tmp, "o"), env=self.env)
        self.assertEqual(rc, 0); self.assertNotIn("\r", err); self.assertNotIn("#", err); self.assertNotIn("%", err)

if __name__ == "__main__":
    unittest.main(verbosity=1)
