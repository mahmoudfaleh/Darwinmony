# Malemony launcher for MatePad 12 X

This branch builds the existing Android launcher with the package ID
`moe.n4tsu.ash.malemony`. It installs separately from Droidmony and the V7
diagnostic and keeps its own downloads, containers and settings.

1. Open Malemony and look for **Maleoon 920A · Vulkan** on the hardware page.
   If it is missing, record that page before spending data on firmware.
2. Review battery and child process limits. If the tablet lacks a developer
   switch and ADB is unavailable, setup can continue with the limit in place.
   Android may stop guest processes during startup.
3. Create a phone or PC container. The launcher downloads the selected
   firmware separately. Start the container and keep the startup log if it
   stops or the screen stays blank. Remove personal information before sharing.

See [build 11](malevk-v11.md) for multi-pipeline rendering, sampled descriptors,
GLES window presentation and render_service crash diagnostics.

## What is tested

On the LRT-W09 running HarmonyOS 4.3, the V7 report confirmed guest process
separation, device creation before display allocation, sparse descriptor
bindings, split push constants, a release fence and layer attachment.
That test used an Android service. A firmware boot and ordinary HarmonyOS
applications still need testing. The [swapchain update](malevk-wsi.md) adds a standard
clear-and-present path to the same launcher. General application rendering
and GLES forwarding remain unfinished.

The launcher checks the graphics node and host Vulkan capabilities before
selecting the same libmalevk.so in the phone or PC ICD manifest. It preserves
the Mesa path for other devices. Build with the repository build.sh workflow.
Test selection with `:shared:jvmTest` and the command bridge with
`sh tests/malevk.sh` on a Vulkan test host.

The initial locally signed launcher APK uses the unchanged Mesa and HUKS
binaries from NarYuki/Droidmony v0.2.0. The upstream APK was checked against
its published SHA-256 digest
`677ff3cda274d7450d34e5cb1d8da7ee2bf8045ed8021f699888548af74fbdb3`.

See [V12 guest device startup](malevk-v12.md) for the device and queue check.

V13 adds the KHR memory requirements, dedicated allocation and batch binding
entry points for supported buffers and images. The first successful call to
each batch binding function per guest process is recorded in `malemony.log`.
Absence of a line can also mean the guest used the original Vulkan 1.0 calls.
The device still reports Vulkan 1.0. Sparse resources, device groups and
swapchain binding chains are unsupported. The existing V12 device check
continues to request only the two OHOS extensions so its result remains
comparable between builds.

## V14 renderer startup

On Pura 70 Pro+ 7.0.0.130 SP6 the V13 fault log showed a zero program
counter with caller `librender_service_base.z.so+47bd50` (file offset).
This is the return address of the native buffer properties call in
`NativeBufferUtils::MakeFromNativeWindowBuffer`. The renderer obtains this
callback after device creation. A successful empty queue check alone
does not cover its feature negotiation.

The startup helper now queries a chain of optional features and passes it
back when creating the device. V13 returned `VK_ERROR_FEATURE_NOT_PRESENT`
for this request in a loader test. V14 clears unsupported feature bits on
query, accepts disabled features and still rejects attempts to enable them.
It recognizes the firmware's private hint and the high device creation flag.
The bridge still reports Vulkan 1.0 and does not implement protected queues.

In **Logs → GPU driver** check for `OHOS Vulkan device creation returned 0`
and `Renderer lookups: native buffer properties found, queue2 found`.
Stage 12 means the features query was missing. Stage 13 means the native
buffer properties callback was missing. These checks cover dispatch, not
an actual guest boot or all native buffer formats. Run `sh tests/malevk.sh`
with the system Vulkan loader and development libraries on the library path.

## V15 renderer dispatch and synchronization

The V14 tablet report passed both lookups in the helper but still showed
a null call at the same native buffer site. In the matching firmware,
`RsVulkanInterface::SetupDeviceProcAddresses` checks 15 function pointers
before reporting success. With the extensions available in V14 the local
loader test resolved 13, missing `vkImportSemaphoreFdKHR` and
`vkGetSemaphoreFdKHR`. V15 resolves all 15 locally.

Look for `Renderer device functions 19/19` in the GPU driver log. Stage 14
identifies missing functions by name and stage 15 indicates a missing
queue2 lookup. This probe runs in its own process. A pass cannot establish
that the real renderer finished initializing. The runtime records whether
the first argument of a null call was zero. At the specific V14 call site
this argument is the Vulkan device. Driver traces now use the launcher's
guest directory `/dev/msh` and are exported as `malemony.log`.

