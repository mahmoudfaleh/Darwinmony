# Darwinmony for Apple silicon

The Mac app starts with an empty library. Connect the Files drive and open Darwinmony in Applications. Select **+** or **Command-N**, name your VM, choose Phone or Desktop, set memory and storage and click **Create**. Play starts a local QEMU window. No Android device is needed for this path.

- **Phone** uses the Pura 70 Pro+ 7.0.0.107 firmware at 720 × 1440.
- **Desktop** uses the MateBook Pro 7.0.0.105 firmware at 1600 × 1000.
- Select **Full Screen** to start in full screen. In the guest window press **Control-Option-G** to release the mouse and **Command-F** to toggle full screen. Use **Stop** in the library before ejecting Files. Stop requests a disk sync and powers off the VM. Save work first.
- Each machine has four virtual CPUs. The default allocation on this Mac is 6 GiB of memory and a 48 GiB disk. The disk grows with use. Allow memory for macOS and other VMs when running more than one.
- **Android Device** is an optional separate USB viewer. It requires an Android device supported by upstream Droidmony with USB debugging approved. Left Option releases its captured mouse.

## Storage

Keep the entire /Volumes/Files/Droidmony folder together. Images/Pura-107.qcow2 and Images/MateBook-105.qcow2 are shared base disks. Changing or moving these files can break every dependent VM. Each VMs/<UUID> folder holds machine.json and a writable System.qcow2 overlay. Back up both the base disks and the VM folders with the app closed. The app expects this drive name and the Homebrew tools on this Mac.

## How local startup works

QEMU runs an Alpine Linux ARM64 kernel through Apple's Hypervisor framework. Inside the VM, the upstream msh runtime starts the adjusted HarmonyOS userspace from a growing ext4 filesystem. The port connects the display protocol to virtio-gpu using shared buffers, software composition and Mesa Lavapipe. Graphics run on CPU. The VM has no network, audio device, or access to Mac files outside its virtual disk. This is experimental and does not boot Huawei's hardware kernel.

## Building

Use Xcode command line tools, Homebrew QEMU, e2fsprogs, Vulkan headers, glslang, Python 3, Zig 0.13, Git, scrcpy 5.0.1, adb, SDL3, FFmpeg, libusb, Meson, pkg-config and Ninja. The scripts assume Homebrew under /opt/homebrew. Run from the repository root.

```sh
bash macos/build.sh
bash macos/test.sh
bash macos/firmware-test.sh --online
```

The build creates a locally signed build/Darwinmony.app. Firmware tests use Java 25 and KOTLIN_HOME pointing to the Kotlin 2.3.20 compiler distribution. Omit --online to skip Huawei header checks. The Android viewer can install the verified build/mac/droidmony-0.2.0.apk if copied to Software on the drive.

## Preparing fresh base images

Only use firmware you are authorized to use. Huawei firmware is excluded from this repository. Mount a case-sensitive APFS staging volume at /Volumes/DroidmonyBuild with at least 65 GiB available. Allow another 35 GiB for the final disks on Files plus room for VM writes. Set DROIDMONY_STAGE and DROIDMONY_LIBRARY to override build locations. The installed app uses /Volumes/Files/Droidmony.

```sh
mkdir -p /Volumes/Files/Droidmony/Images
bash macos/prepare.sh phone
bash macos/prepare.sh desktop
```

Each command streams the official package, checks and extracts partitions with the upstream reader, adjusts the root filesystem and converts it to QCOW2. If extraction succeeded and only conversion failed, use bash macos/image.sh with the same profile. Existing bases are protected against replacement.

## Test procedure

Run the following with the app installed. Use a fresh output directory for a clean boot. Reusing it retains guest changes. Diagnostic logs and screen captures can contain private data. These test disks stay outside the app library.

```sh
python3 macos/boot-test.py phone --diagnostic --seconds 540 --output /Volumes/Files/Droidmony/Build/check-phone
python3 macos/boot-test.py desktop --diagnostic --seconds 540 --output /Volumes/Files/Droidmony/Build/check-desktop
```

Inspect serial.log and display.ppm. A working framebuffer or an init message alone does not establish that a user can interact with HarmonyOS.

## Credits

Based on NarYuki/Droidmony 8fb052707bc87c4acaf887aaa4d82bd8f2724271 under AGPL-3.0. See LICENSE and THIRD_PARTY.md. The viewer patch targets Genymobile/scrcpy v5.0.1 under Apache-2.0. Alpine Linux v3.22 aarch64 linux-virt 6.12.123-r0 and busybox-static 1.37.0-r24 are GPL-2.0 components. Build inputs and checksums appear in build.sh, alpine.sha256 and mesa.sha256.
