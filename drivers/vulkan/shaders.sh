# Keep the descriptor set in the SPIR-V and the pipeline layout in agreement.
for f in shrink.comp across.comp down.frag; do
  for set in 3 5; do
    glslangValidator -DHPS_SET=$set -V --target-env vulkan1.1 -Os drivers/vulkan/blur/$f --vn sh_${f%.*}_$set -o "$T"/$f.$set.h > /dev/null
  done
done
glslangValidator -V --target-env vulkan1.1 -Os drivers/vulkan/blur/all.vert --vn sh_all -o "$T"/all.vert.h > /dev/null
