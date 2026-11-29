# Settings starter on library components, Spacer/Stack host fix, gallery_web settings check

- `samples/settings` now uses Card, Stack, Heading, Divider and Spacer (the s-card, s-section, s-rule, s-spacer classes are gone; Text stays the intrinsic by decision). Gallery CMake builds Spacer. Settings goldens re-generated on lavapipe.
- Root cause for the Spacer limitation (#1083): the component host box sizes to its content. `layout.css` now has author type selectors `Spacer` and `Stack` with `display: contents` (precedent: `SafeArea` in safe-area.css), so Spacer pushes siblings and a Stack stretches across its parent. Side effects: foundations goldens (align=center row now centers across the full width) and `tests/golden/new_project/settings.png` (Save now sits at the right edge, dividers full width) re-generated on lavapipe; `library_controls_style` checks the new selectors.
- #1062: the `tessera new --template settings` template and its CI capture lane were already on main; verified the scaffold builds and captures natively on lavapipe.
- #1065: `gallery_web` built with the wasm-webgpu preset (emsdk 7.0.0) and `?page=settings` passes run_web_app.mjs (first frame, Tab, hover, idle, zero rAF) in Chromium with software WebGPU.
- Follow-up: #1167 ProgressBar fluid width.

Verification: Linux (GCC 15, lavapipe) ctest -R "gallery|library_controls" 83/83; new_project_capture.py ran and its golden was updated; gates.py --quiet 15/15; clang-format 22.1.3.

Closes #1062
Closes #1065
Refs #1063 #1083

🤖 Generated with [Claude Code](https://claude.com/claude-code)
