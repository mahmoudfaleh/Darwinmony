# Apple silicon port handoff

Continue on [mahmoudfaleh/Darwinmony MacOS](https://github.com/mahmoudfaleh/Darwinmony/tree/MacOS). Keep the port aligned with NarYuki/Droidmony. The last merged upstream commit is d6d990ba744983a564f307236603b6936e098500. Use the separate [MatePad branch](https://github.com/mahmoudfaleh/Darwinmony/tree/kirin/matepad-12x) for physical tablet work.

## Reproduce

Follow [the Mac guide](README.md) for build dependencies, firmware and the Metal probe. Run macos/build.sh and macos/test.sh with Bash, then macos/firmware-test.sh. Use separate disposable output folders for Phone and Desktop. Reuse a stopped test overlay for the persistence check. Never run two writers against one disk. Keep firmware, account files, identifiers and raw logs local.

## Native runtime

Start with [the Darwin backend](native/README.md). Run bash macos/native/test.sh and the installed probe. The ELF program resolves libvulkan.so.1 imports through MoltenVK and verifies every output word after vkCmdDispatch. Keep this test independent of QEMU. It does not establish support for a HarmonyOS app. The VM still uses guest Lavapipe.

## Where to continue

1. Verify setup on a clean overlay and then reboot it. Use --local-setup for the VM settings path. The original wizard profile comes from Main.cable() via setup-guide.py. Check the mounted profile, primary account completion and launcher events separately. Let the owner handle agreements and sign-in. Test that completed setup stays complete on a second boot.
2. Exercise drivers/audio/audio.cc through macos/sound.h and GuestSound in MetalScreen.swift. The PCM ring, decoding and video multiplexing have tests. Confirm audible playback with a guest system sound and check pause, mute, output changes and underruns under load.
3. Check app layouts on Tablet and 1080p with the same touch targets after resizing. Review the Phone status bar after setup. Record clipping by app and resolution. Tablet uses the existing firmware with a different size and density.
4. Test moving the live Metal window between actual displays. The control packet was tested at 100, 60 and 120 Hz. Count unique guest updates, presentation and interpolation separately. Include stalls and a repeatable workload.
5. Profile the guest Vulkan path before changing it. The current Mac shader reconstructs display blocks. Guest applications still see software Vulkan. Keep upstream ICD, runtime, allocation and synchronization semantics. Validate any host command translation with physical device identity, shader output readback, fence tests and a real application trace before claiming guest GPU acceleration.

The Mac build compiles runtime/build.sh with a Zig linker adapter, checks the firmware entry address and shares shaders with the Android build. Review these interfaces on each upstream merge. Keep local VM fixes scoped to the Mac path.
