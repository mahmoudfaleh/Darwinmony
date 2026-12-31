# Malemony V24 blank display investigation and V25 changes

## What happened on the MatePad

The guest finished booting. It sent Android layers, but the guest renderer repeatedly failed while preparing the graphics work. The trace contains no successful host render acknowledgement for the current render service. A submitted layer can contain blank pixels. The available data cannot establish what reached the physical panel.

The archive ending in 1800.zip passed integrity checks across 71 entries. This review separates the current run in `now/` from eight earlier runs, twelve older crash reports and a GPU trace spanning multiple runs. Ten older crash reports involve render_service and two involve multimodal input. The current runtime log shows one render_service start and no recorded SIGSEGV. The graphics probe passed GLES readback, Vulkan creation, the timeline and heap tests. Those tests use much simpler scenes than the HarmonyOS interface.

## Current run

Counts are matching lines in the captured portion of `now/hilog.log`. Repeated retries and several messages from one failure contribute to the totals. They should not be added together as independent faults.

| Evidence | Interpretation and V25 response |
|---|---|
| 8,284 graphics pipeline errors with result −11 | The V24 pipeline builder returned this result for vertex formats outside three 32-bit float vector formats. V25 forwards additional scalar, integer, normalized, packed and half-float formats, checks the host format and validates storage bounds. The old trace omitted the exact format, so coverage of the tablet's actual input remains unverified. |
| 19 graphics pipeline errors with result −8 | Several pipeline states still lie outside the bridge. V25 logs the format, location, stride, topology and dynamic state count on rejected pipelines. |
| 1,309 filter pipeline layout errors and 1,282 filter descriptor layout errors | The trace shows ten uniform bindings where V24 allowed eight buffer bindings. V25 allows 16, separates layout declarations from draw limits and extends programmable push constants from 64 to 128 bytes. The exact failed push range was not logged. |
| 1,290 sampler creation errors and main descriptor write failures | V24 accepted nearest sampling with clamped edges only. V25 stores and forwards linear or nearest filtering and repeat, mirror, edge or border addressing. The exact rejected sampler settings were not captured. |
| 1,282 shader module errors | The trace shows 21,692 and 23,376 byte modules. V24 capped modules at 16 KiB. V25 raises this to 32 KiB per stage and retains host SPIR-V validation. The original shader programs were not in the ZIP. |
| Four failed 215,296 byte transfer-destination allocations with flags 10 and four pixel read failures | The CPU-backed heap lacked the host-cached flag. V25 exposes cached, visible memory and corrects inconsistent range limits. These errors coincide with screen capture attempts. Successful allocation alone does not guarantee screen capture. |
| Seven explicit 144 Hz rejections and 168 period update failures | The guest reported a current rate of 120 Hz. V25 caps guest timing at 120 Hz and spaces the virtual pulses on faster panels. Some period failures also occurred at 120 Hz. |
| 1,301 missing top or bottom resources and 1,298 frosted-glass support warnings | Rounded-corner resources and optional effects may be unavailable or downstream of failed draws. There is no evidence that either alone explains a completely blank screen. |
| Repeated chipset VSync service lookup failures | The bridge supplies a separate display heartbeat. Guest rendering attempts continued. Vendor service emulation remains incomplete. |

The Android surface was attached at READY, later detached and reattached. The dropped-frame flag first appeared while detached. No layer rejection was recorded. The earlier boot loop and the initial image allocation failure are absent from this run.

The archive also contains denied system calls, unavailable security and motion services, unknown SELinux classes, connectivity warnings and several signal 9 exits. These deserve separate compatibility work. They do not establish the cause of the GPU errors. No security controls or VM data were changed.

## Remaining rendering gaps

- The trace requests a two-attachment pass with R8 as its first format. The current bridge still requires a single RGBA8 color target. Offscreen R8 rendering, multiple subpasses and separate depth or stencil targets remain incomplete.
- The 512-entry texture table can be allocated and updated. The draw transport still omits the table. Shaders that read it dynamically cannot render correctly through this path.
- Draws still use one interleaved vertex attribute and a limited set of blend modes, dynamic states and shader interfaces. The host checks SPIR-V and can reject otherwise valid firmware shaders outside that profile.
- Each program supports two inline image slots, 16 read-only buffer ranges and a shared 128 KiB payload. Oversized textures are reduced, which can soften text. V25 sends only the vertex and index prefix needed for the draw and reduces image dimensions when space runs short.
- Compute pipelines, several optional Vulkan entry points, shader writes to storage buffers, general multi-pass recording and full queue ownership transfers remain unsupported. An unavailable loader lookup by itself does not prove a function was needed.
- The GPU log is bounded. V25 records negative results from wrapped Vulkan device functions and keeps the latest 2,048 exported trace lines. It cannot reconstruct uncaptured shader programs or the pixels on a physical screen.

## Verification and next run

The local Vulkan suite passed with synthetic modules of the two recorded sizes, the ten-binding layout, cached readback allocation, half-float vertices from a large backing buffer, a linear sampler and rendered pixel checks. A separate test produced 120 guest pulses from 144 host callbacks. The Android release build, shared JVM tests and repository checks passed. The APK signature matches V24. The packaged screen, host renderer and guest driver binaries were compared with the build outputs.

Install V25 over V24 and keep the existing VM. If the screen stays blank, use **Save all logs** after boot. The most useful evidence is the current process's device failures, pipeline details and any host render acknowledgement alongside the display log. This build has not been tested on the physical MatePad.
