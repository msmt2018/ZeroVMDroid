# Guest Graphics Display Pipeline

## Objective

Render the actual Guest Android desktop and application frames in the corresponding Host VirtualMachineActivity, with bidirectional input. This is a core runtime subsystem, not a decorative SurfaceView integration.

## End-to-end output path

Guest application → Android UI toolkit/Skia → Guest EGL/GLES/Vulkan implementation → Guest graphic buffer → BufferQueue → SurfaceFlinger → Guest Composer/Gralloc integration → ZeroDroid graphics bridge → shared/transported buffer handle plus synchronization fence → Host buffer import/decoder → Host GPU renderer → Activity-owned Android Surface.

Guest SurfaceFlinger never calls Host Activity APIs. The bridge defines explicit messages for buffer allocation/import/release, format, dimensions, stride, usage, transform, color metadata, frame sequence and fence ownership. Buffer handles are scoped to a GraphicsSession and cannot be reused across sessions.

## Backend strategy

Research and qualify GLES command bridge, Vulkan bridge, shared-buffer transport and CPU renderer separately. A host EGL/Vulkan device is shared through a device/resource manager; each Guest has an independent logical GraphicsSession, display, buffer registry, fence registry, frame queue and context ownership. Do not assume every phone supports identical external-memory or fence extensions.

A GLES bridge is a candidate first accelerated path, not an already validated default. CPU rendering is a compatibility fallback with explicit performance limits. Vulkan is a later backend after protocol and synchronization proofs.

## Buffer and synchronization contract

Define producer/consumer ownership transitions, acquire/release fences, FD transfer/duplication/close rules, buffer lifetime, backpressure and error recovery. A frame cannot be consumed before acquire synchronization completes. A buffer cannot be recycled until the consumer release fence signals. Fence wait must be bounded/cancellable and must not block the UI thread.

Do not pass each frame as a Kotlin Bitmap through Compose state. Compose owns controls and state; a native renderer or validated Android surface component presents frames.

## Activity surface lifecycle

Surface creation attaches the Activity target to the existing GuestDisplaySession. Size/rotation changes update display configuration and coordinate transforms. Surface destruction detaches the target and releases only Activity-bound window resources. Activity recreation reattaches the same logical display session. It must not restart Guest Runtime or discard Guest desktop state.

## Input path

MotionEvent, KeyEvent and pointer input are converted into normalized Guest coordinates and device events. Preserve pointer IDs, down/move/up/cancel semantics, key scan/key codes, modifiers, wheel data, rotation and density. Route only to the matching VmInstanceId and Guest display. Reject stale session generations.

## Capture and diagnostics

Screenshot and recording consume the same frame stream through a separately budgeted capture path. Diagnostics record frame sequence, presentation timestamp, queue depth, dropped frames, buffer count, fence wait, copy count, GPU memory and end-to-end input latency.

## Logical source map

graphics/graphics-api: device/context/capabilities/frame/error contracts.
graphics/graphics-display: Guest display and resize/rotation lifecycle.
graphics/graphics-session: per-instance session registry and suspend/resume/isolation.
graphics/graphics-frame: producer/consumer queue, scheduler, pacing, backpressure and metrics.
graphics/graphics-transport: protocol, buffer handle transfer and lifecycle.
graphics/graphics-buffer: buffer registry, import/export and ownership.
graphics/graphics-sync: native fence, sync FD and frame/buffer synchronization.
graphics/graphics-guest: Guest EGL/GLES/Vulkan, Gralloc and Composer adapters.
graphics/graphics-host: Host device/context, buffer import and Surface renderer.
graphics/graphics-compositor: SurfaceFlinger/Composer bridge and composition.
graphics/graphics-capture: screenshot and recording.
graphics/graphics-diagnostics: capability and performance reports.

## Validation gates

1. Host surface renders a synthetic native frame.
2. Buffer transport and fence ownership pass tests without leaks.
3. Guest-side synthetic producer displays through Host renderer.
4. Surface destroy/recreate preserves logical display session.
5. Touch and keyboard round-trip to a virtual input endpoint.
6. A pinned GSI reaches SurfaceFlinger/Launcher and renders real application frames.
7. Multiple sessions remain isolated under rapid switching and pressure.

No claim of SurfaceFlinger integration, hardware acceleration or full graphics compatibility is made until these gates pass.
