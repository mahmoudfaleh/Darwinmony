#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
echo "Test directory $out"
cxx=${CXX:-g++}
"$cxx" -std=c++17 -Iprotocol -Idrivers -shared -fPIC -fvisibility=hidden -Wl,-Bsymbolic \
  -fno-exceptions -fno-rtti drivers/vulkan/malevk-guest.cc -o "$out/libmalevk.so"
cp drivers/vulkan/malevk_icd.json "$out"
"${CC:-cc}" tests/malevk-renderer.c -ldl -o "$out/renderer"
VK_DRIVER_FILES="$out/malevk_icd.json" VK_ICD_FILENAMES="$out/malevk_icd.json" "$out/renderer"
"$cxx" -std=c++17 tests/malevk-discovery.cc -lvulkan -o "$out/discovery"
VK_DRIVER_FILES="$out/malevk_icd.json" VK_ICD_FILENAMES="$out/malevk_icd.json" "$out/discovery"
"$cxx" -std=c++17 tests/malevk-wsi.cc -lvulkan -o "$out/wsi"
VK_DRIVER_FILES="$out/malevk_icd.json" VK_ICD_FILENAMES="$out/malevk_icd.json" "$out/wsi"
for mode in flat single dual sparse; do
    src=tests/malevk-texture.cc
    flag=
    case "$mode" in
        flat) src=tests/malevk.cc ;;
        dual) flag=-DTEST_DUAL ;;
        sparse) flag=-DTEST_SPARSE ;;
    esac
    "$cxx" -std=c++17 -pthread -Iprotocol $flag "$src" -lSPIRV-Tools -lvulkan -ldl -o "$out/$mode"
    "$out/$mode" "$out/libmalevk.so"
done
"$cxx" -std=c++17 -Iprotocol -Idrivers -shared -fPIC tests/malevk-window.cc -o "$out/libnative_window.so"
"$cxx" -std=c++17 -pthread -Iprotocol -Idrivers -rdynamic tests/malevk-native.cc -lSPIRV-Tools -lvulkan -ldl -o "$out/native"
LD_LIBRARY_PATH="$out:${LD_LIBRARY_PATH:-}" "$out/native"
