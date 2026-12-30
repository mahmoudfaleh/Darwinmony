#!/bin/sh
# Read-only inventory. Run on the host with an authorized device or feed a
# saved report to --classify. Do not infer the GPU ABI from the product name.
set -eu
classify() {
    report=$(cat)
    case "$report" in
        *Maleoon*920A*)
            echo "Maleoon 920A. No verified GPU backend. Test Android hardware buffer import. Do not select the Kirin 990 build.";;
        *Maleoon*|*Maleon*|*T90A*|*T92B*)
            echo "MatePad candidate. No verified GPU backend. Do not select the Kirin 990 build.";;
        *Mali-G76*)
            case "$report" in
                *"Kirin 990"*|*Kirin990*)
                    echo "Kirin 990 / G76 candidate. Check kbase JM 11.38 per docs/kirin990.md.";;
                *) echo "Unknown SoC. No automatic selection.";;
            esac;;
        *) echo "Unknown GPU. No automatic selection.";;
    esac
}
case "${1:-}" in
  --classify) classify; exit;;
  "") ;;
  *) echo "Usage: sh tools/matepad-gpu.sh [--classify]" >&2; exit 2;;
esac
adb=${ADB:-adb}
if ! "$adb" get-state 2>/dev/null | grep -qx device; then
    echo "Select one authorized device with ANDROID_SERIAL." >&2
    exit 1
fi
report=$("$adb" shell '
for prop in ro.product.model ro.soc.model ro.hardware ro.board.platform ro.build.version.release; do
    printf "%s=" "$prop"; getprop "$prop"
done
printf "kernel="; uname -r
dumpsys SurfaceFlinger 2>/dev/null | grep -i "GLES:" | head -n 1
for node in /dev/mali0 /dev/kgsl-3d0 /dev/dri/renderD* /dev/hvgr*; do
    if [ -e "$node" ]; then echo "GPU node: $node"; fi
done
for lib in /vendor/lib64/hw/vulkan.*.so; do
    if [ -e "$lib" ]; then echo "Vendor Vulkan: $lib"; fi
done')
printf '%s\n' "$report"
printf '%s\n' "$report" | classify
