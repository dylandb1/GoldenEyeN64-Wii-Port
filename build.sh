#!/bin/sh
# Builds a Wii program in Docker, on Linux, macOS or Git Bash. Example: ./build.sh ge-wii
# Usage: ./build.sh [project] [make arguments...]
cd "$(dirname "$0")" || exit 1
here=$(pwd -W 2>/dev/null || pwd)
project=${1:-ge-wii}
[ $# -gt 0 ] && shift
[ $# -gt 0 ] || set -- all
# On Linux files made in Docker would otherwise belong to root.
user=
[ "$(uname -s)" = Linux ] && user="--user $(id -u):$(id -g)"
MSYS_NO_PATHCONV=1 exec docker run --rm --network none $user -v "$here:/work" -w "/work/$project" \
    devkitpro/devkitppc:latest make -j4 "$@"
