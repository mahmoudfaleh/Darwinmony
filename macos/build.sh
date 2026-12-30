#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
src="$PWD"
W="${DROIDMONY_WORK:-$src/../build/mac}"
A="${DROIDMONY_APP:-$src/../build/Darwinmony.app}/Contents"
R="$A/Resources"
mkdir -p "$W" "$A/MacOS" "$R"
cp Info.plist "$A/"
cd "$W"
fetch() {
  test -f "$1" || curl -fLsS "$2" -o "$1"
  echo "$3  $1" | shasum -a 256 -c -
}
base=https://dl-cdn.alpinelinux.org/alpine/v3.22/main/aarch64
fetch kernel.apk "$base/linux-virt-6.12.123-r0.apk" 0f83056e9cdd366f7e75eba4dc738c823b573d04c194a4c196285f351b4878ea
fetch busy.apk "$base/busybox-static-1.37.0-r24.apk" 109b73f1c6cddcc7b4f16daf95fa2c2b907c80fe19287978a30f84c5efdc336c
fetch droidmony-0.2.0.apk https://github.com/NarYuki/Droidmony/releases/download/v0.2.0/droidmony-0.2.0.apk 677ff3cda274d7450d34e5cb1d8da7ee2bf8045ed8021f699888548af74fbdb3
mkdir -p ram/{bin,proc,sys,dev,run,root/bin,tmp}
tar xOf kernel.apk boot/vmlinuz-virt >"$R/linux"
cp "$src/network.sh" ram/
for m in failover net_failover virtio_net virtio_blk virtio_mmio crc32c_generic crc16 mbcache jbd2 ext4; do
 tar xOf kernel.apk "*/$m.ko.gz" | gzip -d >"ram/$m.ko"
done
tar xOf busy.apk bin/busybox.static >ram/bin/busybox
ln -sf busybox ram/bin/sh
cp ram/bin/busybox ram/root/bin/
ZIG=${ZIG:-zig}
. "$src/runtime.sh"
. "$src/guest.sh"
. "$src/vulkan.sh"
cp "$src/init" ram/
chmod +x ram/{init,msh,bin/busybox,root/bin/busybox}
(cd ram && find . | cpio -o -H newc >"$R/initrd")
if ! test -d scrcpy; then
 git clone --depth 1 --branch v5.0.1 https://github.com/Genymobile/scrcpy.git
fi
test "$(git -C scrcpy rev-parse HEAD)" = a60891aea193d92e7e5c3942700eca63f9d19a5f
if ! git -C scrcpy apply --reverse --check "$src/viewer.patch" 2>/dev/null; then
 git -C scrcpy apply "$src/viewer.patch"
fi
test -f scrcpy/build/build.ninja || meson setup scrcpy/build scrcpy -Dcompile_server=false -Dportable=true -Dbuildtype=release
ninja -C scrcpy/build
cp scrcpy/build/app/scrcpy "$A/MacOS/Viewer"
cp /opt/homebrew/share/scrcpy/scrcpy-server "$A/MacOS/"
cp scrcpy/LICENSE "$R/Viewer-LICENSE"
cp "$src/../LICENSE" "$R/"
cp "$src/../THIRD_PARTY.md" "$R/"
cd "$src"
python3 icon.py "$W"
cp "$W/Darwinmony.icns" "$R/"
swiftc -O -parse-as-library Droidmony.swift Machines.swift MetalScreen.swift -o "$A/MacOS/Darwinmony"
bash "$src/restore.sh" "$A/Frameworks"
cp "${MOLTENVK_ROOT:-/opt/homebrew/opt/molten-vk}/LICENSE" "$R/MoltenVK-LICENSE"
ZIG="$ZIG" bash "$src/native/test.sh"
native=${DROIDMONY_NATIVE_BUILD:-"$src/../build/native"}
cp "$native/msh-darwin" "$A/MacOS/"
cp "$native/probe" "$R/arm64-probe.elf"
chmod 644 "$R/arm64-probe.elf"
codesign -fs - --deep "$A/.."
