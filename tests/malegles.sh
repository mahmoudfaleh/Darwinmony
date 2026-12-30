#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cxx=${CXX:-g++}
"$cxx" -std=c++17 -Iprotocol -Idrivers -shared -fPIC -fvisibility=hidden -Wl,-Bsymbolic tests/malegles-client.cc -o "$out/client.so"
"${CC:-cc}" -DTEST_GLES -c drivers/helpers/graphics.c -o "$out/test.o"
"$cxx" -std=c++17 -pthread -Iprotocol -Idrivers tests/malegles.cc native/malevk/gles.cc "$out/test.o" -ldl -lEGL -lGLESv2 -o "$out/test"
"$cxx" -std=c++17 -Iprotocol -Idrivers -shared -fPIC tests/malevk-window.cc -o "$out/libnative_window.so"
LD_LIBRARY_PATH="$out:${LD_LIBRARY_PATH:-}" EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 "$out/test" "$out/client.so"
