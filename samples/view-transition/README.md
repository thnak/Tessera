# view-transition

A one-screen app that uses `startViewTransition` from TSX (ADR-151). Clicking the button switches
the theme through a circle-reveal view transition that grows from the pointer.

```text
view_transition_demo --windowed          interactive window
view_transition_demo --auto OUT_DIR      hidden window, scripted click, writes before/mid/after PNGs
                                         and exits 1 unless the transition really composed
```

`ThemeSwitch.tsx` is compiled by `tessera_codegen_cli` at build time; `main.cpp` only hosts the
component in a `WindowHost`.
