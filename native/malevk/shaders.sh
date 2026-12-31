#!/bin/sh
set -eu
cd "$(dirname "$0")"
for stage in mesh.vert paired.vert paired.frag table.frag runtime.frag blocks.vert mesh.frag input.frag flat.vert flat.frag texture.vert texture.frag dual.frag sparse.vert sparse.frag; do
  "$NDK/shader-tools/linux-x86_64/glslc" -O -mfmt=num "$stage" -o "$stage.inc"
done
