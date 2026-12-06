# Installer research: ZyperOS Installer (2026-12-06)

What a sister firmware's card installer does and what r3i6nos can learn. Read from its public docs and
source (`github.com/tarikbc/ZyperOS`, `installer/`, `docs/guide.md`) on 2026-12-06; **nothing was run, no code
copied.** The ZyperOS code is GPL-3.0-only with trademark terms; r3i6nos takes ideas, never code, and writes its
own. Roadmap: section 7, "Card installer".

## What it is

A Tauri app (Rust and a web page) for macOS, Windows and Linux. One question per screen, **Next** off until the
step has an answer: handheld, card, what to do (Update card / Erase and install / Add extras), board (R36S),
image (latest release from GitHub or a file, checked against `SHA256SUMS`), extras, review. The review shows the
card's name and size in a box to tick before the red button works.

## What is worth taking

1. **Card safety, in code** (its "What it never writes"): only removable media is listed; the disk the computer
   runs from never is; just before opening the disk the card is looked up again and must match the confirmed id
   and size (a swap in the same reader is refused); a card with its lock switch down is shown but not chosen.
2. **Write order that survives a pulled card:** the first thing written is an empty partition table (an MBR
   signature with no entries) so the computer mounts nothing while the rest goes on; the real table goes **last**.
   Not zeros: Windows treats a zero first sector as one unformatted volume, mounts it mid-write and offers to
   format it. Everything is then **read back and compared**, with a mismatch saying where.
3. **Privilege without running the window as root:** macOS opens the raw disk through `/usr/libexec/authopen`
   (password prompt, file descriptor handed back); Linux re-runs itself through `pkexec` in a windowless helper
   mode; Windows asks for administrator in its manifest and locks and dismounts every volume of the disk first
   (by disk, not drive letter: a volume with no letter is still mounted).
4. **An Update mode** that writes only the system part (from after the bootloader to the end of the root
   partition) when the card's own partition table matches the image's, never writes the table, and so can be re-run
   after a cut; games and saves stay. Extras (PICO-8, PortMaster's offline file) are copied first, read back, renamed
   into place.
5. **Board picker:** R36S panels differ and nothing tells which a unit has, so the installer asks for the name
   printed under the back cover (V12, V21, V22, V30 and kin, plus "Not sure") and writes `zy_panel=<name>` into a
   small text file on the boot partition, read back after the write. A black screen is fixed by installing again with
   another board or editing the file.
6. **A setup log on the boot partition** (`zyperos-setup.txt`, a drive any computer shows): memory, card speed, a
   line a second with progress, temperature, battery and every system message; each boot appends; after a restart
   the previous kernel's crash report is added. The user sends the one file.
7. **Signed, minimal updates with a trial boot** (System Update): A/B system slots, signed file list, only changed
   files, 25% battery or a charger, auto roll back. r3i6nos already has the file-level equivalent
   (`r3i6nos-sysupdate`); the A/B slots are not needed.
8. **The installer updates itself** (signed, never mid-write, never without a click).
9. **Its own release practice:** card images and installer in one release, a `SHA256SUMS`, the installer signed
   and notarized on the maintainer's Mac.

## What does not transfer

- **ZyperOS needs no closed files on the R36S** because its Linux (Buildroot, its own kernel and graphics) is
  built whole. r3i6nos keeps the stock 4.4.189 kernel, modules and the Mali blob from the user's card, which
  rule 2 forbids shipping. So an r3i6nos installer **cannot be "download an image and write it"**: it must also
  read the user's own card (capture) and inject the boot files, modules and blob into the new card. That is the
  hard part (`scripts/capture-card.sh`, `inject-boot.sh`, `inject-rootfs.sh` today, Mac and Linux only).
  The second route, `docs/TWO-SLOT-SETUP.md`, avoids it by letting the unit copy its own files, so there the
  computer side is just "write one public image": a plain image writer already does that.
- Its A/B slots, its emulator list and its closed files for other handhelds.

## Design for r3i6nos (proposed, not built)

Two shapes, one program, in this order:

- **Shape A (needs the unit to carry the files; the two-slot route):** the installer only writes the public image
  to the new card, with the checks in items 1 to 3 above, a read-back, and an optional backup of the original card
  to a file first. The unit's first boot (`r3i6nos-setup`) does the rest. Depends on trials T1-T10 passing.
- **Shape B (the computer injects):** the installer also reads the user's original card (kept on the user's
  computer, rule 2), builds the board files, and writes them into the new card's BOOT and root, in memory as
  ZyperOS does for its board file. Needs ext4 writing on Windows and macOS (no native support): either a small
  pure-Rust ext4 writer, a helper image run in a VM, or leave the rootfs part to the unit as in Shape A and inject
  only the raw bootloader and FAT boot files (all a computer can write natively). The last is the smallest and is
  the recommended Shape B.

Where it lives (decided 2026-12-06, maintainer): **its own private repository, `r3i6nos-installer`**, at
`~/Coding/r3i6nos-installer`; the repo name was typed "r3i6nos-insaller", taken as a typo. It reads this repo's
`docs/`, `scripts/` and image layout (only read) and ships nothing from here. Make it once, in a normal terminal:

```sh
mkdir ~/Coding/r3i6nos-installer && cd ~/Coding/r3i6nos-installer
git init -b main && gh repo create r3i6nos-installer --private --source . --remote origin
```

Then it needs its `CLAUDE.md`, a `ROADMAP.md`, `.claude/settings.local.json` granting the hub directory (and
this repo's checkout read-only), its `apps/r3i6nos-installer.md` in the ansiapps hub, and, being a user-facing
macOS app, the signing pipeline in the global instructions. Shape A or B is still open.

## Things to check before building

- Does `r3i6nos-setup` already write a log to BOOT? (Roadmap item below.)
- Do R36S panel variants matter to r3i6nos? The stock `boot.ini` has `ScreenFiles/Panel 0..5` and a hold-R1 chooser
  (`docs/hardware-findings.md`); only one unit (Panel 4) has been tried.
- Windows: writing a raw disk needs administrator and volume locking; test on a real Windows machine.
- All of it is **untested** here: no ZyperOS code was run.
