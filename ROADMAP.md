# tam-knox roadmap

`tam-knox` is Tamlinux's terminal multi-repository Git workbench and file
viewer, written in C17 on top of `libtam`.

- **Current version:** `1.5.0` (branch `dev`)
- **Progress:** PH01 to PH03 done; PH04, PH05, and PH06 built, not accepted
- **Versioning:** Semantic versioning; minor adds features or capabilities,
  patch fixes defects or refines UI and bindings.

## Phase summary

| Phase | Versions | Goal | Plan | Status |
| --- | --- | --- | --- | --- |
| **PH01** | 0.1.0–0.1.2 | Initial multi-repo Git workbench, commit graph, explorer, file viewer, and palette | [P01-initial-workbench.md](plans/P01-initial-workbench.md) | Done (2026-11-25) |
| **PH02** | 0.2.0 | Branch checkout/creation modal, stash management, and side-by-side split diff | [P02-branch-stash-and-split-diff.md](plans/P02-branch-stash-and-split-diff.md) | Done (2026-11-25) |
| **PH03** | 0.3.0–1.1.10 | File filtering, batch fetch, user keymaps, v1.0 completion, libtam integration, and UX polish | [P03-filter-batch-fetch-and-keymap.md](plans/P03-filter-batch-fetch-and-keymap.md) | 1.1.10 in Develop |
| **PH04** | 1.2.0 | One key for each action, on the shared terminal interface | [P04-key-layout.md](plans/P04-key-layout.md) | Built, not accepted |
| **PH05** | 1.3.0 | Changes unfolds and previews the chosen file | [P05-changes-preview.md](plans/P05-changes-preview.md) | Built, not accepted |
| **PH06** | 1.5.0 | Graphical window on `tam-atom` from one command (`NB90`) | — | Built, not accepted |

## Phases and milestones

### Phase PH01: Initial workbench (0.1.0–0.1.2) — [P01-initial-workbench.md](plans/P01-initial-workbench.md)

| Version | Milestone | Status |
| --- | --- | --- |
| **0.1.0** | Multi-repo Source Control sidebar, Git Graph commit history & diff inspector, folder Explorer with Git badges, File Viewer (syntax + rendered Markdown/HTML/Mermaid), tabs, split panes, command palette, and field survey in `ideas/` | Done (2026-11-25) |
| **0.1.1** | High-contrast 256-color palette for `tam-last` and dynamic repository name column sizing in sidebar | Done (2026-11-25) |
| **0.1.2** | Single-key `g` shortcut to toggle keybinding guidance overlay alongside `Ctrl+G` | Done (2026-11-25) |

### Phase PH02: Branches, stashes, and split diff (0.2.0) — [P02-branch-stash-and-split-diff.md](plans/P02-branch-stash-and-split-diff.md)

| Version | Milestone | Status |
| --- | --- | --- |
| **0.2.0** | Branch checkout/creation modal, stash management, and side-by-side diff split mode | Done (2026-11-25) |

### Phase PH03: Filtering, batch fetch, keymaps, and v1.x (0.3.0–1.1.10) — [P03-filter-batch-fetch-and-keymap.md](plans/P03-filter-batch-fetch-and-keymap.md)

