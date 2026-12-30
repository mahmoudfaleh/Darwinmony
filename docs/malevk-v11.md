# Malemony launcher build 11

Install over build 10 and keep the current phone or PC container. Accept the
bundled driver update on the next start. There is no separate test APK.

## Startup

The build 10 tablet report showed a successful guest GLES draw and readback,
firmware discovery of the Malemony Vulkan device, and repeated signal 11 exits
of render_service. The display driver connected. There was no crash stack in
that export. These observations do not establish which call caused the fault.

Build 11 adds pipeline cache entry points, coherent mapped memory range
checks, single-queue pipeline barriers and checks before using native images
and framebuffers. The cache exports an identity header only. Host pipeline
compilation remains deferred until submission. No boot is confirmed yet.

If the service exits, check **Logs → Runtime** for render_service entries.
An early unhandled SIGSEGV can now report the faulting module and caller
offsets. The runtime leaves an existing signal handler intact, and firmware
can replace the diagnostic handler. **Logs → GPU driver** shows the probe
results with repeated early HiLog connection warnings removed. Save all logs
for the Malemony driver trace, including rejected features and extension
lookups. A lookup by itself does not indicate a fatal error. Remove private
information before sharing.

## Rendering

- A single render pass can use up to eight distinct combinations of pipeline,
  buffers and bound descriptor sets. Vertex/index bytes and sampled pixels
  are read at submission. The host checks every draw against its own buffer
  and validates reflected shader bindings before replay.
- Up to four descriptor set positions and two combined image samplers are
  supported in total. Use one RGBA8 linear image per sampled binding, at most
  128 by 128 pixels each, nearest filtering and clamp-to-edge. Combined
  geometry and image uploads must fit the existing 128 KiB payload including
  metadata. Uniform buffers, storage descriptors and descriptor arrays are
  still missing.
- The opt-in GLES client exports maleglesOpenWindow(window, width, height)
  and maleglesSwapBuffers(). It shares native window handling with Vulkan.
  It waits for acquisition, copies the pbuffer in vertically flipped strips,
  respects the destination stride and flushes or aborts each window buffer.
  This requires CPU-mappable RGBA8 buffers. Firmware applications continue
  to use their existing EGL provider. The new entry points require explicit
  use and do not yet provide general system EGL compatibility.

Run `sh tests/malevk.sh` and `sh tests/malegles.sh` as described in
[build 10](malevk-v10.md). The software Vulkan test checks a two-pipeline
split frame with a sampled descriptor at binding 7. The simulated GLES
window test checks three padded frames and failure on a short allocation.
Physical presentation and HarmonyOS boot require testing on the tablet.
