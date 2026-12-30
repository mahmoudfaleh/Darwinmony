#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
python3 setup-test.py
W="${DROIDMONY_WORK:-$PWD/../build/mac}"
swiftc Machines.swift MachineTests.swift -o "$W/MachineTests"
"$W/MachineTests"
swiftc -O -parse-as-library MetalScreen.swift MetalTests.swift -o "$W/MetalTests"
"$W/MetalTests"
restore="${DROIDMONY_APP:-$PWD/../build/Darwinmony.app}/Contents/Frameworks/Restore.dylib"
if [[ -f "$restore" ]]; then
    DARWINMONY_RESTORE="$restore" "$W/MetalTests"
fi
cd "${DROIDMONY_APP:-$PWD/../build/Darwinmony.app}/Contents"
codesign --verify --deep --strict ..
MacOS/Viewer --version
DROIDMONY_MOLTENVK="$PWD/Frameworks/libMoltenVK.dylib" MacOS/msh-darwin Resources/arm64-probe.elf droidmony
check_profile() {
  local profile="$1"
  shift
  args=(-machine virt -cpu host -accel hvf -smp 2 -m 512 -kernel Resources/linux -initrd Resources/initrd -display none -serial stdio -monitor none -no-reboot -nic none)
  local mode=xres=720,yres=1440
  if [[ $profile == desktop ]]; then mode=xres=1600,yres=1000; fi
  args+=(-global virtio-mmio.force-legacy=false -device "virtio-gpu-device,$mode" -device virtio-keyboard-device -device virtio-mouse-device)
  extra=" graphics=1"
  if [[ -n "${1:-}" ]]; then
    args+=(-drive "file=$1,format=raw,if=none,id=root,snapshot=on" -device virtio-blk-device,drive=root)
    extra+=" container=1"
  fi
  result=$(qemu-system-aarch64 "${args[@]}" -append "console=ttyAMA0 quiet panic=1 profile=$profile$extra")
  echo "$result"
  grep -q "Darwinmony / $profile" <<<"$result"
  grep -q "Audio ring readback passed" <<<"$result"
  grep -q 'Framebuffer readback passed' <<<"$result"
  grep -q 'Runtime check passed' <<<"$result"
  grep -q 'msh: ready' <<<"$result"
}
check_profile phone "$@" &
phone=$!
check_profile desktop "$@" &
desktop=$!
wait "$phone"
wait "$desktop"
