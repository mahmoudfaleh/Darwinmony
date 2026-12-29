# Droidmony for this Mac

Open Droidmony from Applications. The Mac app manages multiple phone and desktop profiles and displays a connected Android device through a modified scrcpy 5.0.1 viewer. A supported Android 12+ device with Adreno or a compatible Mali GPU runs the graphical guest. The Mac does not boot a graphical HarmonyOS system independently.

1. Connect the Files drive. The app uses /Volumes/Files/Droidmony with Phone, Desktop and Software subfolders. The verified upstream Android installer is Software/droidmony-0.2.0.apk.
2. Connect Android by USB, enable USB debugging, approve the Mac, then select Android Device and Refresh. Install the Android app if needed.
3. Pick Phone or Desktop and click Play. In the Android app complete setup and choose the matching Pura 70 Pro+ or MateBook Pro container. Only one can run at once. The sidebar sets the firmware, viewer options and disk path. The Android app controls which container starts.
4. Download firmware inside Android or use the Mac Download button and then Send ZIP to Android. Choose the transferred file in Downloads on Android. Mac downloads resume from .part files and check the byte count. The Android container needs 13 GB or 22 GB plus any ZIP.
5. In the viewer use Command-F for full screen and tap left Option alone to release a captured mouse. Click the guest to recapture. Closing the viewer leaves the Android container running. Use Droidmony on Android to shut it down.

## Multiple machines

Use **+** or Command-N to create a named Phone or Desktop profile. Profiles are saved in separate UUID folders under Files/Droidmony/VMs. Select a profile and use Show in Finder to locate its files. Viewer preferences are saved separately on the Mac. Switch machines while another is running to view its controls or start another session.

Independent local QEMU sessions can run together if the Mac has enough free memory. Each image uses 4 GB of guest RAM. Simultaneous Android sessions require separate connected devices. Create and select the corresponding containers in Droidmony on each device. Creating a profile on the Mac does not install firmware.

## Local ARM64 runtime

Expand Local runtime and click Test Runtime. An Alpine ARM64 VM runs the upstream msh helper and BusyBox uname and id through msh. Both profiles test the same engine. Start Image expects a trusted raw ext4 filesystem named root.ext4 in the selected folder with an already prepared Droidmony 0.2.0 root at its top level. The VM uses temporary writes, no network and serial output only. It attempts second-stage init. Full HarmonyOS startup has not been verified. The firmware ZIP is not a disk image. Android display, GPU and device services have no local replacements yet.

## Build and tests

This build targets this Apple silicon Mac and its Homebrew libraries under /opt/homebrew. Keep adb, QEMU, SDL3, FFmpeg and libusb installed. Build with Xcode command line tools, Python 3, Git, scrcpy 5.0.1, Meson, pkg-config and Ninja. Run `bash macos/build.sh` and `bash macos/test.sh`. Output is in `build/Droidmony.app`. Create Phone, Desktop and Software folders under /Volumes/Files/Droidmony and copy build/mac/droidmony-0.2.0.apk into Software for Android installation. An optional absolute ext4 test disk path containing /bin/busybox can be passed to test.sh. The app is locally ad hoc signed.

Based on NarYuki/Droidmony 8fb052707bc87c4acaf887aaa4d82bd8f2724271 under AGPL-3.0. See LICENSE and THIRD_PARTY.md. The viewer patch targets Genymobile/scrcpy v5.0.1 under Apache-2.0. Alpine Linux v3.22 aarch64 linux-virt 6.12.123-r0 and busybox-static 1.37.0-r24 are GPL-2.0 components. Build inputs and checksums are in build.sh. No Huawei firmware is included.

## HarmonyOS checks

With Java 25 and KOTLIN_HOME pointing to the Kotlin 2.3.20 compiler distribution, run `bash macos/firmware-test.sh --online`. This compiles the upstream common and JVM code and runs the test suite, then calls TryKt to read the metadata from both Huawei packages. Omit --online to skip Huawei requests. Maven dependencies are downloaded on first use.

Verified with 53 passing upstream tests, both firmware headers recognized, five profile records restored from a temporary library, and two concurrent ARM64 smoke tests. No graphical guest boot or physical device input was verified.
