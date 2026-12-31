#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for test in guest-vsync pending-frame surface-recovery; do
    "${CXX:-g++}" -std=c++20 -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
        -Iprotocol "tests/$test.cc" -Wl,--gc-sections -o "$out/$test"
    "$out/$test"
    echo "$test passed"
done
