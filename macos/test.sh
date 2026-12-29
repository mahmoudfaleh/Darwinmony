#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
W="${DROIDMONY_WORK:-$PWD/../build/mac}"
swiftc Machines.swift MachineTests.swift -o "$W/MachineTests"
"$W/MachineTests"
cd "${DROIDMONY_APP:-$PWD/../build/Droidmony.app}/Contents"
codesign --verify --deep --strict ..
MacOS/Viewer --version
check_profile() {
  local profile="$1"
  shift
  args=(-machine virt -cpu host -accel hvf -smp 2 -m 512 -kernel Resources/linux -initrd Resources/initrd -display none -serial stdio -monitor none -no-reboot -nic none)
  extra=""
  if [[ -n "${1:-}" ]]; then
    args+=(-drive "file=$1,format=raw,if=none,id=root,snapshot=on" -device virtio-blk-device,drive=root)
    extra=" container=1"
  fi
  result=$(qemu-system-aarch64 "${args[@]}" -append "console=ttyAMA0 quiet panic=1 profile=$profile$extra")
  echo "$result"
  grep -q "Droidmony / $profile" <<<"$result"
  grep -q 'Runtime check passed' <<<"$result"
  grep -q 'msh: ready' <<<"$result"
}
check_profile phone "$@" &
phone=$!
check_profile desktop "$@" &
desktop=$!
wait "$phone"
wait "$desktop"
