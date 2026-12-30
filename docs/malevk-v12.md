# V12 guest device startup

The V11 guest could enumerate the display bridge, then return
`VK_ERROR_EXTENSION_NOT_PRESENT` (−7) when the loader requested both
`VK_OHOS_native_buffer` and `VK_OHOS_external_memory`. This was reproduced
locally with the request from tests/dev.cc. A signal 11 alone cannot establish
that the rendering service crashed for this reason.

## Tablet check

Install the same-signed launcher update, keep the existing container and
apply the driver update when prompted. Start the guest. In **Logs → GPU driver**
look for these lines from the guest helper.

```
OHOS Vulkan device creation returned 0
Firmware Vulkan device and queue: passed (0)
```

Stage 8 means a loader function was unavailable, 9 means device creation
failed, 10 indicates a missing device function and 11 indicates queue
submission or completion failed. The helper uses an empty submission.
A pass does not establish that render_service drew a frame. If boot stops,
save all logs after the failure, including Runtime and GPU driver.

## Coverage

* The system-loader test in tests/malevk.sh creates a device with both
  extensions and checks buffer and RGBA8 transfer results at submission.
  Transfers use coherent guest memory before rendering, with up to 64
  operations per command buffer. Interleaved rendering and transfers
  are outside this implementation.
* The native test uses mock OHOS buffers and checks reference lifetimes,
  stride rejection and rendering through an imported file descriptor.
  The guest retains the buffer and duplicates its descriptor.
* External memory support covers dedicated RGBA8 color targets. General
  export, sampled external images and YUV conversion remain unsupported.
  This is a partial Vulkan implementation. Linux tests cannot verify the
  tablet's firmware loader, native buffer ABI or guest boot.
