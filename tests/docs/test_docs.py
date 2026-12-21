# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks that the documentation and workflows keep the promises the plan made about them."""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]


def sections(md):
    """Splits a markdown file into {heading: body} on '## ' headings."""
    parts = re.split(r"^## +(.+)$", md, flags=re.M)
    return {parts[i].strip(): parts[i + 1] for i in range(1, len(parts) - 1, 2)}


class BuildingDocs(unittest.TestCase):
    def test_every_platform_has_a_cmake_block(self):
        secs = sections((ROOT / "docs" / "BUILDING.md").read_text(encoding="utf-8"))
        for key in ["Windows", "macOS", "FreeBSD", "Debian", "Arch", "Red Hat", "openSUSE", "Gentoo"]:
            hits = [b for h, b in secs.items() if key.lower() in h.lower()]
            self.assertTrue(hits, f"no section for {key}")
            blocks = re.findall(r"```[a-z]*\n(.*?)```", hits[0], flags=re.S)
            self.assertTrue(any("cmake" in b for b in blocks), f"{key}: no code block with cmake")


class Readme(unittest.TestCase):
    def test_mentions_new_name_and_not_the_old_command(self):
        text = (ROOT / "README.md").read_text(encoding="utf-8")
        self.assertIn("psarcinator", text)
        for line in text.splitlines():
            if line.startswith("|") and "`" in line:
                self.assertIsNone(re.search(r"`psarc ", line), f"old command name in a table row: {line}")


class Workflows(unittest.TestCase):
    def load(self, name):
        text = (ROOT / ".github" / "workflows" / name).read_text(encoding="utf-8")
        try:
            import yaml
        except ImportError:
            self.assertIn("jobs:", text)           # structural fallback when PyYAML is missing
            return None, text
        data = yaml.safe_load(text)
        self.assertIsInstance(data, dict)
        self.assertIn("jobs", data)
        return data, text

    def test_ci_parses_and_builds_windows_gui(self):
        _, text = self.load("ci.yml")
        self.assertIn("install-qt-action", text)
        self.assertIn("windeployqt", text)

    def test_release_triggers_on_version_tags(self):
        data, text = self.load("release.yml")
        if data is not None:
            on = data.get("on", data.get(True))
            self.assertIn("v*.*.*", on["push"]["tags"])
        self.assertIn("PSARCINATOR_VERSION", text)  # the tag is compared with the built-in version


class KnownIssues(unittest.TestCase):
    def test_no_open_high_priority_rows(self):
        for line in (ROOT / "docs" / "KNOWN_ISSUES.md").read_text(encoding="utf-8").splitlines():
            if line.startswith("| [ ] | H |"):
                self.fail("unchecked H item: " + line)


if __name__ == "__main__":
    unittest.main()
