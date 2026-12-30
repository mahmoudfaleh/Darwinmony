# Darwinmony for Apple silicon

A new installation starts with an empty library. Connect the Files drive and open Darwinmony in Applications. Select **+** or **Command-N**, name your VM, choose Phone or Desktop, set memory and storage and click **Create**. Play starts a local VM in a Metal window. No Android device is needed for this path.

- **Phone** uses the Pura 70 Pro+ 7.0.0.107 firmware at 384 × 768 in Performance mode or 720 × 1440 in Standard mode.
- **Desktop** uses the MateBook Pro 7.0.0.105 firmware at 896 × 560 in Performance mode or 1600 × 1000 in Standard mode.
- Select **Full Screen** to start in full screen. In the guest window press **Control-Option-G** to release the mouse and **Control-Command-F** to toggle full screen. Press **F12** (or **Fn-F12**) in the Metal window to send the guest power key. Click inside Desktop to capture the mouse. Click or drag on Phone to send touch input. Use **Stop** in the library before ejecting Files. Stop requests a disk sync and powers off the VM. Save work first.
- Each machine uses up to six virtual CPUs, leaving at least two logical CPUs for macOS on this Mac. The default allocation on this Mac is 6 GiB of memory and a 48 GiB disk. The disk grows with use. Allow memory for macOS and other VMs when running more than one.
- **Android Device** is an optional separate USB viewer. It requires an Android device supported by upstream Droidmony with USB debugging approved. Left Option releases its captured mouse.

## Storage

Keep the entire /Volumes/Files/Droidmony folder together. Images/Pura-107.qcow2 and Images/MateBook-105.qcow2 are shared base disks. Changing or moving these files can break every dependent VM. Each VMs/<UUID> folder holds machine.json and a writable System.qcow2 overlay. For VMs provisioned from a local test snapshot, the backing chain also includes disks under Build. Keep these files together. To inspect dependencies with the VM stopped, use `qemu-img info --backing-chain` on its System.qcow2. Back up the entire chain and VM folders with the app closed. The app expects this drive name and the Homebrew tools on this Mac.

## Native runtime

The app includes a [native ARM64 ELF runner and Vulkan test](native/README.md). These run independently of the library. The launcher's Phone and Desktop profiles use the Linux compatibility environment below.

## How local startup works

QEMU runs an Alpine Linux ARM64 kernel through Apple's Hypervisor framework. Inside the VM, the upstream msh runtime starts the adjusted HarmonyOS userspace from a growing ext4 filesystem. The VM uses the Skia backend. During primary account creation the VM temporarily excludes Foundation from the guest freeze watchdog to allow the first bundle scan to finish. It removes the exception after the guest reports completion. Mesa Lavapipe executes guest Vulkan commands on CPU. A private virtio serial connection transfers layers to the Mac. The guest sends changed 1 KiB blocks for the first full-screen RGBA plane. On the Mac, a fixed Vulkan compute shader running through MoltenVK reconstructs the plane in GPU memory. The viewer copies a completed snapshot to a shared Metal surface. If the Vulkan module is unavailable at startup, the receiver reconstructs blocks on the CPU. Additional compatible RGBA layers stream directly into shared Metal buffers. This path does not forward general guest Vulkan commands. A Metal shader on the Mac GPU handles scaling, clipping, rotation, blending and presentation. The Metal window tracks monitor changes and sends the display rate to the guest bridge, capped at 120 Hz. On Desktop the accelerated display temporarily selects the fixed 120 Hz strategy. Phone retains the adaptive 60–120 Hz mode after a forced high-refresh test ended in repeated SceneBoard exits. For Phone boots with a primary account, init temporarily filters SceneBoard freeze reports for up to four minutes during boot. A configured Phone gets another 90 seconds after boot completion to finish loading widgets before the filter clears. Metal reuses completed textures and keeps the newest pending frame while AppKit is busy. Actual frame rates depend on the guest, transport and connected display. Run one VM at a time for the best performance on a 16 GiB Mac. If Metal is unavailable the app can fall back to the QEMU Cocoa framebuffer at 60 Hz with Control-Option-G and Command-F shortcuts. The local VM uses a virtual Wi-Fi network called **Darwinmony**. It shares the Mac's connection through QEMU user networking, with no inbound port forwarding. If it does not join automatically, select Darwinmony in the guest's Wi-Fi settings. No password is required. It does not scan nearby networks or access Mac Wi-Fi credentials. Enable Sound before boot for guest PCM playback through AVAudioEngine. Microphone capture and shared Mac folders are unavailable. This is experimental and does not boot Huawei's hardware kernel.

## Setup and activation