The bridge supports temporary SYNC_FD imports on binary semaphores. Waiting
consumes the imported payload and restores the previous state. Export
transfers an imported descriptor or returns Vulkan's signaled value (-1)
for completed synchronous work. Opaque descriptors and timeline semaphores
are unsupported. Host tests simulate readiness using a pipe. Device sync
files still require testing on the tablet.

## V16 firmware-specific startup check

The V15 log for Pura 70 Pro+ 7.0.0.130 SP6 reported all 15 device
functions in the helper. The renderer itself reached the same null call
with a zero first argument (the device). Its base device extension list
includes nine names. V15's helper omitted maintenance1, maintenance2,
maintenance3 and sampler_ycbcr_conversion. Replaying the firmware list
against V15 returned VK_ERROR_EXTENSION_NOT_PRESENT before the renderer
could populate its device callbacks.

V16 uses the firmware's base list in its helper and the system loader
regression test. Check for `Renderer profile: Pura 70 SP6, 9 device extensions`
followed by device creation result 0 and 15/15 functions. This is a partial
compatibility implementation for the RGBA path. The driver reports the
descriptor layout and allocation limits it implements. Unused command
storage is released on free, so trimming retains allocated buffers.
YCbCr conversion stays disabled and enabling it explicitly fails. Full
Vulkan extension conformance and a successful tablet boot remain unverified.

## V17 guest heap and abort diagnostics

In the V16 tablet report the launcher probe passed and the latest boot
recorded four render_service exits with signal 6. No SIGSEGV was recorded
in that boot. The service still failed to reach launcher readiness. The
cause of SIGABRT is unknown.

The guest virtual device now has a unified coherent heap with a 256 MiB
budget, allocated on demand. Single allocations are capped at 128 MiB and
the device tracks up to 256 ordinary allocations. These limits describe
guest memory, not dedicated physical video RAM. Uniform and storage buffers
can be allocated and bound with 16-byte alignment. Descriptor and shader
support remains limited. The GPU check verifies an 8 MiB device-local
allocation with mapped writes. Stages 16 through 18 indicate a missing
memory type or entry point, an allocation failure or a mapping failure.

The runtime records up to 12 module offsets on the first observed guest
abort request in each renderer process. It passes the signal through.
Missing frame pointers or a signal sent by another process may prevent
a trace. Check the latest run in Logs → Runtime for
`render_service SIGABRT requested` and `render_service abort frame`.

## V18 DDGR timeline semaphores

The V17 boot recorded four identical aborts. In Pura 70 Pro+ 7.0.0.130 SP6
the saved return offset `libddgr.z.so+5cf568` follows the fatal branch
taken on a failed timeline semaphore creation. The request has initial
value zero. Replaying it on the V17 driver returned
`VK_ERROR_FEATURE_NOT_PRESENT`. The V18 loader test replays the creation,
checks a zero-timeout wait, signals value 1 from the CPU, submits a queue
wait for 1 and signal of 2, then verifies the final counter.

The guest driver implements core and KHR timeline entry points with
64-bit counters. Since submissions complete synchronously, the queue
publishes signals after successful host completion. A queue dependency
that remains unsatisfied for ten seconds returns device lost. This
does not provide asynchronous scheduling for waits that need a future
submission from the blocked thread. SYNC_FD import and export remain
limited to binary semaphores.

Look for `DDGR timeline creation returned 0` and
`DDGR timeline 0 -> 1 -> 2: passed (0)` in the GPU driver log.
Stages 19, 20 and 21 indicate a missing feature or creation entry point,
creation failure and a failed counter or synchronization check respectively.
A successful probe alone does not establish a full firmware boot.

### V19 boot progress and first frame

The lock screen can become ready before the launcher. Keep reading boot
events through the system completion message even after crash detection
has stopped. If the guest has booted but no layer has been submitted to
Android, show the first-frame wait and allow wake when the guest sleeps.

The host waits up to 30 intervals of 10 ms for a surface on the first
nonempty submission. Only a transaction with a bound layer counts as a
frame. This does not guarantee physical presentation on the panel.
In Save all logs, now/display.log records state changes. The surface flag
describes the current attachment. Received, dropped (missing surface)
and layerRejected record whether each event occurred during the run.

### V20 RGBA image allocation

