# Debian 12 has the same C library as the Flip, glibc 2.36. Anything built on a
# newer system might not start there.
FROM debian:bookworm-slim@sha256:8fc23199a66929a35c183c2592c022cd5a99f07fd512fc0e1b9cee4b7329fe2c

# Python and rsync are for the scripts. The rest builds the engine.
RUN apt-get update -qq \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential ccache cmake libsdl2-dev ninja-build pkg-config python3 rsync zlib1g-dev \
 && rm -rf /var/lib/apt/lists/*
