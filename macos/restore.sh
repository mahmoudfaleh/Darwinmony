#!/bin/bash
set -eu
src="$(cd "$(dirname "$0")" && pwd)"
dst="$1"
mvk="${MOLTENVK_ROOT:-/opt/homebrew/opt/molten-vk}"
mkdir -p "$dst"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
glslangValidator -V --target-env vulkan1.1 -Os "$src/restore.comp" --vn restore_spv -o "$tmp/restore.h"
cp "$mvk/lib/libMoltenVK.dylib" "$dst/"
chmod u+w "$dst/libMoltenVK.dylib"
install_name_tool -id @rpath/libMoltenVK.dylib "$dst/libMoltenVK.dylib"
clang -O3 -dynamiclib -I/opt/homebrew/include -I"$tmp" "$src/Restore.c" -L"$dst" -lMoltenVK -Wl,-rpath,@loader_path -o "$dst/Restore.dylib"
codesign -fs - "$dst/libMoltenVK.dylib" "$dst/Restore.dylib"
