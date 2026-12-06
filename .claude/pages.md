The Pages workflow's `build` job fails the "Canvas size follows the viewport (headless Chromium)" check: 7 checks fail, the canvas stays 320x240 and the viewport/DPR change is not applied (#598, #599, #690).

- First red run on main: 2026-11-27 14:30 (run 46016508365). Last green: 2026-11-26 15:45.
- Same failure on PR #957 (run 46086821082), which touches no web code, and on a rerun, so it is not flaky.
- Suspects: a runner Chromium update changing headless viewport/emulation behavior, or a change merged on 2026-11-26/27. Bisect the runs between those two.