# MatePad 12 X GPU handoff

Copy the following prompt into the next engineering session.

> Work in https://github.com/mahmoudfaleh/Darwinmony on branch `kirin/matepad-12x`. Port the existing Droidmony GPU path for my exact MatePad 12 X. Keep the runtime, compositor, gralloc, input, audio and setup code intact wherever compatible. Start with docs/matepad-12x.md and docs/kirin990.md. Compare with NarYuki/Droidmony d6d990b and review newer upstream fixes before implementing anything.
>
> Run sh tests/matepad.sh. Identify the model, OS build, available development interface and whether the upstream Android host is supported. If authorized ADB is available, run sh tools/matepad-gpu.sh. Otherwise use documented device tools or request the missing information. Keep identifiers and firmware private. Do not assume the T90A and T92B share a driver or that a Kirin 990 build works. If no device is available, report the exact missing evidence.
>
> Verify the GPU renderer, Vulkan physical device, extensions, kernel interface, buffer import, pixel formats, stride and synchronization fences. Trace the existing drivers/vulkan and composer paths. Add a capability-gated backend only where needed. Preserve existing targets and provide a clean fallback for unsupported hardware. Document the build host, dependencies, exact build and rollback commands.
>
> On the actual tablet, verify a Vulkan clear and readback, layered composition, blur, rotation, input, audio and setup persistence after reboot. Test native size and 1080p, then time a repeatable 30-second scrolling workload. Report guest frame times, missed frames, display refresh, power and temperature if available. Distinguish guest GPU rendering from host composition and interpolation. Supply the commit, sanitized logs and captures. Mark each test passed, failed or untested. Do not claim acceleration without device evidence.
