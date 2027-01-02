# tam-knox Architecture Overview

`tam-knox` is a pure C17 application linking only `libc`, the static
`libtam` archives (`libtam.a`, `libtam-render.a`, `libtam-tui.a`,
`libtam-actions.a`, `libtam-keymap.a`), and `libatom.a` (`tam-atom`).
From one command (`tam_ui_choose`), it runs as text on `libtam-tui` or as
a graphical window on `tam-atom`.

## Module Layout

| Module | Files | Responsibility |
| --- | --- | --- |
| **Core & CLI** | `include/knox.h`, `src/main.c` | Argument parsing, `tam_ui_choose` (`--gui` / `--tui`), and `--status` / `--graph` via `src/print.c` |
| **Git Engine** | `src/git.c` | Multi-repo discovery, `git status --porcelain=v2 --branch -z` parser, path-scoped stage/unstage/commit, remote fetch, fast-forward pull, push and sync, non-destructive multi-repo batch fetch (`fetch-all`), branch listing/checkout/creation, stash management (`list`, `push`, `apply`, `pop`, `drop`, `show`), commit log & ref loader, commit details & numstat diff loader |
| **Git Graph** | `src/graph.c` | C17 implementation of `mhutchie.git-graph`'s `Vertex`, `Branch`, and `determinePath` layout algorithm + Unicode/ASCII cell matrix rasterizer |
| **Explorer** | `src/explorer.c` | Lazy hierarchical directory tree with directory-first sorting, live case-insensitive substring filtering (bounded auto-descent preserving expand state), and live Git status decorations (`M`/`A`/`D`/`R`/`U` on files, dirty indicator dot on ancestor folders) |
| **User Keymap** | `src/keymap.c` | `libtam` `tam_ini`-based parser for optional `~/.config/tamlinux/tam-knox/keymap.ini` overrides, physical key validation (rejecting `Meta+`), and `unbind` support |
| **Syntax Lexer** | `src/syntax.c` | Zero-dependency C17 line tokenizer and ANSI colorizer for C/C++, Shell, Python, JS/TS/QML, JSON, YAML, TOML, INI, Makefile, Markdown, HTML, Rust, Go, and Unified Diffs |
| **File & Diff Viewer** | `src/viewer.c`, with libtam-render (`tam_render.h`) | Dual-mode file viewer (Raw syntax-colored with line numbers & breadcrumb header vs. Rendered Markdown/HTML/Mermaid from libtam-render, shared with `tam-view`) and Unified / Side-by-Side Split Diff viewer |
| **Split Panes & Tabs** | `src/pane.c` | Binary split-pane tree (`KNOX_SPLIT_V`, `KNOX_SPLIT_H`) inside each workbench tab, walked in order; `libtam-tui` divides the screen |
| **Keys** | `src/binds.c` | One table for the keys, hints, menus, help and `--binds`, with `keymap.ini` over it |
| **State** | `src/ui.c`, `src/ui.h` | What is open and chosen: repositories, marks, tabs, panes, lists |
| **Preview** | `src/preview.c` | The tab that follows the chosen change, and when the repositories fold away |
| **Drawing** | `src/draw.c`, `src/draw_doc.c` | Shared `knox_paint_t` frame painter and `knox_role_style_256` palette used by both faces, plus hit-region capture for pointer/wheel |
| **Actions** | `src/actions.c`, `src/git_actions.c` | Face-independent actions via `knox_face_t` hooks; `git_actions.c` holds repository mutations and confirmations |
| **Terminal Face** | `src/run.c` | Terminal modes, input, resize, `Ctrl+P` pause, and foreground editor |
| **Window Face** | `src/window.c`, `src/window.h` | `tam-atom` window with standard header, clickable tabs, `atom_grid`, inline Yes/No bar, find bar, Commands menu, Guide, and live key reload |

## Input to screen

`libtam-tui` turns bytes from the terminal into events: an action name, a
row or pane that was clicked, an answer. `actions.c` changes the state, and
`draw.c` draws the whole frame again. Nothing else writes to the screen, so
`tests/test-ui.c` runs the program in memory by feeding it keys and clicks.

## Subprocess Safety

All Git invocations use `libtam`'s `tam_exec` / `tam_exec_opts` with
explicit `argv[]` arrays (never invoking `/bin/sh`), a bounded monotonic
timeout (15s for local queries, 60s for network fetch/pull/push), and
NUL-delimited output (`-z`) wherever paths are parsed so filenames with
spaces or unusual bytes cannot corrupt parsing.
