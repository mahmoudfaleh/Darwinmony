# Malemony V6

Install the signed V6 test over V5 after saving the V5 result. Look for
a cyan checkerboard triangle on the left and a pink triangle with horizontal
stripes on the right. The status checks submission and presentation. Check
the pattern visually and copy the report. This APK runs the guest code in
an Android service. It does not start HarmonyOS. Uninstall to remove the
test. V5 source is available at 5e7771b.

## Shared implementation

The test and production builds compile drivers/vulkan/malevk-guest.cc.
They use the same dispatch, memory, shader, rendering, display and fence
code. Both host builds call native/malevk/build.sh, including the NDK
SPIRV-Tools validator. The APK uses Binder to hand the connected sockets
to the service and links the guest side against Android libc. The musl
library uses the runtime socket path when no endpoint is supplied.

V6 replaces exact shader matching with SPIRV-Tools validation for Vulkan
1.1 and checks of the supported stage interface. Each module can contain
up to 4096 words. Use one main entry point, Shader capability, a vertex
stage with three vec4 positions and a vec4 tint in 64 push-constant bytes,
vec4 and vec2 outputs at locations 0 and 1, and a fragment stage with a
vec4 color output. One or two float sampler2D resources use set 0 and
consecutive bindings starting at 0. Compute, storage resources, other layouts
and arbitrary pipeline state remain unsupported. The host still creates
the pipeline and descriptors.

vkCreateImage, vkGetImageMemoryRequirements, vkBindImageMemory,
vkGetImageSubresourceLayout and vkDestroyImage support up to 16 linear
RGBA8 staging images per session. Bind offsets are 64-byte aligned and
ranges cannot overlap. The existing guest map and allocation limits apply.
malevkUploadImages snapshots one or two equal-sized images up to 128 × 128.
The host uses separate optimal images and descriptors. The original
single-texture upload still works. This is not general device memory sharing.

## Discovery

The guest build places malevk_icd.json beside libmalevk.so. It is opt-in.
No system driver configuration is modified. The test uses ICD interface
negotiation and standard instance, physical device and device entry points
with a private malevkAttach step after instance creation. Only a connected
target exposes the virtual device. An ordinary Vulkan loader can find the
manifest and create an instance but cannot provide the target yet. With
only this manifest selected the Linux loader returned
VK_ERROR_INITIALIZATION_FAILED on physical-device enumeration, with zero
devices. Do not replace the main guest ICD. General WSI, instance-level
target provisioning and full Vulkan device dispatch are still needed.

## Reproduction

Use the [V4 Android setup](malevk.md#reproduce), NDK r27c with bundled
shaderc sources, make and Python 3. The first build compiles SPIRV-Tools.
The APK output is Malemony-v6.apk. For the musl build follow
[the guest driver build instructions](building.md).

On Linux with Vulkan headers, libvulkan, a software Vulkan driver supporting
linear RGBA8 color attachments and the SPIRV-Tools development files:

```sh
sh tests/malevk.sh
```
