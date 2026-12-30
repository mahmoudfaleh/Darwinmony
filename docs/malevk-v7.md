# Malemony V7 — display-independent device discovery

Install the signed V7 test directly over V6. There is no V5 prerequisite.
Expect a cyan checkerboard triangle on the left and pink **vertical** stripes
on the right. Save the copied report and note whether both patterns are
visible. The report checks presentation callbacks, not final screen pixels.
Uninstall to remove the test. The V6 source is at 985259b.

## Device lifecycle

The opt-in ICD manifest points at libmalevk.so. The system Vulkan loader
can create an instance, enumerate one Malemony virtual device, query its
properties and create a device and queue with no display connection. This
works even on a test host without a Maleoon GPU. Enumeration identifies
the virtual bridge, so it cannot confirm GPU access or presentation.

The Linux integration test uses the system Vulkan loader directly. The
Android test loads the same ICD through its exported interface in the
guest service. It creates the device before the first display allocation.
The previous malevkAttach hook is gone. Presentation still uses the private
malevkOutput device command for the screen FD and graphics connection.
The standalone test leaves
the default ICD unchanged. The [launcher](launcher.md) selects it per container. Standard surface and swapchain support, general resource
creation and a HarmonyOS guest boot are still outstanding.

## Shader interface

The host validates SPIR-V and reflects set and binding numbers. It builds
real descriptor set layouts, including empty sets between populated ones.
One or two combined float sampler2D resources can use sets 0–3 and
bindings 0–1023. Images are supplied in ascending (set, binding) order.
Both stages can share a binding. Duplicate declarations within a stage
are rejected. Shader stage inputs and outputs can use locations 0–15
with matching 32-bit scalar or vector types. The fragment stage writes
one vec4 color at location 0. One shared 64-byte push constant block
accepts aligned partial writes and scalar, vector and fixed-array members
with explicit offsets. The wire protocol still restricts words to finite
float encodings of magnitude at most 16.

The V7 shader pair exercises sets 1 and 3, bindings 7 and 17, location 5,
and separate position and tint writes. The implementation still requires
a main entry point, a triangle pipeline and one or two textures. Unsupported
examples include storage buffers, descriptor arrays, arbitrary vertex
buffers, matrices in push constants and compute shaders.

## Build and verify

Follow the [V6 build prerequisites](malevk-v6.md#reproduction). The V7
APK and production build share the host build script and guest sources.
The APK guest uses Android libc. The runtime build targets ARM64 musl.

```sh
sh tests/malevk.sh
BT="$ANDROID_HOME/build-tools/35.0.0" ANDROID_JAR="$ANDROID_HOME/platforms/android-31/android.jar" NDK="$NDK" sh tools/matepad/build.sh
```

The Linux test selects only the temporary Malemony manifest for discovery.
The pixel tests use a Vulkan software driver with linear RGBA8 attachment
support. The test covers device recreation, mapped memory, image binding,
legacy scenes, sparse layouts and invalid module combinations.
