# Malemony on the Maleoon 920A
> The V3 tablet test passed. For the current build see [V4 forwarding](malevk.md).

The LRT-W09 running HarmonyOS 4.3 exposed API 31, Vulkan 1.3 and hvgr0.
The V2 tablet run passed Android buffer transfer, Vulkan import, sync file
export and shared RGBA8 readback at 1280 bytes per row. It did not test
a Vulkan timeline or the guest composer.

## Display service

The production composer tries KGSL and kbase first. When neither node
opens it requests a separate D_MALEMONY socket from the Android app.
The handler checks access to hvgr0 and loads libmalemony.so. It requires
the reported Maleoon 920A device, Vulkan 1.2 timeline semaphores and
exportable sync file fences. The Android service owns the device and
queue. No Huawei kernel commands or proprietary files are needed.

For each commit a queue submission waits on a timeline value. Android
exports a pending sync file via SCM_RIGHTS. The composer duplicates it for
layers, then hands the frame to the normal SurfaceControl path. D_DONE
advances the host timeline. The socket caps outstanding sequence distance
at 64. A missing fence fails the commit. Disconnect drains outstanding
work before destroying the device.

## Test without ADB

Install the signed Malemony display test over V2 with the same signing
key. Expect a magenta rectangle, a successful commit and 96 ordered
release fences. Copy the report and note if the rectangle appeared.
Uninstall the test to remove it. The app needs no firmware or permissions.

V3 uses the production allocator, composer, display handler and Vulkan
fence service. The test substitutes socket pairs for the runtime's named
sockets, runs both ends inside Android and obtains the allocated AHB
through a test-only lookup. It renders the clear with Android Vulkan.
This does not test guest process isolation, arbitrary guest Vulkan command
execution, blur, rotation, audio, setup or performance. The guest ICD
still cannot render on Maleoon. It needs a graphics command transport and
resource lifetime management before a guest boot is expected to work.

## Build and checks

Use Linux x86_64, SDK 31, Build Tools 35.0.0, JDK 21, zip and NDK r27c.
Set ANDROID_HOME to the SDK and NDK to the NDK directory. Optionally set
PROBE_KEY to an absolute path to a previous local test.p12 key.

```sh
export PATH="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin:$PATH"
sh native/build.sh
BT="$ANDROID_HOME/build-tools/35.0.0" ANDROID_JAR="$ANDROID_HOME/platforms/android-31/android.jar" NDK="$NDK" sh tools/matepad/build.sh
g++ -std=c++17 -pthread -Iprotocol -Idrivers tests/malemony.cc -o /tmp/test-malemony
/tmp/test-malemony
sh tests/matepad.sh
```

The Linux test substitutes eventfd for sync files and checks 300 sequences,
duplicate descriptors, stale replies and disconnect. For the prior V2 source
switch back to branch kirin/matepad-probe.