The build extracts the virtual guest wizard profile directly from Main.cable() in Droidmony. The VM mounts that profile on each boot, including on images missing the setup directory. It omits device activation-lock and recovery-key pages. For a VM with an existing primary account and settings tables, the app requests local setup on boot. Before starting the settings service, init sets device_provisioned and user_setup_complete for user 100 in the primary and backup databases. It does not sign into Huawei, accept agreements, remove a passcode or change device credentials. A fresh disk may require a second boot after account creation. To keep the original first-run flow for a new disk, run `defaults write local.mahmoud.Darwinmony UseFirmwareWizard -bool true` while the app is closed. This stops future setup flag changes. On an English-language Mac, the first transition out of unfinished Phone setup requests English when the guest has no preferred language list. Completed setups retain their locale. On Phone, local setup also disables the startup wizard package for user 100 after the primary settings transaction succeeds. If HarmonyOS restores an old setup task during that transition, the VM requests termination of that task once after the launcher reports ready. Switching to the firmware flow restores that package if Darwinmony disabled it. Some localized labels may retain the guest's earlier language. The two setup flags stay in the VM. Work on a disposable overlay to preserve an exact first-run state. Use `defaults delete local.mahmoud.Darwinmony UseFirmwareWizard` to return to the app default. The diagnostic command needs `--local-setup` to opt in. Add `--local-english` to simulate an English Mac. Primary account creation and finishing the wizard are separate milestones. Check the serial log for `Droidmony guest setup profile mounted` and `All boot events are fired`. A returning welcome page can indicate unfinished setup even when the local account already exists. On a dark lock screen use F12 to wake the display. Drag up on Phone or press Return on Desktop.

## Display performance

Performance mode is on by default for local Metal sessions. Phone renders at 384 × 768 and Desktop at 896 × 560. Metal scales to the window. The reduced internal resolution can soften text. Choose Standard for 720 × 1440 or 1600 × 1000. Tablet requests 800 × 1280 or 1280 × 800 at 160 dpi. The 1080p option requests 1080 × 1920 at 480 dpi or 1920 × 1080 at 192 dpi. Guest apps control their own layouts. The startup screen follows serial milestones until a picture arrives. The fallback framebuffer stays at full resolution.

Smooth motion is optional and off by default. It buffers 25 ms of guest updates and estimates intermediate images on the GPU for compatible single-layer frames. It can introduce interpolation artifacts. It skips interpolation across stalls and layout changes. The window counter counts changing guest updates received by the view, excluding interpolated images. Actual presentation is limited by the monitor.

## Building

Use Xcode command line tools, Homebrew QEMU, e2fsprogs, Vulkan headers, MoltenVK (Homebrew molten-vk or set MOLTENVK_ROOT to its installation prefix), glslang, Python 3, Zig 0.13, Git, scrcpy 5.0.1, adb, SDL3, FFmpeg, libusb, Meson, pkg-config and Ninja. The scripts assume Homebrew under /opt/homebrew. Run from the repository root.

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
DARWINMONY_RESTORE="$PWD/build/Darwinmony.app/Contents/Frameworks/Restore.dylib" python3 macos/boot-test.py phone --diagnostic --seconds 540 --output /Volumes/Files/Droidmony/Build/check-phone
python3 macos/boot-test.py desktop --diagnostic --seconds 540 --output /Volumes/Files/Droidmony/Build/check-desktop
```

The commands above use the framebuffer fallback. To check the same Metal composition path as the app, build the capture utility and run against a fresh test folder.

```sh
swiftc -O -parse-as-library macos/MetalScreen.swift macos/MetalProbe.swift -o build/MetalProbe
DARWINMONY_RESTORE="$PWD/build/Darwinmony.app/Contents/Frameworks/Restore.dylib" python3 macos/boot-test.py phone --diagnostic --seconds 1800 --metal-probe build/MetalProbe --output /Volumes/Files/Droidmony/Build/phone-metal
```

Select one of `--performance`, `--tablet` or `--1080p` for a preset. Omit all three for Standard. The Metal probe accepts `--hz 100` through boot-test.py for a simulated panel rate. The probe reports distinct guest updates separately from total submissions, without interpolation. Add `--wifi` to boot-test.py to enable shared networking. Without the flag, diagnostic boots stay offline. Inspect serial.log and either metal.png or display.ppm. The Metal probe samples frames offscreen. It reports completed frames over intervals of at least two seconds. Idle periods remain in these intervals. The counters do not measure physical display refresh. A working framebuffer or an init message alone does not establish that a user can interact with HarmonyOS.

## Verification on Apple M4

The upstream suite passed 65 tests. Both recovery shells ran locally. Guest ARM64 smoke tests verified both framebuffer resolutions and a separate Vulkan probe produced a red test frame. Metal readback tests verify channel order, padded rows, rotation, cropping and overlay composition. A transport test sent 60 synthetic frames at each size and returned an input event. In isolated tests, both editions retained their primary accounts on reboot. Desktop opened the app grid. Phone opened the home screen and Settings using the local setup option. Phone touch and Desktop mouse clicks opened language selection. The Phone welcome background rendered without colored stripes after matching NV12 row pitch to the linear Vulkan image. Removing the physical camera cutout from the virtual Phone panel restored the full status bar in setup. Both resolutions passed Vulkan reconstruction and Metal readback tests on an Apple M4. Both guests reported connected Wi-Fi, acquired a wlan0 address and downloaded an HTTP test page through the shared network. Cold starts can take several minutes on a hard drive, especially on first boot. If setup restarts, wait for it to reload. Compatibility with other applications and sustained 120 FPS remain unverified.

## Credits

Based on NarYuki/Droidmony d6d990ba744983a564f307236603b6936e098500 under AGPL-3.0. See LICENSE and THIRD_PARTY.md. The viewer patch targets Genymobile/scrcpy v5.0.1 under Apache-2.0. Alpine Linux v3.22 aarch64 linux-virt 6.12.123-r0 and busybox-static 1.37.0-r24 are GPL-2.0 components. Build inputs and checksums appear in build.sh, alpine.sha256 and mesa.sha256.