A booted guest with an attached surface and no received frame can still
be failing in the guest renderer. Check hilog for NativeBufferUtils and
DDGR image errors. V20 accepts the combined RGBA8 usage mask 151 on
optimal color images and OHOS render targets. The native test exercises
the recorded 232 × 232 allocation and a separate imported buffer with
that mask. The 4096-pixel guest color storage limit is independent of
the 128-pixel inline texture upload limit. This does not implement input
attachment shaders or general offscreen framebuffers.

The guest trace records a few creation results per process. For example,
fmt37_use151 identifies the RGBA request and err11 indicates
VK_ERROR_FORMAT_NOT_SUPPORTED. The next field gives the first extension
structure type, or zero for an empty chain.

### V21 imported textures and frame reuse

READY confirms Android accepted a layer. It cannot confirm that the
guest rendered visible content. The V20 MatePad trace showed successful
1840 × 2800 target binding alongside failed usage-7 texture imports.

V21 maps linear OHOS RGBA/BGRA sources using the allocator row stride,
keeps their native reference through memory release and converts samples
to RGBA. The inline transport reduces each dimension above 128 to 128
with nearest-neighbor sampling. This can soften text and fine graphics.
R8 masks have single-byte storage and transfers. General offscreen
rendering, input attachment shaders and multi-attachment passes are
still unsupported.

The single-color pass supports LOAD, CLEAR and DONT_CARE. A synchronous
external target remains bound between release calls. Window swapchain
images still require acquisition. In malemony.log, host render completed
means a rendered batch was acknowledged, while render pass and
unsupported buffer entries describe requests for further diagnosis.

### V22 single-color input attachments

The V21 trace included DDGR passes with one RGBA8 attachment, one input
and one subpass. V22 can read color attachment zero from a fragment shader
at input index zero. Both references use GENERAL on Android. A by-region
dependency orders reads after earlier draws. The guest checks the bound
view against the active target, and the host checks SPIR-V declarations
against the packet before selecting the framebuffer view. A zero-by-zero
sample carries no pixels. This does not provide ordering between overlapping
primitives within one draw or support separate depth and stencil targets.

Format 24 buffers use the allocator's padded NV12 layout. Sampling converts
them to RGBA with limited-range BT.601 coefficients. Other color spaces may
look different. The bridge rejects undersized planes and excludes these
converted views from raw transfers and color output. Tests use the recorded
1260 × 2844 size and 1280-byte stride with synthetic pixels.

Run sh tests/malevk.sh with the Vulkan and SPIRV-Tools dependencies.
The feedback test checks that a second shader reads green and outputs yellow.

### V23 shader stage limits and buffer descriptors

V22 reported zero vertex output entries to DDGR. Its driver trace also
showed a seven-binding layout with the update-after-bind pool flag and a
vertex storage buffer at binding zero. The remaining binding types were
absent from that trace. V23 logs the first two large layouts and first
two rejected layouts, up to ten bindings each, without buffer contents.

The guest now reports 64 components for vertex output and fragment input
to match the 16 four-component locations in shader validation. A program
can forward up to eight single uniform or read-only storage buffer bindings
and two image bindings. Uniform ranges are limited to 16 KiB each and
storage ranges to 64 KiB. Geometry, textures and buffer data share the
128 KiB payload limit. The bridge captures descriptor updates made before
synchronous submission. It does not implement descriptor arrays, writes
from shaders or updates to submissions already in flight.

V23 changes the program packet version. Keep the guest and host libraries
together. The host checks resource types against SPIR-V, requires robust
buffer access for these packets and aligns buffer snapshots to 256 bytes.
The native test uses a synthetic seven-binding layout, updates two bindings
after recording and checks the rendered color. Variable descriptor counts,
oversized ranges and duplicate bindings are rejected in regression tests.

### V24 renderer restart loop

The V23 MatePad logs show repeated render_service SIGSEGVs in DDGR after
the main descriptor layout was rejected. Lock screen readiness may be
reported between crashes. Until init reports boot completion the launcher
now counts repeated renderer signal 11 exits even during that interval.
Two such crashes stop automatic retry and report the failed service.

The recorded layout uses storage bindings 0–3, uniform bindings 4–5 and a
512-entry combined image sampler array at binding 6. V24 stores one such
array per set, accounts for descriptor slots at allocation and bounds
writes and copies by the allocated length. Programs that do not access
the array can use the other bindings. Shaders that dynamically index
the texture table still require host renderer support. The native test
covers the logged layout, allocation limits, writes at 510 and 511,
copies, recycling, reset and a variable count. A passing layout test
does not establish that the firmware renderer completed a frame.

### Malemony V26 display fixes

