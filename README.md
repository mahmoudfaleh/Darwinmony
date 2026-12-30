# Malemony · Maleoon 920A display support

This branch is for identifying a compatible GPU path on a **physical MatePad 12 X**. It starts from [NarYuki’s Droidmony at d6d990b](https://github.com/NarYuki/Droidmony/blob/d6d990ba744983a564f307236603b6936e098500/README.md) and keeps its Android host and guest drivers. For the Apple silicon VM, use [MacOS](https://github.com/mahmoudfaleh/Darwinmony/tree/MacOS).

The MatePad owner reported passing all six [V7 checks](docs/malevk-v7.md), including shader layouts and composer release. The [Malemony launcher](docs/launcher.md) now selects the experimental guest driver on compatible Maleoon 920A tablets. A full HarmonyOS boot remains unverified.

## Get started

Run the offline tests from the repository root with `sh tests/matepad.sh`. With one authorized ADB target, run `sh tools/matepad-gpu.sh`. If the tablet lacks ADB, record the exact model and OS build from Settings and identify the available development interface first.

Read the [hardware notes](docs/matepad-12x.md) and [copy the engineering prompt](docs/matepad-gpu-handoff.md) before changing the backend. Upstream translations and build instructions describe the original Droidmony targets. This branch inherits [AGPL-3.0](LICENSE).
