#!/bin/bash
# Builds the native Linux game inside the build image (linux/docker).  ./linux/build.sh [ninja args...]
# BUILD_DIR=build/other ./linux/build.sh ... uses another build directory.
#   docker build -t pirates64-linux-build linux/docker      (once)
#   python3 tools/gamebryo/port.py prepare && python3 linux/tools/gensources.py   (once: engine working copy)
set -e
ROOT="$(dirname "$(dirname "$(readlink -f "$0")")")"
exec docker run --rm -e B="${BUILD_DIR:-build/linux}" -e CMAKE_ARGS="$CMAKE_ARGS" -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ROOT":"$ROOT" -w "$ROOT" pirates64-linux-build sh -c '
  [ -f $B/build.ninja ] || cmake -S linux -B $B -G Ninja \
      -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_EXPORT_COMPILE_COMMANDS=ON $CMAKE_ARGS >/dev/null
  ninja -C $B "$@"' sh "$@"
