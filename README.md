<img src="macos/Darwinmony.svg" width="88" alt="Darwinmony"/>

# Darwinmony for Apple silicon

Darwinmony ports [NarYuki’s Droidmony](https://github.com/NarYuki/Droidmony) to macOS. Run HarmonyOS Phone or Desktop locally with QEMU and Apple’s Hypervisor framework. No Android device is required. The optional USB viewer is separate.

[Build and prepare disks](macos/README.md) · [Development handoff](macos/HANDOFF.md) · [MatePad 12 X branch](https://github.com/mahmoudfaleh/Darwinmony/tree/kirin/matepad-12x)

## Native runtime experiment

The [Darwin runtime](macos/native/README.md) runs a trusted ARM64 Linux ELF test program directly on Apple silicon. It submitted a Vulkan compute shader to an M4 through MoltenVK and verified a 1080p buffer. Launching HarmonyOS still requires the VM backend.

## Start a VM

1. Follow the [Mac guide](macos/README.md) to install dependencies and prepare your own authorized firmware. Firmware and user data are excluded.
2. Mount the Files drive. Open Darwinmony and select a VM or press Command-N to create one.
3. Choose a display preset and Sound before pressing Play. Wait for the startup messages. Click or drag to touch Phone. Click Desktop to capture its mouse and press Control-Option-G to release it. Use Stop before disconnecting storage.

| Profile | Performance | Standard | Tablet | 1080p |
|---|---|---|---|---|
| Phone | 384 × 768 | 720 × 1440 | 800 × 1280 | 1080 × 1920 |
| Desktop | 896 × 560 | 1600 × 1000 | 1280 × 800 | 1920 × 1080 |

## What works today

Local setup reached the Phone home screen and Desktop app grid on Apple M4. Touch input opened Settings on Phone. The VM uses Droidmony’s setup profile and virtual Wi-Fi with shared internet. Completing the entire wizard, Huawei cloud services and compatibility with individual apps remain unverified. Tablet changes guest dimensions and density. Apps decide how to adapt.

The Mac reconstructs changed display blocks with Vulkan through MoltenVK and composites layers with Metal. Guest Vulkan still runs on the CPU through Lavapipe. Presentation follows the window’s monitor up to 120 Hz. Actual guest FPS can be much lower. Both VM audio drivers sent 48 kHz stereo PCM to the Mac playback engine. Speaker output and playback in individual apps still need listening tests.

## Source and license

This experimental port merges [Droidmony d6d990b](https://github.com/NarYuki/Droidmony/blob/d6d990ba744983a564f307236603b6936e098500/README.md) and reuses its runtime, drivers, shaders and firmware tooling. The original Android project documentation remains available at that revision. See [AGPL-3.0](LICENSE) and [third-party notices](THIRD_PARTY.md). Provided without warranty.
