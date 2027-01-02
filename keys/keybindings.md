# tam-knox Key Bindings

`tam-knox` follows the
[Tamlinux keybinding standard](https://github.com/greenermoose/tam-idol/blob/dev/keys/keybindings.md).
Small letters act on the highlighted item, and the capitals `R`, `E` and
`C` open a view by its name. The number on a tab picks it, and `Alt`
handles tabs, splits and the sidebar.

One table in `src/binds.c` makes the keys, the hints, the menus, the help
and `tam-knox --binds`, which prints the keys in effect.

## Git (1.2.0)

| Key | Action |
| --- | --- |
| `s` | stage or unstage the file, or every marked file |
| `v` | mark or unmark a file in Changes |
| `c` | commit the staged files |
| `f`, `F` | fetch this repository, fetch all of them |
| `l` | pull, fast-forward only |
| `p` | push, after asking |
| `y` | sync: fetch, pull and push; asks on a protected branch |
| `o` | list the branches, to check one out or create one |
| `z` | list the stashes |

Push asks first, with No marked. Sync does not ask. On `main`, `master` and
`test`, or a branch that pushes to one of them, both push and sync ask with
Yes marked, so `Enter` or `y` answers Yes. Tab and the arrows move the mark
between Yes and No. Pasted text never answers a question.

Pull and sync never merge. When both sides have new commits they change
nothing and say so.

## Lists of branches and stashes

They open in the main pane. `Escape` closes them.

| Key | Branches | Stashes |
| --- | --- | --- |
| `Enter` | check out | show the diff |
| `Ctrl+N` | new branch | new stash |
| `/` | find, narrowing the list | find |
| `a` | | apply, keeping it |
| `p` | | apply and remove |
| `d` | | drop, after asking |

`Ctrl+N` reports the standard `new` action in every view. Action files
that name `branch-new` or `stash-new` still work in those lists.

## Places

| Key | Action |
| --- | --- |
| `R`, `E`, `C` | repositories and changes, explorer, commit graph |
| `1` to `9`, `0`; `Alt+1` to `Alt+9`, `Alt+0` | tabs 1 to 10 |
| `Alt+P`, `Alt+N` | previous, next tab |
| `Ctrl+N`, `Ctrl+D` | new tab; close the split or tab |
| `Alt+V`, `Alt+H` | split side by side, one above the other |
| `Alt+B` | show or hide the sidebar |
| `Tab`; `Shift+Tab` or `Alt+I` | next, previous pane, splits included |
| `Enter` | open: explore the repository, open the folder or file, show the commit or the diff |
| `Right`, `Left` | open, close a folder; in a file, scroll a long line; `Left` then goes back to the explorer |
| `Backspace` | from the explorer, back to its repository |
| `Escape` | close a box, prompt or list; clear a find or the marks. Never quits |

## Changes

When `Tab`, `Shift+Tab` or a click brings the keys to Changes, the list of
repositories folds to the current one and Changes takes the room. One tab in
the main pane shows the whole of the chosen file and follows the cursor,
while the keys stay in Changes. A deleted file shows as last committed, and
`Enter` still shows the diff. Going back to Repositories unfolds them. A
repository with no changes has no stop at Changes.

## Files, diffs and the graph

| Key | Action |
| --- | --- |
| `w` | wrap long lines or not |
| `r` | rendered or plain text |
| `d` | diff side by side or not |
| `e` | open in `tam-edit` (`$VISUAL`, `$EDITOR`) at this line |
| `a` | graph: all branches or this one |
| `t` | in a commit's file list, the whole file as of that commit |

## Moving and everything else

| Key | Action |
| --- | --- |
| `Up` `Down`, `k` `j` | move one row |
| `PageUp` `PageDown`, `b` `Space` | move one screen |
| `Home`, `End` | first and last row |
| `Ctrl+F`, `/` | find; the explorer and the branches narrow as you type |
| `n`, `N` | next and previous match |
| `Ctrl+C` | copy the path, commit or branch |
| `u`, `Ctrl+U`, `F5` | refresh the repositories, the graph, the explorer and open files |
| `Ctrl+L` | redraw the screen |
| `Ctrl+P` | pause in a terminal (`fg` comes back) |
| `Ctrl+E` | commands |
| `g`, `Ctrl+G` | help; in a prompt, where `g` is text, `Ctrl+G` (`Meta+G` in a window) |
| `q`, `Ctrl+Q` | quit; in a prompt, `Ctrl+Q` |

In a prompt the usual editing keys apply, such as `Ctrl+A`, `Ctrl+K`,
`Ctrl+V`, `Ctrl+X`, `Ctrl+Y` and `Ctrl+Z`.

After a refresh, a file marked `[Stale]` shows the last text that could be
read. Correct the file and refresh again to clear the mark.

## Mouse

The pointer alone chooses nothing. A click chooses a row, and a click on
the chosen row opens it. Tabs, the hints on the bottom row, and the entries
and buttons of a box take a click. A right click opens the row's menu, and
the wheel scrolls the list under the pointer.

## Your own keys

Put them in `~/.config/tamlinux/keys/tam-knox.keys`:

```text
include standard
bind tam-knox F5 update
bind tam-knox F6 repo-pull
unbind tam-knox q
```

The last definition of a key wins. Use **Reload keys** in `Ctrl+E`, or
run `tam-keys reload tam-knox`, to apply the file to a running workbench.
The action `reload-keys` can itself be bound to a key.

Existing `~/.config/tamlinux/tam-knox/keymap.ini` bindings and files named
by `TAM_KNOX_KEYMAP` are still read at startup. Shared key files override
them where they use the same key. To move a line to the shared file, spell
`F5 = update` as `bind tam-knox F5 update`, and `q = unbind` as
`unbind tam-knox q`:

```ini
[keymap]
F5 = update
F6 = repo-pull
q = unbind
```

The names are the third column of `tam-knox --binds`, and the names from
1.1 still work. `stage-or-page-down` has no key now, but still stages in
Changes and moves down a page elsewhere. A key given here leaves the action
that had it. `Meta` belongs to `tam-pane`, so those keys are refused.
