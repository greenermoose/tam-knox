# P04: A new key layout

- **Status:** Decided by Fred on 2026-12-26, and `g` on 2026-12-27.
  Built 2026-12-27, not accepted.
- **Version:** 1.2.0, with the port to the shared terminal
  interface (Tamlinux 0.9 slice NB47).
- **Goal:** One key for each action. Plain letters act on the highlighted
  item; `Alt` handles tabs, splits and the sidebar.

## Keys

| Keys | Action | Before |
| --- | --- | --- |
| `g` | the guide; `Ctrl+G` while typing | also `G` |
| `q` | quit; `Ctrl+Q` while typing | also `Q` |
| `s` | stage or unstage the file | `Space` |
| `c` | commit | `Alt+C`, `Ctrl+S` |
| `f`, `F` | fetch this repository, fetch all | also `Alt+A` |
| `l` | pull (new as its own action) | |
| `p` | push, always asks (new as its own action) | |
| `y` | sync: fetch, pull and push; always asks | `s`, `S`, `Alt+S` |
| `o` | check out or create a branch | `c`, `C`, `Alt+K` |
| `z` | stash | also `Z`, `Alt+Z` |
| `1`, `2`, `3` | changes, explorer, graph | `Alt+1` to `Alt+3` |
| `Alt+1` to `Alt+0` | pick a tab | `1` to `0` |
| `Alt+P`, `Alt+N` | previous, next tab | `Alt+[`, `Alt+]` |
| `Alt+B` | show or hide the sidebar | same |
| `Alt+V`, `Alt+H` | split side by side, stacked | same |
| `Tab`, `Shift+Tab` | move through all panes | also `Alt+W` |
| `w`, `r`, `d` | wrap, rendered view, split diff | also `W`, `R`, `Alt+R`, `D`, `Alt+D` |
| `e` | open in `tam-edit` | `Alt+E` |
| `a` | graph: all branches or the current one | `B`, `Alt+F` |
| `t` | whole file as it was at that commit | `v` |

`Ctrl` keys keep the standard meanings, except that `Ctrl+S` no longer
commits and `Ctrl+\` no longer cancels (`Escape` does). The shared list
keys apply: `j` `k`, `b` `Space` to page, `v` to mark, `/` `n` `N`, `q`.
`G`, `u` and `Q` are dropped; use `g`, `Ctrl+U` and `q`.

## Settled while building

- `y` starts a sync and also answers Yes, so two presses could have pushed
  `main`. `main`, `master` and `test` ask for the branch name instead; other
  branches ask Yes or No, with No marked.
- Branches and stashes are lists in the main pane. `Ctrl+N` makes a new one
  there. In the stash list `a` applies, `p` applies and removes, and `d`
  drops after asking.
- The help is in the table's order; sorting it by command name is gone.
- Rendered Markdown shows no italic or strikethrough; `libtam-tui` has
  neither.

Changed by Fred on 2026-12-27 (1.2.3): `y` syncs other branches without
asking, and the three protected branches ask Yes or No with Yes marked.
`u` updates again, beside `Ctrl+U` (1.2.4). Plain `1` to `0` pick a tab
again, because the tab shows that number; `Alt+1` to `Alt+0` still do, as
the shared standard says (1.2.5).

## New keys for the three views (proposed, not decided)

`1`, `2` and `3` no longer open them. Until Fred chooses, `Ctrl+E` does.

| View | Proposed | Or plain letters |
| --- | --- | --- |
| Repositories and changes | `Alt+R` | `m` (modified) |
| Explorer | `Alt+X` | `x` |
| Commit graph | `Alt+G` | `h` (history) |

The proposal keeps the rule that plain letters act on the highlighted item
and `Alt` moves around the window. `Alt+E` is avoided because the standard
gives it to the editor.

## Migration (D97)

The table's last column is the record of old keys. No aliases are kept.
Say in the release note that `s` now stages instead of syncing. Action
names stay, so a user `keymap.ini` still works.

## Checks

`make test`; every row above by a test; push and sync cannot run without
an answer; `tam-idol/tools/idol-check` passes.