The guest records up to 64 successive single-subpass render passes per
primary command buffer. Submission imports each target in order and waits
for the host reply before moving to the next pass. Transfers still have to
precede rendering. Partial clears preserve pixels outside the render area.
The guest clips oversized scissors to the framebuffer and the host clips
them to the active area, including empty intersections.

Shader declarations select the resources to upload. A shared layout can
now include unused sets and unwritten sampler slots. The host still
validates the SPIR-V and descriptor types. Sampling a descriptor array
remains unsupported and produces a specific runtime log message.

The native regression test submits two passes over separate sockets and
checks pixels inside and outside a partial clear after a LOAD pass.
It uses a mock OHOS window and software Vulkan. The hardware compositor
and the firmware boot still require a MatePad test.

### Malemony V27 — texture arrays and the V26 crash

The V26 archive ending in 1822 shows bootComplete=true and frameSeen=false.
The active runtime repeatedly reports a null call with the same return
address in libddgr.z.so. The crash handler reports file offsets. Mapping
0x1b2254 through the executable segment of the matching firmware leads to
the return address 0x1b3254 in CommandBuilderBase::CopyImage. The preceding
indirect call has the arguments of vkCmdCopyImage, including transfer
layouts 6 and 7. V26 had no dispatch entry for that command. This strongly
implicates the missing entry. A successful boot on hardware remains to be
verified.

V27 checks 16 device entry points and implements two-dimensional color
copies between CPU-accessible guest images with matching texel sizes.
Copies observe row pitch, subrectangle bounds and command order between
passes. Unsupported endpoints, including GPU-only display targets, cause
a recording error. The bridge also accepts transient color allocations
with usage 208, fractional or flipped viewports, scalar 32-bit shader
specialization values and independent RGB and alpha blend factors.

At instance creation the guest queries the host without allocating a
display image. Look for "host sampler capabilities" in malemony.log.
The four fields report descriptor capacity, dynamic indexing, nonuniform
indexing and runtime arrays. Each pipeline can use one combined 2D
sampler array with up to 512 slots within host limits. Written slots are
read at submission time. The host fills unused slots with a resident
texture to keep its descriptors valid. Applications must only index
populated slots. The transport still reduces texture resolution to fit
the packet budget. Multiple large textures can lose detail.

The native tests check actual pixels on software Vulkan for a late
descriptor write at slot 511, specialization and push constants, and
nonuniform sampling of slots 3 and 511 in one draw. They exercise a
low ordinary sampler limit using the host update-after-bind path.
The V26 trace also shows a rejected two-attachment pass starting with
R8 and graphics pipeline failures. Multiple color attachments and
offscreen R8 framebuffers remain outside this release's rendering path.

### Malemony V28 — offscreen framebuffers

V27 allocated local images but rejected every local framebuffer. V28 can
render a single guest-owned R8, RGBA8 or BGRA8 UNORM color attachment.
The image must match the framebuffer size, have one sample and use the
color attachment usage bit. The host checks the dimensions, format and
byte count before allocating GPU memory.

Each pass uses a separate socket and host Vulkan target. LOAD and partial
clear operations upload the old pixels first. After GPU completion the
guest receives the resulting image in packets of at most 32 KiB. This
synchronous round trip can be expensive on large targets. The existing
Android hardware buffer path still handles display layers.

The log distinguishes "offscreen render completed" from "host render
completed". Neither message alone proves a frame reached the panel.
The native regression tests render a mesh, clear a subrectangle and
reload the image in another pass for each supported format. They also
check that invalid formats, lengths and packet sizes are rejected.
The two-attachment R8 pass in the V26 log remains unsupported.

### Malemony V29 — boot and first frame

