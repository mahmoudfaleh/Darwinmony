# Malemony V4 — graphics command forwarding
> The current build is [Malemony V5](malevk-v5.md). These notes cover the V4 baseline.

V3 passed shared RGBA8 import and readback, visible composition and 96
ordered release fences on the MatePad 12 X (2025), Maleoon 920A. Its draw
ran locally. V4 moves recording and submission to a separate Android
service process. It does not boot a HarmonyOS guest.

## Tablet check

Install the signed V4 APK over V3, open Malemony and keep it visible.
Expect a cyan triangle on the left and a pink one on the right on navy.
Copy the report and check the colors visually. A layer attachment alone
cannot verify pixels. The test needs no permissions, firmware or ADB.
Uninstall the test to remove it. The package name is unchanged from V3.

The test passes three connected SOCK_SEQPACKET endpoints via Binder. The
guest service allocates an RGBA8 display target with the production display
protocol and passes its FD back over the graphics socket. The host finds
the pinned allocation by device and inode. No raw pointer, Vulkan handle,
shader code or hardware buffer reference travels in the command stream.
The Android host imports the full AHB, replays the command batch and waits
for the queue fence before replying. The guest then commits through the
composer and waits on the independent V3 release fence.

## Scope and limitations

The guest library exposes malevkOpen and malevkClose and an explicit
function table with Vulkan signatures. The single-target profile supports
one primary command buffer, one render pass with a clear, one built-in
triangle pipeline, integer viewport, scissor, 64-byte vertex push constants,
draw and synchronous submit. Unsupported arguments and malformed packets
fail validation. A connection owns one device, target and pipeline. Close
the connection before recycling the target. Callers must serialize work
and hold exclusive access until submission completes.

The guest build produces passthrough/libmalevk.so for explicit use. The
ordinary ICD stays unchanged. It still needs general object creation and
handle tables, guest memory mapping, native buffers, shader and pipeline
creation, descriptor sets, textures, barriers, queue synchronization and
loader integration. No guest rendering or performance claim follows from
the Android service test. The test uses Android sockets supplied by Binder
in place of the runtime's named socket and Android libc in place of musl.

## Reproduce

Linux with Vulkan development headers, loader and a Vulkan software driver
supporting linear RGBA8 color attachments for local readback:

```sh
g++ -std=c++17 -pthread -Iprotocol tests/malevk.cc -lvulkan -o /tmp/malevk
/tmp/malevk
```

The test replays 32 submissions, checks color and clipping samples, and
rejects malformed packets. The Android path uses optimal tiling and AHB.

Use SDK 31, Build Tools 35.0.0, JDK 21, zip and NDK r27c for the APK.
Set ANDROID_HOME and NDK to absolute paths. PROBE_KEY can point to the
original test.p12 to update a previous local install. The build prints its
output directory. The checked-in shader includes can be regenerated with
the NDK on Linux. Build the full guest drivers with the [project sysroot](building.md).

```sh
export NDK ANDROID_HOME
sh native/malevk/shaders.sh
BT="$ANDROID_HOME/build-tools/35.0.0" ANDROID_JAR="$ANDROID_HOME/platforms/android-31/android.jar" sh tools/matepad/build.sh
```
