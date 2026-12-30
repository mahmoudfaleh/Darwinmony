# Sourced from build.sh with the guest working directory as cwd
mkdir -p deps ram/{lib,usr/lib}
while read -r sum file; do
  fetch "deps/$file" "$base/$file" "$sum"
done <"$src/alpine.sha256"
tar xOf deps/musl-*.apk lib/ld-musl-aarch64.so.1 >ram/lib/ld-musl-aarch64.so.1
ln -sf ld-musl-aarch64.so.1 ram/lib/libc.musl-aarch64.so.1
tar xOf deps/e2fsprogs-extra-*.apk usr/sbin/resize2fs >ram/bin/resize2fs
for file in deps/e2fsprogs-libs-*.apk deps/lib*.apk; do
  tar xf "$file" -C ram 'usr/lib/*.so.*'
done
chmod +x ram/bin/resize2fs ram/lib/ld-musl-aarch64.so.1
cp "$src/modules" ram/
while read -r m; do
  tar xOf kernel.apk "*/$m.ko.gz" | gzip -d >"ram/$m.ko"
done <ram/modules
ZIG=${ZIG:-zig}
"$ZIG" cc -target aarch64-linux-musl -static -O2 -I"$src/../protocol" "$src/display.c" -o ram/display
# Build only the guest display composer against musl headers and OHOS ABI names.
H=$("$ZIG" env | python3 -c 'import json,sys;print(json.load(sys.stdin)["lib_dir"])')
mkdir -p cross
compile_driver() {
  clang++ -target aarch64-linux-musl -nostdinc -nostdinc++ -isystem "$H/include" -isystem "$H/libc/include/aarch64-linux-musl" -isystem "$H/libc/include/generic-musl" -isystem "$H/libc/include/any-linux-any" -I"$src/../drivers" -I"$src/../protocol" -march=armv8.2-a -mno-outline-atomics -O2 -fPIC -fno-exceptions -fno-rtti -fno-stack-protector -fno-threadsafe-statics -fvisibility=hidden -std=c++20 -DSYSTEM_NEW -fno-sized-deallocation -DLOCAL_MAC -Icross -Icross/include "$@"
}
compile_driver -c "$src/../drivers/display/composer.cc" -o cross/composer.o
stub() {
  local lib=$1
  shift
  for sym in "$@"; do printf '.globl %s\n.type %s,%%function\n%s: ret\n' "$sym" "$sym" "$sym"; done >"cross/$lib.s"
  clang -target aarch64-linux-musl -c "cross/$lib.s" -o "cross/$lib.o"
  "$ZIG" ld.lld -shared -soname "$lib" "cross/$lib.o" -o "cross/$lib"
}
stub libhilog.so HiLogPrint
stub libc++.so _Znwm _ZdlPv
stub libc.so malloc free
"$ZIG" ld.lld -shared -Bsymbolic --eh-frame-hdr -z max-page-size=16384 -soname libdisplay_composer_vdi_impl.z.so cross/composer.o cross/libhilog.so cross/libc++.so cross/libc.so -o ram/composer.so
"$ZIG" cc -target aarch64-linux-musl -static -O2 "$src/input.c" -o ram/input
cp "$src/input.sh" ram/

compile_driver -c "$src/../drivers/audio/audio.cc" -o cross/audio.o
"$ZIG" ld.lld -shared -Bsymbolic --eh-frame-hdr -z max-page-size=16384 -soname libaudio_primary_impl.z.so cross/audio.o cross/libhilog.so cross/libc++.so cross/libc.so -o ram/audio.so
python3 "$src/setup-guide.py" ram/guest-guide.json
