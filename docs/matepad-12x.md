# MatePad 12 X GPU investigation
> The current branch builds [Malemony display test V3](malemony.md). The probe instructions below describe earlier builds.

This branch starts from Droidmony d6d990b. It retains the upstream Android application and graphics drivers. There is no verified MatePad 12 X GPU backend yet.

Huawei lists [Kirin T90A](https://consumer.huawei.com/uk/tablets/matepad-12-x/specs/) and [Kirin T92B](https://consumer.huawei.com/nl/tablets/matepad-12-x-2025/specs/) for different editions. The [upstream Kirin 990 path](kirin990.md) targets Mali-G76 and a specific Job Manager kernel ABI. A Kirin brand name alone does not establish compatibility.

Run `sh tools/matepad-gpu.sh` from a host with one authorized ADB device. The script reads model, kernel, GLES renderer, graphics device node names and Vulkan library names. It does not install anything or choose a driver. Use `sh tests/matepad.sh` to exercise the classifier with offline samples.

Before enabling any driver, verify the renderer, device ABI, system version, native buffer sharing and fence behavior on the target tablet. Reuse the upstream compositor, runtime, input and firmware code. Keep vendor-specific changes in the GPU backend. Run the existing display and blur tests on the target before claiming hardware support.

## MatePad 12 X (2025), HarmonyOS 4.3, without ADB

Install the standalone arm64 **MatePad GPU Check** APK and open it. Tap
**Copy report** after the test finishes. Check the text before sharing.
No permissions, network uploads, root, firmware or changes to Droidmony are
needed. Uninstall the probe from Settings to remove it.

The probe accepts API 26+ to diagnose hosts below the main app's API 31
minimum. It lists app-visible device nodes (a sandbox can hide them), checks
GLES import of an Android hardware buffer, native fence export and polling,
then CPU readback. It checks the first Vulkan device separately with an
odd-width linear RGBA8 clear and a Vulkan fence. An unsupported linear
image does not rule out optimal tiling. Extension names do not prove dma-buf
import. These are Android tests only. The guest needs a compatible kernel
ABI, a musl Vulkan driver and a matching composer sync path. Neither a
Maleoon backend nor a Kirin 990 profile is enabled by this test.

Build on Linux x86_64 with JDK 21, zip, SDK platform 31, Build Tools 35.0.0
and NDK r27c. Use absolute paths. The script prints the output directory
and generates a fresh test key, so uninstall an earlier test build first.

```sh
BT="$ANDROID_HOME/build-tools/35.0.0" ANDROID_JAR="$ANDROID_HOME/platforms/android-31/android.jar" \
NDK="$ANDROID_HOME/ndk/27.2.12479018" sh tools/matepad/build.sh
sh tests/matepad.sh
c++ -std=c++17 tests/backend.cc -o /tmp/backend && /tmp/backend
```

The loader checks KGSL first and then Mali, returning incompatible-driver
when neither opens. This does not detect the kbase ABI. No guest installation
is required for the probe. To undo the source change, revert the probe commit.

### Version 2 — Maleoon 920A

The first on-device test reported Android API 31, arm64, Maleoon 920A,
Vulkan 1.3 and app access to hvgr0. EGL native fence and buffer readback
passed. For 257 pixels the EGL allocation used 320 RGBA pixels per row
(1280 bytes), while the independent linear Vulkan allocation used 1536
bytes. Neither pitch is a universal GPU constant.

The Android Vulkan driver advertised hardware buffer import and fence FD
support. It did not advertise dma-buf external memory, external memory FD
or DRM format modifiers. The guest ICD currently relies on those features.
Do not map hvgr0 to kbase.

Version 2 replaces the Android linear test with a same-process socket pair
test. It uses the display allocator's padded dimensions and usage flags,
imports the received Android hardware buffer into Vulkan, clears it, releases
ownership to the foreign queue family, exports a sync file and checks the
visible pixels through the original allocation. A returned FD of -1 means
already signaled and leaves actual FD polling untested. The desktop build
still runs the linear baseline. To update an existing test install, set
PROBE_KEY to the absolute path of its original test.p12 when building.

A pass would validate a host primitive only. The guest still needs a command
transport and resource tracking on Android. The existing display socket passes
a pixel FD, which is insufficient to reconstruct a full Android native handle.
Guest composition, blur, input, rotation, audio, reboot and performance have
not been verified on this model.
