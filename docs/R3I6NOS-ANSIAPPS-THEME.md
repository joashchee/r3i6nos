# The r3i6nos-ansiapps theme

**The master copy is the UI kit's:** `~/Coding/ansiapps-packages/ui/kit/docs/R3I6NOS-ANSIAPPS-THEME.md` (the kit owns the R36S UI, the maintainer's
decision 2026-12-03; vendored here 2026-12-09). Its code is the kit's `src/r36s/`, vendored at `src/ui/r36s/` (lock file `ansiapps-ui.lock.json`)
and mirrored flat into `theme/` by `scripts/mirror-kit-theme.sh`, because the image installs `theme/` at `/opt/loveos/theme` and ports read it
with `-I theme`. **Never edit a file there: change it in the kit, run `node ../ansiapps-packages/ui/kit/scripts/sync.mjs r3i6nos`, then
`scripts/mirror-kit-theme.sh`** (`scripts/check.sh` fails when they differ). What stays in r3i6nos: the font tables, `theme/font/ansiapps-mono/`
(`docs/ANSIAPPS-MONO-FONT.md`).

Rule 8 (CLAUDE.md) still binds every app made for r3i6nos. Section names other docs cite ("True colour", "Scrolling text", the screen's rows) are the
kit document's.
