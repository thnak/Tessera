# GenUi sample

Model-written TSX rendered in process with no C++ compile ([ADR-122](../../decisions/ADR-122-generative-ui-sandbox.md),
issue [#1566](https://github.com/thnak/Tessera/issues/1566)). The sample compiles a small `tessera-ui` card in the
untrusted profile, mounts it under a scene node, prints its text, and presses its button to show
`onAction` reaching the host.

```sh
cmake --preset dev
cmake --build build/dev --target genui_sample
./build/dev/samples/genui/genui_sample
```

The app-facing API is [`include/tessera/genui/component.hpp`](../../include/tessera/genui/component.hpp);
the design and the limits are in [`docs/design/genui-spike.md`](../../docs/design/genui-spike.md)
section 10.4. A source that fails to parse leaves the previous tree; `last_error()` carries the
named `GENUI_*` reason.

Not in this slice: streaming with keyed reconcile, `GenUiHost` dormancy/caches, and sandbox
service brokerage. A host that needs a whole app (window, layout, input) mounts the component
exactly as `samples/genui/main.cpp` does, under its window root instead of a bare node.
