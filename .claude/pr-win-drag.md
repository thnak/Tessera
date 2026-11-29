Live window resize on Windows: fixes the frozen/black window after a drag through a zero-size window, retries dropped live frames from a timer, fixes the Notes search-field height, and adds a chaos resize tool.

## Root cause (hang / black window)
When the border was dragged down to a zero-height client area the host paused (zero area, #1233). `live_resize_frame_body` checked `paused()` BEFORE draining the window events, so the Resize that makes the area non-zero again was never applied: no frame, a black client area, until the mouse button came up. Reproduced with seed 5 of the chaos tool (trace: WM_SIZE 826x1..826x122 each answered by an empty live frame).

## Changes
- Live frame drains events first, then checks the pause; a held drag no longer stays paused.
- ~16 ms WM_TIMER during WM_ENTERSIZEMOVE..EXITSIZEMOVE re-drives the live frame (retry of a dropped frame, animations) and presents nothing when the scene is static; WM_EXITSIZEMOVE queues one Resize for the final repaint.
- WindowHost::pump_live_frame() test seam (tests/gpu/app_window_resize_tests.cpp, tests/unit/window_win32_input_tests.cpp).
- samples/notes: .search gets box-sizing: border-box (content-box default made the input 36 px next to 34 px buttons; CSS issue, the engine follows the spec).
- scripts/ci/win_resize_chaos.ps1: seeded mouse/setpos/mixed torture with artifact + liveness checks.

## Not fixed
A one-frame black strip at the new edge while a window grows is DWM compositing the old swapchain image: present scaling (VK_KHR_swapchain_maintenance1 STRETCH) did not change it on the RTX 4060 driver. See follow-up issue.

Refs #1233, #1232

🤖 Generated with [Claude Code](https://claude.com/claude-code)
