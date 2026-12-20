# frame-layers

The sample for the app-facing underlay/overlay RHI hooks (ADR-146 landing 4, issue #1850). A window
app registers an **underlay** that records its own RHI commands before the UI pass and an **overlay**
that records after it, both on the window's device and into the frame target the UI paints into.

The underlay clears the frame target to an animated colour and copies a moving accent band under a
simple C++ UI: an opaque card and a translucent panel. The opaque card is a solid colour, so the
underlay is hidden beneath it; the translucent panel lets the underlay through. The overlay copies an
orange marker on top of everything. The frame graph orders the passes `underlay -> paint -> overlay`
through their write/write edges on the frame-target resource and derives the target transitions; the
hooks never touch the swapchain or the graph's resource states themselves.

![the frame-layers sample](../../tests/golden/gpu/frame_layers.png)

## Run

```sh
# Visible animated window (close it to exit).
frame_layers

# CI smoke: hidden window, five presented frames.
frame_layers --hidden --frames 5

# One frozen frame, written as a canonical-RGBA PNG (any Vulkan device with a surface).
frame_layers --capture shot.png

# The deterministic lavapipe golden: two frozen phases, the compositing assertions, and a compare
# with the committed baseline tests/golden/gpu/frame_layers.png.
frame_layers --golden

# Regenerate the baseline on lavapipe.
frame_layers --golden --update-goldens
```

`--font path.ttf` overrides the bundled test font. The `frame_layers_capture` CTest entry runs the
capture mode and skips when no window backend or presentation surface exists; `frame_layers_golden`
(in the GPU tests registry) runs only under lavapipe and skips on a hardware device or without a
surface.

## What it proves

- A registered hook whose `wants_frame` stays false neither requests a frame nor presents one, so a
  settled static window with the layer hooks registered still presents zero frames. In the windowed
  mode the same hook returns true each iteration, which requests the next full repaint and animates
  the underlay.
- The underlay owns the clear on a full frame (the UI pass loads instead of clearing it away), and a
  damage-only frame leaves the undamaged pixels untouched.
- The compositing order is observable: the underlay is visible where the UI paints nothing and
  through the translucent panel, but not under the opaque card; the overlay marker is on top.
- The capture asserts these as colour properties that do not depend on the swapchain's channel order
  (the readback is the swapchain format's, BGRA on most desktop surfaces), then compares the
  canonical frame with the committed lavapipe baseline under the repository's 1 LSB + 0.1% budget.

## Scope

The underlay/overlay hooks are the app-level RHI seam, recorded by the app as RHI commands; the raw
native-API escape (a hook handed a native command buffer) is deliberately not part of this landing
(see [the frame-graph design](../../docs/design/gpu/frame-graph.md) section 5.1). The real-GPU
Direct3D 12 acceptance is the Windows lane's; this sample and its golden run on lavapipe.
