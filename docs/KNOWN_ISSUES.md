# Known issues and deferred work

Found in the whole-branch review (2026-12-18) and deliberately not fixed yet. Tick them off as they are done
(each fix should get a failing test first). Priority: **H** = likely to hit a real user, **M** = plausible, **L** = rare/polish.

| Done | Pri | Issue | Where |
|---|---|---|---|
| [x] | H | Windows: non-ASCII archive or folder paths fail (ANSI `fopen`/`MoveFileEx`/`_mkdir`; convert UTF-8 to wide chars) | `lib/src/io.c` |
| [x] | H | Windows: `mkdir("C:")` on absolute drive paths; fixed `char pat[1024]` in directory walk | `lib/src/io.c` |
| [x] | H | Save writes `dest.tmp` / check writes `path.check`: a user file of that name is overwritten (use an exclusive/unique temp name) | `lib/src/writer.c`, `check.c` |
| [x] | H | Real desktop drag and drop (X11/Wayland, file managers) never run; try it and the manual launch | `gui/` |
| [x] | M | `extract`/`remove` match exact paths only; a directory argument fails; more than 64 duplicate matches are dropped | `cli/cmd_read.c` |
| [x] | M | No `fsync` before rename; new file ignores the original's permission mode | `lib/src/writer.c` |
| [x] | M | LZMA encode uses preset 9 per block (very slow, lots of RAM); decoder has no memory limit | `lib/src/codec.c` |
| [x] | M | Manifest ending in newline/CR cannot be opened | `lib/src/parse.c` |
| [x] | M | Drag-out URLs use the raw manifest path (backslash / `./` paths mismatch); drag temp folder deleted at next drag | `gui/archivemodel.cpp` |
| [x] | L | Path hashing / case compare use `toupper`/`tolower` (process-locale dependent): use ASCII-only helpers | `lib/src/hashrule.c`, `reader.c` |
| [x] | L | Unchecked `realloc`/`strdup` | `lib/src/model.c`, `io.c` |
| [x] | L | After a post-rename reopen failure the handle is empty | `lib/src/writer.c` |
| [x] | L | CLI: no `--` for args starting with `-`; `list --help` is a usage error; config lines over 4096 bytes split | `cli/` |

Unverified format territory (by design): flags 0/1/2, LZMA, block sizes above 64 KiB. Block size is capped at 16 MiB.