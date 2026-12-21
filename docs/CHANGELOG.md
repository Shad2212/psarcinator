# Changelog

## 1.0.0

Renamed to **PSARCinator** (`psarcinator`, `psarcinator-gui`); GPL-3.0-or-later.

GUI
- Save split button: in place, or to the default build folder; the choice is remembered.
- New from folder; archive version choice when creating (default 1.4).
- Recursive search with a regex toggle.
- Rename (F2 or slow click) and move by dragging inside the tree.
- Drag-out extracts only when a target asks; uses the path actually written.
- Settings: log on/off, tree expansion depth, size units. Logs go to `logs/` beside the executable
  (`-v` also traces every read/write and echoes to the terminal).
- Fixed: in-place Save showed a garbage "cannot open" error after a successful write.

CLI
- `-i` prints the header only; `-ie` adds per-entry storage. `--arc-version` when creating. `--` ends options.
- `extract` and `remove` accept folders.

Library
- Settings v2 (six keys, new `psarcinator/config.ini` with fallback to the old file).
- `psarc_rename`, `psarc_select`; creation version; checked allocations; locale-independent path hashing;
  tolerant manifest line endings; LZMA preset 6 with a decoder memory limit; Windows wide-character file I/O.
