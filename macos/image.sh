#!/bin/bash
# Run after TryKt has finished on a case-sensitive APFS volume.
set -euo pipefail
cd "$(dirname "$0")"
src=$PWD
stage=${DROIDMONY_STAGE:-/Volumes/DroidmonyBuild}
library=${DROIDMONY_LIBRARY:-/Volumes/Files/Droidmony}
case "${1:-}" in
    phone) name=Pura-107;;
    desktop) name=MateBook-105;;
    *) echo "Usage: image.sh phone|desktop" >&2; exit 2;;
esac
files="$stage/$1/root"
test -f "$files/system/bin/init"
test -f "$files/system/lib/ld-musl-aarch64.so.1.stubs"
test -f "$files/vendor/lib64/libdisplay_composer_vdi_impl.z.so"
test -d "$library"
mkdir -p "$library/Images" "$stage/mesa"
base="$library/Images/$name.qcow2"
if [[ -e "$base" ]]; then echo "An existing base image cannot be replaced while disks depend on it." >&2; exit 1; fi
(
    cd "$stage/mesa"
    while read -r sum section file; do
        test -f "$file" || curl --retry 3 -fsSL "https://dl-cdn.alpinelinux.org/alpine/v3.22/$section/aarch64/$file" -o "$file"
        echo "$sum  $file" | shasum -a 256 -c -
        if [[ ! -f ".$file.done" ]]; then
            tar xf "$file" 'usr/lib/*.so*'
            touch ".$file.done"
        fi
    done <"$src/mesa.sha256"
)
test ! -L "$files/mesa"
mkdir -p "$files/mesa"
cp -a "$stage/mesa/usr/lib/." "$files/mesa/"
ln -sfn /lib/ld-musl-aarch64.so.1 "$files/mesa/libc.musl-aarch64.so.1"
# Point the Alpine Vulkan library at the cancellation compatibility library.
python3 - "$files/mesa/libvulkan_lvp.so" <<'PY'
import pathlib,sys
p=pathlib.Path(sys.argv[1])
d=p.read_bytes()
old=b'libc.musl-aarch64.so.1\0'
if d.count(old)!=1: raise SystemExit("Unexpected Lavapipe linkage")
p.write_bytes(d.replace(old,b'cancel.so'.ljust(len(old),b'\0')))
PY
echo "Building ext4 image for $name"
raw="$stage/$name.raw"
if test ! -e "$raw"; then
    /opt/homebrew/opt/e2fsprogs/sbin/mke2fs -t ext4 -F -m 0 -b 4096 -E lazy_itable_init=1,lazy_journal_init=1 -d "$files" "$raw.partial" 20G
    mv "$raw.partial" "$raw"
fi
echo "Converting system image"
qemu-img convert -p -f raw -O qcow2 "$raw" "$base.partial"
qemu-img check "$base.partial"
mv "$base.partial" "$base"
echo "Base image ready: $name"
