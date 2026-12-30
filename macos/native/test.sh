#!/bin/bash
set -eu
cd "$(dirname "$0")"
out="${DROIDMONY_NATIVE_BUILD:-$PWD/../../build/native}"
mkdir -p "$out"
glslangValidator -V --target-env vulkan1.0 -Os check.comp --vn check_spv -o "$out/check.h"
clang++ -O2 -Wall -Wextra -std=c++17 darwin.cc ../../runtime/entry.S -o "$out/msh-darwin"
zig="${ZIG:-zig}"
cc=("$zig" cc -target aarch64-linux-musl -I"$out" -ffreestanding -ffixed-x18 -fpie -O2 -idirafter /opt/homebrew/include)
"${cc[@]}" -c probe.c -o "$out/probe.o"
"${cc[@]}" -DCPU_ONLY -c probe.c -o "$out/cpu.o"
clang -target aarch64-linux-musl -c start.S -o "$out/start.o"
# A link-time import library. Only the symbols are used. At runtime their
# standard ELF relocations are resolved directly against MoltenVK.
printf '.text\n.global vkGetInstanceProcAddr,vkCreateInstance\n.type vkGetInstanceProcAddr,%%function\n.type vkCreateInstance,%%function\nvkGetInstanceProcAddr: brk #0\nvkCreateInstance: brk #0\n' |
    clang -target aarch64-linux-musl -x assembler -c -o "$out/imports.o" -
"$zig" ld.lld -shared -soname libvulkan.so.1 "$out/imports.o" -o "$out/imports.so"
link=("$zig" ld.lld -z max-page-size=16384 -pie --no-dynamic-linker "$out/start.o")
"${link[@]}" -o "$out/cpu" "$out/cpu.o"
"${link[@]}" -o "$out/probe" "$out/probe.o" "$out/imports.so"
file "$out/msh-darwin" "$out/probe"
if "$out/msh-darwin" "$out/msh-darwin" 2>/dev/null; then exit 1; fi
env -u DROIDMONY_MOLTENVK "$out/msh-darwin" "$out/cpu" droidmony
if env -u DROIDMONY_MOLTENVK "$out/msh-darwin" "$out/probe" droidmony 2>/dev/null; then exit 1; fi
DROIDMONY_MOLTENVK="${MOLTENVK_ROOT:-/opt/homebrew/opt/molten-vk}/lib/libMoltenVK.dylib" "$out/msh-darwin" "$out/probe" droidmony
