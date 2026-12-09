#!/bin/bash
# scripts/r36s-image.sh build|clean|buildroot   prints the tag of the shared R36S image of that kind on stdout, building it first if it is missing.
# scripts/r36s-image.sh --tag KIND              prints the tag only (no Docker).
#
# The definitions are tools/build-image/<kind>.Dockerfile; the tag is r36s-<kind>:<first 12 hex of the SHA-256 of the definition>, so a changed
# definition is a new image and an unchanged one is never rebuilt. Every ansiapps port's build script uses it instead of installing the Debian
# packages in each run (docs/BUILD-IMAGE.md):
#     IMG="$("$R3/scripts/r36s-image.sh" build)" || IMG=""   # no r3i6nos, no Docker image: fall back to installing the packages
#     docker run --rm --platform linux/arm64 ... "$IMG" ...
# Only the tag goes to stdout; progress goes to stderr. Needs Docker (colima start).
set -eu
die() { echo "r36s-image: $*" >&2; exit 1; }
HERE="$(cd "$(dirname "$0")/.." && pwd)/tools/build-image"
tag_of() {
    f="$HERE/$1.Dockerfile"
    [ -f "$f" ] || die "no image kind '$1' (there are: $(cd "$HERE" && find . -name '*.Dockerfile' | sed 's|^\./||;s|\.Dockerfile$||' | sort | tr '\n' ' '))"
    h="$(shasum -a 256 "$f" 2>/dev/null || sha256sum "$f")"
    h="${h%% *}"
    echo "r36s-$1:${h:0:12}"
}
if [ "${1:-}" = "--tag" ]; then [ $# -eq 2 ] || die "usage: --tag KIND"; tag_of "$2"; exit 0; fi
[ $# -eq 1 ] || die "usage: r36s-image.sh build|clean|buildroot"
KIND="$1"
TAG="$(tag_of "$KIND")"
command -v docker >/dev/null || die "Docker is not installed (brew install colima docker, then colima start)"
# Colima's credential helper may be missing; an empty config is enough for public base images (the same workaround the ports' build scripts have).
if [ -z "${DOCKER_CONFIG:-}" ] && grep -q '"credsStore"[[:space:]]*:[[:space:]]*"desktop"' "$HOME/.docker/config.json" 2>/dev/null \
    && ! command -v docker-credential-desktop >/dev/null; then
    # the context (colima) lives beside that config, so keep its socket before leaving the config behind
    if [ -z "${DOCKER_HOST:-}" ]; then
        DOCKER_HOST="$(docker context inspect --format '{{.Endpoints.docker.Host}}' 2>/dev/null || true)"
        [ -n "$DOCKER_HOST" ] && export DOCKER_HOST
    fi
    DOCKER_CONFIG="$(mktemp -d "${TMPDIR:-/tmp}/r36s-image-docker.XXXXXX")"
    echo '{}' > "$DOCKER_CONFIG/config.json"
    export DOCKER_CONFIG
    trap 'rm -rf "$DOCKER_CONFIG"' EXIT
fi
docker info >/dev/null 2>&1 || die "Docker is not running (colima start)"
if docker image inspect "$TAG" >/dev/null 2>&1; then
    echo "[*] $TAG is there" >&2
else
    echo "[*] building $TAG (once; later builds reuse it) ..." >&2
    docker build --platform linux/arm64 -t "$TAG" -f "$HERE/$KIND.Dockerfile" "$HERE" >&2 || die "the build of $TAG failed"
fi
echo "$TAG"
