# game_loop

The fixed-step external-loop sample for issue [#1852](https://github.com/thnak/Tessera/issues/1852).
Tessera does not own this loop; the app does.

Each iteration:

1. waits on `WindowHost::wake_handle()` and the process platform's `input_wake_handle()` (the X11
   connection or Wayland display fd), bounded by the next fixed step;
2. services its own simulation on a fixed timestep and writes the result into the scene;
3. calls `WindowHost::run_once(0.0)` for exactly one bounded host iteration (input, timers,
   style/layout/paint, at most one present).

A settled scene presents nothing, so an idle external loop costs no GPU work. The sample has no
dependency beyond the app-window library; ASIO stays a design sketch in
[`docs/design/app-host.md`](../../docs/design/app-host.md) section 10.2.

## Modes

| command | effect |
| --- | --- |
| `game_loop` | visible window, 60 Hz simulation, render on damage |
| `game_loop --hidden --frames 5` | hidden window, five presented frames (CI smoke) |
| `game_loop --smoke` | deterministic check: a settled loop presents nothing and one simulated step reaches the scene; skips when there is no presentation surface |

The `game_loop_smoke` CTest entry runs `--smoke`; it needs a presentation surface (Xvfb on Linux)
and prints its skip line otherwise.
