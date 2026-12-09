# The shared clean-install image for the ports' clean-room runs: Debian 12 with only what the unit's image has that a port needs
# (libsdl2-2.0-0 and python3, for deb_watcher.py), so a package that needs more fails here as it would on the unit.
# Built by scripts/r36s-image.sh (tag r36s-clean:<hash of this file>). Never add a build tool to it.
FROM debian:bookworm
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends libsdl2-2.0-0 python3 \
 && rm -rf /var/lib/apt/lists/*
