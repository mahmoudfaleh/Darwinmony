# Darwinmony · MatePad 12 X GPU research

This branch is for identifying a compatible GPU path on a **physical MatePad 12 X**. It starts from [NarYuki’s Droidmony at d6d990b](https://github.com/NarYuki/Droidmony/blob/d6d990ba744983a564f307236603b6936e098500/README.md) and keeps its Android host and guest drivers. For the Apple silicon VM, use [MacOS](https://github.com/mahmoudfaleh/Darwinmony/tree/MacOS).

**Hardware support is unverified.** The new tool inventories a device and classifies saved reports. It does not install a driver. The existing Kirin 990 backend targets a specific Mali-G76 stack. Do not select it by brand name.

## Get started

Run the offline tests from the repository root with `sh tests/matepad.sh`. With one authorized ADB target, run `sh tools/matepad-gpu.sh`. If the tablet lacks ADB, record the exact model and OS build from Settings and identify the available development interface first.

Read the [hardware notes](docs/matepad-12x.md) and [copy the engineering prompt](docs/matepad-gpu-handoff.md) before changing the backend. Upstream translations and build instructions describe the original Droidmony targets. This branch inherits [AGPL-3.0](LICENSE).
