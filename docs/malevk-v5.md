# Malemony V5 — guest resources and textured draws

Install Malemony-v5.apk after testing V4. It uses the same package name
and updates V4 in place when signed with the same key. Save the V4 report
first. Look for a cyan triangle on the left and a pink triangle on the
right, both checkered, on a dark blue background. Record any missing or
solid fill even if the report passes. The app checks submission and layer
attachment. It cannot confirm the final colors on the tablet.

## Loader and resources

The Android guest service loads libguest.so. Its explicit loader opens
libmalevk.so with local scope, bootstraps one device with malevkOpenEndpoint
and resolves calls through vkGetDeviceProcAddr. Unknown names return null.
The ARM64 musl build exports the same interface. The test passes connected
sockets via Binder. For the guest runtime the default endpoint uses MSHDISP.

One context owns up to 16 guest staging allocations totaling 4 MiB and
eight shader modules. Only staging memory type zero is implemented.
Allocation IDs change on reuse. Mapping checks offsets, sizes and duplicate
maps. The guest copies the shader code at module creation. A private
malevkUploadTexture call transfers a snapshot of tightly packed RGBA8
pixels and both modules to the host. A texture can be up to 128 by 128.
V5 frees guest allocations and modules before drawing.

The host checks the complete packet and accepts only the supplied
texture.vert and texture.frag SPIR-V pair. It sets up one combined image
sampler at set 0, binding 0. A mapped transfer buffer is flushed, copied
to an optimal image and transitioned for fragment sampling. Subsequent
draws reuse that image. A new upload replaces the pipeline and texture
after synchronous completion. The existing V4 untextured path remains
available before the first upload.

This is an experimental profile. The ordinary guest Vulkan loader does
not discover it as an ICD. General guest instance and device creation,
arbitrary shaders, multiple textures, descriptor updates, memory binding
and asynchronous submissions remain open. The test service uses Android
libc and cannot establish HarmonyOS guest boot compatibility.

## Reproduce

Use the [existing Android build steps](malevk.md#reproduce) with the
V5 checkout. The script outputs Malemony-v5.apk. On a Linux x86-64 host
with Vulkan headers and a software Vulkan driver supporting linear RGBA8
color attachments, run the following from the repository root.

```sh
g++ -std=c++17 -Iprotocol -Idrivers -shared -fPIC -fvisibility=hidden -Wl,-Bsymbolic -fno-exceptions -fno-rtti drivers/vulkan/malevk-guest.cc -o /tmp/guest5.so
g++ -std=c++17 -pthread -Iprotocol tests/malevk-texture.cc -lvulkan -ldl -o /tmp/check5
/tmp/check5 /tmp/guest5.so
```

The Linux test rejects invalid shader payloads, truncated uploads, oversize
allocations, stale handles and double maps. It replaces a checkerboard 20
times, alternates 64 and 128 pixel widths, draws twice per upload and
checks bright and dark pixel samples. For V4 source use commit 7dcfcdb.
