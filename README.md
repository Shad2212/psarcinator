# PSARCinator

A no nonsense PSARC manager for Linux, Windows, MacOS and BSD written in C, Qt + C++
Read, edit and create PlayStation archives (PSARC) from the command line or a Qt 6 GUI.

- `libpsarc` — pure C11 library (`lib/`), the only code that touches the format.
- `psarcinator` — command-line tool (`cli/`), pure C.
- `psarcinator-gui` — Qt 6 Widgets GUI (`gui/`), calls only the public C API.

Archives are never loaded into memory: opening reads the header, table of contents, block table and
manifest only, so multi-gigabyte archives open instantly. Editing is rebuild-on-save: the new archive is
written to a temporary file beside the target and renamed over it, so a failed or cancelled save leaves
the original untouched.

### Note on AI usage 
This tool is built with AI *assistance* I designed & planned the workflow, features, defaults, programming language selection, CLI flags & GUI features 
what AI did was code scaffolding and writing the source, every file and function has been tested, reviewed & vetted by me.

## Build

Step-by-step guides for Windows, macOS, FreeBSD and the main Linux families are in [docs/BUILDING.md](docs/BUILDING.md).

Dependencies: a C11/C++17 compiler, CMake ≥ 3.16, zlib, liblzma, Python 3 (tests only), and Qt 6 (GUI only).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release            # library + CLI + tests
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON   # also the GUI
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

Set `PSARC_SAMPLE=/path/to/a.psarc` to let the tests that use a real archive run against it; they skip otherwise.

## Command line

The command is always the first argument.

| Short | Long | Usage |
|---|---|---|
| `-l` | `list` | `psarcinator -l ARCHIVE` |
| `-e` | `extract` | `psarcinator -e ARCHIVE [-o DIR] [PATH...]` |
| `-c` | `create` | `psarcinator -c ARCHIVE DIR [--comp zlib\|lzma] [--level 0-9] [--block-size N] [--flags 0-3] [--arc-version MAJ.MIN]` |
| `-a` | `add` | `psarcinator -a ARCHIVE PATH... [--dest PREFIX] [-o OUT]` (files and folders) |
| `-r` | `remove` | `psarcinator -r ARCHIVE ARCPATH... [-o OUT]` |
| `-re` | `replace` | `psarcinator -re ARCHIVE ARCPATH FILE [ARCPATH FILE ...] [-o OUT]` |
| `-i` | `dump` | `psarcinator -i ARCHIVE` — header, hash rule, shared data; `-ie` (`--entries`) adds every entry and whether it is raw or compressed |
| `-ch` | `check` | `psarcinator -ch ARCHIVE [--no-rebuild]` |
| `-cf` | `config` | `psarcinator -cf show \| get KEY \| set KEY VALUE \| unset KEY` |

Exit codes: 0 ok, 1 error, 2 usage error, 3 check failed.

**Settings.** `add`, `remove` and `replace` keep the opened archive's own settings (compression, level,
block size, flags). The tuning options only apply to `create`; its defaults are zlib, level 9, block size
65536, flags 3. Settings that have not been verified against real archives (flags other than 3, lzma,
block sizes above 65536) print a warning.

**Check.** `-ch` reads and decodes every entry, then rebuilds the archive to a temporary file beside it
(needs one extra archive of free disk space) and compares every entry. It passes on content identity; byte
identity is reported separately and is informational. For very large archives, `--no-rebuild` skips the
rebuild and only decodes every entry.

## Default folders

Two defaults are shared by the CLI and the GUI (Edit → Preferences…) through one `config.ini`:

- `extract_dir` — `-e` extracts to `-o DIR` if given, else `<extract_dir>/<archive name>/`, else `./<archive name>/`.
- `build_dir` — `-c` with a bare file name creates it in `build_dir`; a path with a folder part is used as given.
  `add`/`remove`/`replace` always edit in place unless `-o` is given.

```sh
psarcinator -cf set extract-dir ~/psarc/extracted
psarcinator -cf set build-dir ~/psarc/built
psarcinator -cf show
```

| OS | Config file |
|---|---|
| Linux, BSD | `$XDG_CONFIG_HOME/psarcinator/config.ini`, else `~/.config/psarcinator/config.ini` |
| macOS | `~/Library/Application Support/psarcinator/config.ini` |
| Windows | `%APPDATA%\psarcinator\config.ini` |

`PSARCINATOR_CONFIG` (or `PSARC_CONFIG`) overrides the location.

## Progress

Long commands draw a one-line progress bar on stderr, but only when stderr is a terminal (at most 10
updates a second). `--no-progress` turns it off. The GUI shows a progress dialog with a bar, percentage,
current file and a Cancel button for open, extract, drag-out and save.

## GUI

Open an archive to browse it as a folder tree. Drag files and folders from the file manager onto a folder
(or empty space for the root) to add them; drag items inside the tree to move them, press F2 to rename, and
drag items out to extract them (files are only written when the target asks). The search box above the tree
matches full paths recursively; **Regex** switches it to regular expressions (a red border means the pattern
is invalid). Save is a split button: in place, or to the default build folder. File → New from folder builds
an archive from a directory; New lets you pick the archive version (default 1.4).

Preferences cover the default folders, save mode, logging, how deep the tree opens and the size units.
Logs are written to `logs/` beside the executable with a timestamped name; start the GUI with `-v` to trace
every read and write and echo the log to the terminal. Licensed GPL-3.0-or-later.

## Format notes

PSARC format documention sourced from [PS3 Developer Wiki](https://www.psdevwiki.com/ps3/PlayStation_archive_%28PSARC%29)
