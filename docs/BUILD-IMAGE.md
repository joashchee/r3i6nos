# The shared R36S build images

**One set of Docker images with the Debian packages already installed, so no port's build downloads or stores them again** (asked 2026-12-03 by
TinyNTT, 2026-12-08 by Pockette; r3i6nos owns it, ROADMAP section 25). Built 2026-12-09 and checked offline (`--network none`): every tool the
ports' scripts install is there. **Not yet used by a port's own script**: each app's sessions move theirs.

| Kind | Base | What is in it | For |
|---|---|---|---|
| `build` | `rust:1.98-bookworm` | build-essential, binutils, ca-certificates, dpkg-dev, file, git, nodejs, pkg-config, python3, xz-utils, libsdl2-dev | every port's `r36s/build-deb.sh` (native C, Rust), `tools/qjs-node` |
| `clean` | `debian:bookworm` | libsdl2-2.0-0, python3 only | the `--clean-room` install and run: a package that needs more fails here as it would on the unit. Never add a build tool |
| `buildroot` | `debian:12` | what Buildroot, a kernel and U-Boot need on the host (build-essential, bc, bison, flex, libssl-dev, device-tree-compiler, cpio, rsync, wget, ...), user `builder` (uid 1000) | Pockette's firmware build |

The definitions are `tools/build-image/<kind>.Dockerfile`. **`scripts/r36s-image.sh <kind>`** prints the image's tag on stdout and builds the image
first if it is missing; the tag is `r36s-<kind>:<12 hex of the SHA-256 of the definition>`, so a changed definition is a new image and an unchanged
one is never rebuilt (`--tag KIND` prints the tag with no Docker). A port's build script:

    IMG="$("$R3/scripts/r36s-image.sh" build)" || IMG=""
    docker run --rm --platform linux/arm64 -v ... "${IMG:-rust:1.98-bookworm}" r36s/package/build-deb.sh ...

and its in-container script keeps its `apt-get install` for the case with no image (a build in CI, an older r3i6nos): with the image the packages are
already there and apt only checks them. **No app keeps its own copy of the definitions** (rule: one image).

## Arm64 only, so no cross compiler

The images are built and run as `linux/arm64` (native under Docker on an Apple chip; an x86 host emulates it). The ports' scripts take their
**native branch** there (`uname -m` is `aarch64`: gcc and `libsdl2-dev`), so **the cross packages TinyNTT listed (`crossbuild-essential-arm64`,
`libsdl2-dev:arm64`, `qemu-user-static`) are not in it**; they are only for a build run in an x86-64 Debian, which still installs them itself. Pockette's
"later cross gcc" is not needed either: Buildroot builds its own arm64 toolchain. Ask with `needs r3i6nos:` if a build needs one.

## Changing an image

Edit the definition (a new tag, built on first use), keep `tests/test_r36s_image.py` passing (it checks the packages the ports need), and say what
you added and why in the line above. Old images stay until `docker image prune`; sizes: `build` 608 MB, `buildroot` 210 MB, `clean` 74 MB (content).
**Untested:** a port's real build on the image (only the tools were checked, offline), on an x86 host, and in CI (CI takes no image; it installs the
packages itself).
