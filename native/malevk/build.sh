#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
out="$PWD/build/spv"
sh native/malevk/validator.sh "$out"
bin=$(ls -d "$NDK"/toolchains/llvm/prebuilt/*/bin | head -1)
"$bin/aarch64-linux-android31-clang++" -Iprotocol -std=c++17 -O2 -shared -s -fPIC \
  -fvisibility=hidden -fno-exceptions -fno-rtti -static-libstdc++ \
  -I"$NDK/sources/third_party/shaderc/third_party/spirv-tools/include" \
  native/malemony.cc native/malevk/render.cc native/malevk/gles.cc "$out/local/arm64-v8a/libSPIRV-Tools.a" \
  -Wl,--exclude-libs,ALL -Wl,-z,max-page-size=16384 -Wl,--no-undefined -landroid -lvulkan -lEGL -lGLESv2 -o "$1"
