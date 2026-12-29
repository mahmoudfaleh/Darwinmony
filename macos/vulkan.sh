# Sourced after guest.sh. Keep the Android libraries unchanged.
mkdir -p cross/include
ln -sfn /opt/homebrew/include/vulkan cross/include/vulkan
ln -sfn /opt/homebrew/include/vk_video cross/include/vk_video
for f in shrink.comp across.comp down.frag all.vert; do
  glslangValidator -V --target-env vulkan1.1 -Os "$src/../drivers/vulkan/blur/$f" --vn "sh_${f%.*}" -o "cross/$f.h" >/dev/null
done
compile_driver -c "$src/../drivers/display/gralloc.cc" -o cross/gralloc.o
compile_driver -c "$src/../drivers/vulkan/icd.cc" -o cross/icd.o
"$ZIG" ld.lld -shared -Bsymbolic --eh-frame-hdr -z max-page-size=16384 -soname libdisplay_buffer_vdi_impl.z.so cross/gralloc.o cross/libhilog.so cross/libc++.so cross/libc.so -o ram/gralloc.so
"$ZIG" ld.lld -shared -Bsymbolic --eh-frame-hdr -z max-page-size=16384 -soname vulkan.msh.so cross/icd.o cross/libhilog.so cross/libc.so -o ram/vulkan.msh.so
"$ZIG" cc -target aarch64-linux-musl -O2 -fPIC -c "$src/cancel.c" -o cross/compat.o
"$ZIG" ld.lld -shared -soname cancel.so cross/compat.o cross/libc.so -o ram/cancel.so
