# Malemony launcher build 10

Install the locally signed build 10 over build 9. Keep the existing container.
The launcher may offer to update its drivers at startup. No separate GPU test
APK is needed.

On Maleoon, the first guest start in a launcher session runs
`/vendor/bin/msh_graphics` after the helper starts listening and before init.
The launcher allows six seconds and continues if the check fails. Open the
container's **Logs → GPU driver** or look for `graphics.log` in the log export.
An automatic retry can move it to the preceding start.

- **Malemony guest runtime started** confirms execution of the guest binary.
- **GLES shader draw and readback** checks two pixels in an offscreen image.
  Stage 1 means the library failed to load, stage 2 a missing symbol, stage 3
  a connection or context failure, stages 4 and 5 shader compile or program
  link failure and stage 6 a rendering or readback failure.
- **Firmware Vulkan discovery** asks the firmware loader to enumerate the
  virtual device. Services may still be unavailable before init. Stage 1
  means no loader, stages 2 and 3 missing entry points, stage 4 instance
  creation failure, stage 5 missing instance functions, stage 6 no device
  and stage 7 a different device.

Neither result confirms that render_service or the home screen started.
Record the last visible startup stage too. Review logs before sharing.

## Supported Vulkan path

The Vulkan 1.0 guest now accepts a vertex and fragment shader pair with
main entry points, one RGBA8 attachment, one floating-point vertex attribute
at location zero (two to four components), and optional 16- or 32-bit
indices. It supports line and triangle lists and strips, triangle fans,
culling, color masks, two source-over blend modes, static or dynamic
viewport and scissor, and direct and indexed instanced draws with offsets.
The host validates SPIR-V at submission and checks vertex and index ranges.
The standard path uses one pipeline and vertex stream per command buffer,
64 KiB buffers, at most 16,384 normalized indices and a bounded batch.
Standard descriptor-backed textures, multiple pipelines per pass, depth,
indirect draws and compute remain unfinished. V7 texture tests still use
the earlier private profile.

## GLES and tests

The opt-in libmalegles.so uses maleglesOpen and maleglesClose around a
subset of GLES 2 calls. Android provides an EGL pbuffer and compiles GLSL.
The client supports one float array, clear, draw and RGBA8 readback.
Firmware applications still use the existing Mesa libraries. The bridge
does not provide a system EGL replacement or on-screen GLES presentation.

Run `sh tests/malevk.sh` with Vulkan and SPIRV-Tools and
`sh tests/malegles.sh` with Vulkan headers, EGL, GLES2 and Mesa software
rendering. The Vulkan tests exercise system loader dispatch, a mock OHOS
window, real software Vulkan pixel readback and invalid index rejection.
The GLES test runs the guest check against the host over a socketpair.
The tablet's firmware and Maleoon driver are needed for boot verification.
