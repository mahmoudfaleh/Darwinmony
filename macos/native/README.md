# Native ARM64 runtime on macOS

This is the experimental Darwin backend for Droidmony's process entry code. It runs a trusted Linux ARM64 ELF test program on Apple silicon in a Mach-O process. The test needs neither QEMU nor a Linux kernel. Phone and Desktop continue to use the VM backend.

## Run the installed probe

```sh
app=/Applications/Darwinmony.app/Contents
DROIDMONY_MOLTENVK="$app/Frameworks/libMoltenVK.dylib" \
  "$app/MacOS/msh-darwin" "$app/Resources/arm64-probe.elf" droidmony
```

For a source build run `bash macos/native/test.sh` from the repository root with Apple Clang, Zig 0.13, glslangValidator, Vulkan headers in /opt/homebrew/include and MOLTENVK_ROOT pointing to a MoltenVK installation. The test first checks file rejection and the CPU path. It then checks that the Vulkan program fails without its required library and succeeds with it.

The Linux-targeted probe imports vkGetInstanceProcAddr and vkCreateInstance from libvulkan.so.1. The test build creates a link-time library to generate ELF imports. The runtime resolves those imports against the Mac's MoltenVK. The probe allocates an 8,294,400-byte buffer, fills it, runs a SPIR-V compute shader that modifies every word, synchronizes device writes and checks all 2,073,600 results. A mismatch returns an error. The test measures correctness and does not present frames.

## Current boundary

- Shares runtime/images.h and runtime/entry.S with upstream. Darwin preserves SIMD and FP state around libSystem calls. The loader mirrors the call islands in Firmware.library for svc #0. The host applies final page protections before entering guest code.
- Supports little-endian AArch64 position-independent programs compatible with host page boundaries, relative relocations, and Vulkan GLOB_DAT and JUMP_SLOT imports. Guest code must reserve x18 and use compatible calling conventions. No general-purpose ELF interpreter or TLS yet.
- The current translation covers standard streams, exit, monotonic and wall clocks, process IDs, virtual user IDs and random bytes. Unhandled calls return Linux ENOSYS.
- Run only trusted programs built for this test. Execution is in-process with the permissions of the Mac user. There is no sandbox, guest pointer isolation, automatic loading of firmware, or bridge to arbitrary host libraries.

## Next milestones

Run the upstream dynamic loader with guest TLS, implement rooted file access, memory mappings and signals, then port the process arena, Binder, event and device services. Test one system service at a time. Integrate the existing OHOS Vulkan frontend with native buffers, synchronization and Metal presentation before selecting this backend for the VM library. Confirm application rendering and frame pacing separately from compute readback.
