# Malemony launcher build 9

Install over launcher build 8. Both APKs use the same local signing key
and package ID. Keep the existing container. On its next start the launcher
checks the bundled driver archive and may ask to update the container.
There is no need to reinstall V7.

## Scope

The Vulkan 1.0 guest ICD now exposes KHR surface queries, OHOS and headless
surface creation, KHR swapchains and the OHOS native buffer calls used by
the firmware loader. The guest leaves /dev/hvgr0 to Android. Driver selection
still happens before init for both phone and PC containers.

The supported standard rendering path is a single graphics queue, binary
semaphores and fences, primary command buffers and one full-frame RGBA8
clear/store render pass. FIFO swapchains have two to four image slots.
Use an infinite timeout for native acquisition. The native request API
has no per-request timeout, so finite requests currently return timeout
or not-ready. Android imports the acquired descriptor, executes the batch
and waits for its fence before the guest flushes the window. This serial
path currently opens a rendering session per submission.

The existing V7 profile continues to support its shader and texture tests.
Standard graphics pipeline creation, arbitrary draw calls, general memory
imports, partial updates, concurrent queue scheduling and GLES forwarding
remain incomplete. The driver is experimental. Firmware may require
additional extensions or operations during render_service startup.

## Evidence and next boot test

Run `sh tests/malevk.sh` with Vulkan headers, the system loader, a software
Vulkan device and SPIRV-Tools. The loader test runs 32 headless presentation
cycles and swapchain recreation. A separate test substitutes a native window
and local socket pair, checks the transferred file descriptor and reads RGB
pixels back from the real software Vulkan renderer. Neither exercises the
firmware loader or Android hardware buffers on a tablet.

No firmware boot has been verified. On the tablet, note the last startup
stage and whether the boot animation or home screen appears. If the guest
stops, the launcher's log export includes malemony.log when the graphics
log is available. It records instance, device and swapchain creation and
selected extension, native window and transport failures. An empty file
does not establish whether init ran. Check the startup and crash logs too.
Review any exported logs for private information before sharing.