Compared with [Droidmony 0.3.0](https://github.com/NarYuki/Droidmony/tree/f6add32430e2a1e763bcce0fb020a689d27e2e74),
Malemony uses a separate Maleoon Vulkan bridge. Droidmony uses Turnip
or PanVK on supported Adreno and Mali hardware. Its Android display
handler acknowledges a frame when there is no surface. Malemony now
keeps references to the most recent completed layer list while detached,
replaces that list on the next frame and releases it after reattachment
or VM reset. This keeps buffers alive without blocking guest startup.
The guest clock also handles fractional refresh ratios and ignores stale
callbacks. Run `sh tests/surface-recovery.sh` on Linux for the timing,
buffer reference and mock SurfaceControl checks.

The boot monitor now checks the guest completion property when the
renderer starts even if no frame has arrived. A reply from a previous
boot is discarded. When the guest reports completion and successive
render_service processes fault before any frame, the launcher reports
the crashes and continues waiting for recovery. The existing full log
option also works during that wait. In display.log, pending means that
a detached surface has a retained layer list. Restored means that a
layer from that list was bound after reattachment.

The V26 archive ending in 1822 reaches DISPLAY when replayed through the
startup parser. Boot completed, the surface was attached and the host
received no layers. Earlier archives include runs with dropped layers.
These are different failure modes. Replaying old logs tests diagnosis
and cannot verify new firmware rendering.

The graphics startup check now includes vkCmdUpdateBuffer, vkCmdBlitImage
and vkCmdClearAttachments. Blits handle single-level guest-backed color
images with nearest or linear filtering. Clears support rectangular
regions of the active color attachment. The Vulkan suite checks command
ordering and pixel values.

### V30 guest graphics

The V29 archive ending in 1854 records completed guest boot with an
attached Android surface and no received frame. The current run rejected
descriptor pools, a 58-binding layout, multi-attribute pipelines, image
copies and framebuffers. These errors can prevent submission before the
composer receives anything.

V30 supports two single-sample guest-backed color images in one subpass
with independent clears and loads, either output order and one optional
input attachment. Supported formats are R8, RGBA8 and BGRA8 UNORM. A
framebuffer mixing a native window and an offscreen target, depth and
multisample resolves remain unsupported. Native RGBA transfers require a
linear CPU-mappable import and use the declared byte stride.

Layouts accept up to 64 bindings. Each program can forward 16 active
buffer blocks and 16 scalar image descriptors plus the existing image
table, subject to packet and GPU limits. Vertex input supports 16
attributes and 8 streams with a combined 64 KiB vertex upload. Passes
accept 512 operations. The native test covers a three-attribute indexed
draw with a separate instance stream, attachment readback and native
copies. Hardware presentation still requires a MatePad run.

### V31 mixed framebuffers and command submission

The V30 archive ending in 1904 reached guest boot completion without a
frame. It contains 2,123 framebuffer creation failures and 4,201 command
buffer end failures. The same number of image release and composer
failures follows. The log did not identify the exact rejected attachment
or command. Counts include retries.

V31 can combine a CPU-mappable imported RGBA display image and a local
attachment in either order. It copies only the framebuffer rows, with
DMA buffer CPU synchronization. Single native targets at full size still
use direct hardware buffer rendering. The guest accepts external queue
ownership transitions and can sample a native target. A full draw packet
or a ninth program starts a continuation that loads the previous output
and retains the render area. The new transport sends programs in 32 KiB
records, up to 4 MiB of payload plus shader code. Vertex and index data
each have a 1 MiB limit. Both sides must be updated together.

The native test exercises a padded 1840 by 2800 imported buffer with a
local R8 attachment, a matrix push constant, an array of varyings, 86
draws, continuation and an input attachment read. It verifies pixels and
a padding sentinel. This uses Linux Vulkan and a simulated native buffer.
On the tablet, check display.log for received and frameSeen, and check
malemony.log for rejected stages. No output is synthesized on rejection.

### V32 DDGR screen damage and framebuffer reuse

The V30 report ended with 4,201 command buffer failures and the same
number of release failures. The report did not capture the parameters
passed to vkCmdBeginRenderPass. Inspection of the local firmware's
DDGR CommandBuilderVk::BeginRenderPassInner shows a private structure
of type 0x7ffffff8 containing a count and pointer to VkRect2D entries.
DDGR attaches it when a region list is available.

Replaying that request on V31 reproduced VK_ERROR_FEATURE_NOT_PRESENT
at vkEndCommandBuffer. The shared context rejected a nonempty pNext at
begin and marked the recording invalid. V32 consumes this hint in the
guest, renders the declared render area and retains normal scissor,
clear and LOAD behavior. Unknown trailing structures still fail. The
native regression checks pixel values and a signaled release semaphore.
A separate test reproduced framebuffer rejection when reusing a sampled
R8 texture. Local optimal textures now have internal color and input
attachment backing. Imported and linear textures retain their restrictions.
These tests do not establish which calls ran on the tablet.

The launcher now checks an offscreen 232 by 232 pass through the guest
loader and renderer socket before init. The graphics log reports DDGR
damage pass and Vulkan pixel readback. Codes 30 through 36 distinguish
entry points, image creation, framebuffer setup, recording, command end,
submission and pixel readback. The check does not produce a display layer.
A successful result verifies offscreen rendering only. Check display.log
for a received layer and frameSeen from the real compositor.
