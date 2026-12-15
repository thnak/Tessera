# Animation runtime

Status: implemented B2 runtime slice. This document is a folder (#1794): the former single file
`animation-runtime.md` reached the 600-line hard limit. This index keeps sections 1 and 2; the other
sections moved verbatim into the parts below, keeping their heading numbers, so
"animation-runtime section N" still names the same heading. Normative behavior lives in
[`animation-v1.md`](../../specs/animation-v1.md); this document explains how the C++ runtime is
assembled, how the pieces interact, and which ordering guarantees callers can rely on.

## 1. Scope

The runtime covers declarative animation that is sampled by the fixed-step loop:

- CSS transitions and `@keyframes` animations, parsed by the style/animation modules.
- Numeric transitions and animated values that use the same `AnimationRuntime`.
- Springs through `SpringRuntime`.
- Per-target style overlays and dirty-domain reporting.
- Wake integration with `RuntimeLoop`.
- Reduced-motion policy.

It does not read wall-clock time. Every advance is an explicit `tick(dt)` with a finite,
non-negative `dt`.

## 2. Module map

| File | Responsibility |
|---|---|
| `ui/animation/keyframes.hpp` | Sample a `KeyframeBlock` at a given elapsed time, including direction, iterations, delay, and fill. |
| `ui/animation/easing.hpp` | Linear, preset, cubic-bezier, and steps evaluation. |
| `ui/animation/runtime.hpp` | Active entries, retained fills, pause/resume/stop/restart, completion callbacks, samples, wake state, dirty domains, reduced-motion timing. |
| `ui/animation/scroll_timeline.hpp` | Scene-free scroll source: axis metrics in, clamped progress and a change epoch out (section 18). |
| `ui/animation/animation_start.hpp` | Resolve keyframes by name and start parsed `AnimationSpec` values. |
| `ui/animation/animation_style.hpp` | Parse computed style, start/ensure/sync style animations, apply play state. |
| `ui/animation/transition_runtime.hpp` | Start matched transitions, diff computed styles, supersede target/property entries. |
| `ui/animation/spring.hpp` | Deterministic semi-implicit Euler spring with retarget and epsilon settle. |
| `ui/animation/spring_runtime.hpp` | Turn spring state into property samples; snap under reduced motion. |
| `ui/animation/style_overlay.hpp` | Apply samples and tick results onto per-target `ComputedStyle`. |
| `ui/animation/property_dirty.hpp` | Map declarations to style/layout/paint/render dirty domains. |
| `ui/animation/loop_bridge.hpp` | Tick the runtime and request `RuntimeLoop` frames only when work remains. |
| `src/ui/animation/runtime_scroll.cpp` | The scroll-timeline mapping: progress to elapsed, per tick (section 18). |

## Parts

| Part | Sections | Covers |
|---|---|---|
| [Data model and entry lifecycle](model-and-lifecycle.md) | 3 to 8 | data model, starting an animation, tick ordering, pausing, retained fills, stopping and restarting |
| [Style reconciliation, loop bridge and reduced motion](reconciliation-and-loop.md) | 9 to 11 | style reconciliation and the frame-pipeline bridge, the `RuntimeLoop` bridge, reduced motion and spring ownership |
| [Reentrancy, overlays, tests and deferred work](reentrancy-and-tests.md) | 12 to 15 | reentrancy and completion events, overlay and dirty domains, tests, deferred items |
| [Render interpolation, composition and scroll-driven entries](interpolation-composition-scroll.md) | 16 to 18 | render interpolation between ticks, composition and transition behavior (#1313), scroll-driven entries (#1721) |
