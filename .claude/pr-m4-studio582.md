Studio activity bar (W5b, #561). #582 and #562/#1025 were already landed (theme editor with seed regeneration, preview tabs, breadcrumbs, split editor groups); only #1017's host-side theme asset live reload remains open there.

- `regions/ActivityBar.tsx`: icon column of the side bar group's live views (Project, Search, Assets, History, Theme; reserved panels never in the layout so never drawn). Click the shown view hides the side bar, another shows it; roving tabindex with arrow keys, Home, End.
- `view.toggleActivityBar` is now live (persisted `shell.activityBar`, `layout.activityBar` context key, check mark); zen and the phone layout do not draw the bar; `shell.sideBar=right` puts the column on the right edge.
- Browser gate checks in `scripts/ci/workbench_commands_dock.mjs` (all pass on Windows Chromium); docs in studio-workbench-dock.md and the parity matrix.
- Follow-up: #1165 (move the side bar group itself to the right).

Refs #561
Refs #582

🤖 Generated with [Claude Code](https://claude.com/claude-code)
