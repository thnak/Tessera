# V1 roadmap

Status: the milestone checklists of V1, moved verbatim out of [`AGENTS.md`](../../AGENTS.md) on
2026-12-15. `AGENTS.md` keeps the scheduling rules: [Implementation
priority](../../AGENTS.md#implementation-priority) (priority tracks first inside a milestone) and the
[farming protocol](../../AGENTS.md#farming-protocol). GitHub milestones hold the acceptance criteria
and the issues.

The **V1 milestone is the unit of scheduling**; Big Steps A-F keep their names and sit under the
milestone that finishes them. Milestone descriptions on GitHub hold the acceptance criteria. Each
open item is one shippable slice (behavior, tests, docs), acceptance after the dash. `[x]` means on
`main` with an evidence path; a partly done item stays `[ ]` and says what is left.

### Big Step A — Foundation & risk proof *(complete)*
- [x] CMake on Windows/Linux; Vulkan 1.3 offscreen PNG on lavapipe CI; merger prototype; CI.

| Milestone file | Big Step |
|---|---|
| [V1-M1 Core runtime](v1-m1-core-runtime.md) | Big Step B |
| [V1-M2 Compiler and animation](v1-m2-compiler-and-animation.md) | Big Step C |
| [V1-M3 Backends and shader chain](v1-m3-backends-and-shaders.md) |  |
| [V1-M4 Design-time preview and playground](v1-m4-design-time-preview.md) | Big Step D |
| [V1-M4 Sub-milestone: studio IDE](v1-m4-studio-ide.md) |  |
| [V1-M5 Application framework](v1-m5-application-framework.md) |  |
| [V1-M6 Data-heavy UI](v1-m6-data-heavy-ui.md) | Big Step E |
| [V1-M7 Platform breadth and accessibility](v1-m7-platform-and-accessibility.md) | Big Step F |
| [V1-M8 Release readiness](v1-m8-release-readiness.md) |  |

## Priority tracks (owner, 2026-12-15)

- **V1-M1, CSS ([ADR-141](../../decisions/ADR-141-css-import-scoped-sheets-isolation.md)):**
  [#1807](https://github.com/thnak/Tessera/issues/1807) typed values (ADR-085 slices 2-7),
  [#1804](https://github.com/thnak/Tessera/issues/1804) `@import`,
  [#1805](https://github.com/thnak/Tessera/issues/1805) attached sheets,
  [#1806](https://github.com/thnak/Tessera/issues/1806) isolation boundary.
- **V1-M2, element transitions (ADR-139 (PR #1795)):**
  [#1808](https://github.com/thnak/Tessera/issues/1808), [#1809](https://github.com/thnak/Tessera/issues/1809),
  [#1810](https://github.com/thnak/Tessera/issues/1810), [#1811](https://github.com/thnak/Tessera/issues/1811).

## Foundation gaps (owner, 2026-12-17)

- **V1-M2, TSX subset:** [#1887](https://github.com/thnak/Tessera/issues/1887) numeric types first,
  then [#1884](https://github.com/thnak/Tessera/issues/1884) (tracker
  [#1885](https://github.com/thnak/Tessera/issues/1885)); land one at a time, they touch the IR.
- **V1-M1, style and capture:** [#1880](https://github.com/thnak/Tessera/issues/1880),
  [#1881](https://github.com/thnak/Tessera/issues/1881), [#1882](https://github.com/thnak/Tessera/issues/1882),
  [#1883](https://github.com/thnak/Tessera/issues/1883), [#1744](https://github.com/thnak/Tessera/issues/1744).

## Documentation cleanup (owner, 2026-12-16)

- [#1856](https://github.com/thnak/Tessera/issues/1856): ADR metadata block and status audit with
  evidence, the `decisions` gate, generated index/graph, and per-area decision registers with the
  moved open-questions entries are landed. Remaining in #1856: step 4 consolidated V1 ADRs
  (waiting on #1853, #1854, #1851), splitting long ADRs toward the 150-line target into a design
  note plus a shorter record, and the closed-issue capture check where an offline gate can apply.