| Version | Milestone | Status |
| --- | --- | --- |
| **0.3.0** | File tree substring filtering, multi-repo batch fetch (`Alt+A`/`F`), and user `keymap.ini` via `tam_ini` | Done (2026-11-25) |
| **0.3.1** | Bind `s` in normal mode to sync the selected repository with its remote | Done (2026-11-25) |
| **1.0.0** | Complete v1 multi-repository Git workbench, commit graph, explorer, and file/diff viewer | Done (2026-11-25) |
| **1.0.1** | Bind `f` in normal mode (`repo-fetch`) to fetch selected repository (`git fetch --prune`) | Done (2026-11-25) |
| **1.0.2** | Explorer navigation: `Return`/`Right` opens/expands repo or folder, `Left` collapses, `Backspace` returns to Source Control | Done (2026-11-25) |
| **1.0.3** | Direct tab selection via `1`–`9`/`0`, streamlined top bar, and on-demand tab title shrinking | Done (2026-11-25) |
| **1.0.4** | Align top bar tab strip and vertical divider with main workbench pane when sidebar is visible | Done (2026-11-25) |
| **1.0.5** | Add empty black-space border around centered modals for readability | Done (2026-11-25) |
| **1.0.6** | Move keybinding documentation to `keys/keybindings.md` and switch `tab-prev`/`tab-next` to `Alt+[`/`Alt+]` | Done (2026-11-25) |
| **1.0.7** | Build against `libtam` 0.10.0; keep every key of a large paste/burst read | Done (2026-11-26) |
| **1.0.8** | Link `libtam-render` (`libtam` 0.13.0) instead of carrying a local renderer copy (~4,400 lines removed) | Done (2026-11-26) |
| **1.1.0** | Paste into prompts, `Ctrl+P` pause, crash/SIGTERM restore, TTY check, editor run, OSC 52, and key names via `libtam` | Done (2026-11-26) |
| **1.1.1** | `Ctrl+P` pauses through `libtam` 0.14.1 `tam_tty_job_stop` (also pauses a session leader) | Done (2026-11-26) |
| **1.1.2** | Responsive guidance modal (`g`) with word-wrapped descriptions, complete keybindings, and vertical scrolling | Done (2026-11-26) |
| **1.1.3** | Guidance sorted by key or command name, plus `u` to refresh open files from disk | Develop |
| **1.1.4** | Guidance key order groups chords by modifier, then letters, digits, and special keys | Develop |
| **1.1.5** | Guidance leads with the active sort column and uses spaces between shortcut aliases | Develop |
| **1.1.6** | Word-wrap diff display panels by default and add `w`/`W` (`toggle-wrap`) | Develop |
| **1.1.7** | Wrap long Markdown/HTML table cells across lines instead of truncating with ellipses (`libtam` 0.15.2) | Develop |
| **1.1.8** | Build against `libtam` 0.20.7 | Develop |
| **1.1.9** | Parse Git numbers with libtam's strict `tam_parse` | Develop |
| **1.1.10** | Grow REPOSITORIES to fit all repos and shrink CHANGES to make room | Develop |

### Phase PH04: A new key layout — [P04-key-layout.md](plans/P04-key-layout.md)

| Version | Milestone | Status |
| --- | --- | --- |
| **1.4.0** | Shared key files reload in the running workbench, with legacy keymap compatibility | Develop |
| **1.2.7** | `R`, `E` and `C` open repositories and changes, the explorer and the commit graph | Built 2026-12-27, not accepted |
| **1.2.6** | Builds on musl (`unistd.h` in `run.c`) | Built 2026-12-27, not accepted |
| **1.2.5** | Plain `1` to `0` pick a tab, as `Alt+1` to `Alt+0` do | Built 2026-12-27, not accepted |
| **1.2.4** | `u` updates, as `Ctrl+U` does | Built 2026-12-27, not accepted |
| **1.2.3** | Protected branches ask Yes or No, with Yes marked, in place of the typed name | Built 2026-12-27, not accepted |
| **1.2.2** | Sync asks only on protected branches; Tab and arrows choose Yes or No (libtam 0.50.0) | Built 2026-12-27, not accepted |
| **1.2.1** | Keys at the left of the bottom row, program name and version at the right (libtam 0.49.0) | Built 2026-12-27, not accepted |
| **1.2.0** | One key for each action, git actions on plain letters, mouse, and the screens on `libtam-tui` (libtam 0.47.0) | Built 2026-12-27, not accepted |

### Phase PH05: Previewing changes — [P05-changes-preview.md](plans/P05-changes-preview.md)

| Version | Milestone | Status |
| --- | --- | --- |
| **1.3.0** | Changes unfolds when it has the keys, and a tab shows the chosen file | Built 2026-12-28, not accepted |

### Phase PH06: Graphical window (`1.5.0`)

| Version | Milestone | Status |
| --- | --- | --- |
| **1.5.0** | `tam-atom` graphical window (`src/window.c`), `tam_ui_choose` (`--gui` / `--tui`), desktop entry, and cross-face parity tests (NB90) | Built 2027-01-02, not accepted |

## How a milestone is done

A milestone is done when its acceptance checks in the phase plan pass and
Fred has tried the build. When a milestone lands, bump `VERSION`, update
the phase plan's status, and update this roadmap in the same change.
