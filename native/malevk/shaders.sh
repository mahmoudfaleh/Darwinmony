#!/bin/sh
set -eu
cd "$(dirname "$0")"
for stage in vert frag; do
  "$NDK/shader-tools/linux-x86_64/glslc" -O -mfmt=num "flat.$stage" -o "flat.$stage.inc"
done
