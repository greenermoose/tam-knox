# P05: Previewing changes

- **Status:** Decided by Fred on 2026-12-28. Built 2026-12-28, not accepted.
- **Version:** 1.3.0
- **Goal:** See each changed file while choosing it in Changes.

## Behaviour

- Changes with the keys: the repositories fold to the current one, and one
  tab shows the whole of the chosen file. The keys stay in Changes.
- Moving the cursor changes the file shown. `Enter` shows the diff.
- A repository with no changes: `Tab` goes past Changes.
- Back in Repositories the split is as before. Choosing another repository
  while the preview is in front brings a commit graph forward.
- A deleted file shows as last committed. A symbolic link is named, not
  followed. A file over 8 MiB is not shown, since choosing a row reads it.

## Acceptance

- `make test` and `make sanitize` pass.
- Fred has tried the build.

## Risks

`Tab` from Repositories into Changes puts the preview in front, so `Tab`
then walks the preview, not the splits of the tab shown before. `Shift+Tab`
from Repositories still reaches them.
