# Malemony launcher for MatePad 12 X

This branch builds the existing Android launcher with the package ID
`moe.n4tsu.ash.malemony`. It installs separately from Droidmony and the V7
diagnostic and keeps its own downloads, containers and settings.

1. Open Malemony and look for **Maleoon 920A · Vulkan** on the hardware page.
   If it is missing, record that page before spending data on firmware.
2. Review battery and child process limits. If the tablet lacks a developer
   switch and ADB is unavailable, setup can continue with the limit in place.
   Android may stop guest processes during startup.
3. Create a phone or PC container. The launcher downloads the selected
   firmware separately. Start the container and keep the startup log if it
   stops or the screen stays blank. Remove personal information before sharing.

See [build 11](malevk-v11.md) for multi-pipeline rendering, sampled descriptors,
GLES window presentation and render_service crash diagnostics.

## What is tested

On the LRT-W09 running HarmonyOS 4.3, the V7 report confirmed guest process
separation, device creation before display allocation, sparse descriptor
bindings, split push constants, a release fence and layer attachment.
That test used an Android service. A firmware boot and ordinary HarmonyOS
applications still need testing. The [swapchain update](malevk-wsi.md) adds a standard
clear-and-present path to the same launcher. General application rendering
and GLES forwarding remain unfinished.

The launcher checks the graphics node and host Vulkan capabilities before
selecting the same libmalevk.so in the phone or PC ICD manifest. It preserves
the Mesa path for other devices. Build with the repository build.sh workflow.
Test selection with `:shared:jvmTest` and the command bridge with
`sh tests/malevk.sh` on a Vulkan test host.

The initial locally signed launcher APK uses the unchanged Mesa and HUKS
binaries from NarYuki/Droidmony v0.2.0. The upstream APK was checked against
its published SHA-256 digest
`677ff3cda274d7450d34e5cb1d8da7ee2bf8045ed8021f699888548af74fbdb3`.

See [V12 guest device startup](malevk-v12.md) for the device and queue check.

V13 adds the KHR memory requirements, dedicated allocation and batch binding
entry points for supported buffers and images. The first successful call to
each batch binding function per guest process is recorded in `malemony.log`.
Absence of a line can also mean the guest used the original Vulkan 1.0 calls.
The device still reports Vulkan 1.0. Sparse resources, device groups and
swapchain binding chains are unsupported. The existing V12 device check
continues to request only the two OHOS extensions so its result remains
comparable between builds.
