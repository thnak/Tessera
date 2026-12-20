# click-demo

The interactive acceptance for the app-host lane: the generated `Demo` component
(`samples/compiler-demo/Demo.tsx` → IR → C++), styled by a real compiled stylesheet, laid out by
the engine, painted through the Batched2D Vulkan backend, driven by `tessera_app::AppHost`.

![before](../../docs/images/click-demo-before.png)
![after a click](../../docs/images/click-demo-after.png)
![after a click and typed text](../../docs/images/click-demo-typed.png)

The second image is the same scene after a real pointer click on the generated `Button`: the
generated handler increments `count`, the interpolated `Count: 1` text repaints and the conditional
`Positive` child attaches with a reflow. The click goes through `ui::InputRouter` (pointer
down/up → click synthesis), the same path the window's `InputPump` uses. The third image adds typed
text: the `TextInput` is focused by a pointer press, an `EditText` commit reaches the generated
`onChange`, `Name: Ada` becomes controlled state and the field paints `Ada` with caret decoration
(selection/preedit use the same `PaintData::decoration`).

## Run

```sh
# Offscreen capture (no window; any Vulkan device, including lavapipe in CI)
click_demo --capture before.png
click_demo --click --capture after.png
click_demo --click --type Ada --capture typed.png

# Visible window, real mouse input
click_demo --windowed

# CI smoke: hidden window, five presented frames
click_demo --windowed --hidden --frames 5
```

`--font path.ttf` overrides the bundled test font, `--width`/`--height` the client size. The
`click_demo_capture` CTest entry runs the capture mode and skips when no Vulkan device exists.

## What it proves

- `AppHost` runs the `docs/design/app-host.md` order (style → layout → sync → damage → paint) and
  the scene idles after settling (the windowed loop only wakes for input, resize or a forced smoke
  frame).
- The runner is the public `tessera_app_window` library: `WindowHost` owns the window, swapchain,
  renderer and font stack, and `capture_frame` renders one offscreen frame through the same path.
- A compiled stylesheet styles generated nodes by element type (`View`, `Text`, `Button`,
  `TextInput`), including radius/border/padding.
- The generated component's `setState` path repaints only the damaged region; the present loop
  still redraws the whole swapchain image because swapchain images are not preserved.

## Limitations (deliberate, current slices)

- Buttons have no label glyph: the compiler does not emit text content for `Button` yet, and the
  sample's stylesheet draws only the button box.
- The window's damage-clipped path is not used for presentation yet: a frame that happens is
  painted in full (the damage plan decides *whether* to paint), matching the batched2d POC.
- `:hover` and `:active` are styled and driven by `InputPump` → `InputRouter`; the cursor *shape*
  follows the hovered node's CSS `cursor` (the app maps it onto the HAL after input, on a change
  only). `TextInput` focus/typing works through the pump
  and the generated `TextInputRuntime` publishes caret/selection/preedit decoration; caret blinking
  is still the paint-default phase (a host-owned `CaretBlink` is the follow-up).
