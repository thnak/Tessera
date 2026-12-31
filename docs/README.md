# Tessera documentation map

Start with [`../AGENTS.md`](../AGENTS.md) for the operating rules and [`../README.md`](../README.md)
for the project overview. Contribution workflow: [`../CONTRIBUTING.md`](../CONTRIBUTING.md).
This page is the map and reading order for the framework.

## 0. Documentation rules
- One topic per file; target 400 lines, hard limit 600 lines.
- A topic over 600 lines becomes a folder with a `README.md` index and linked parts.
- New/edited docs follow this rule; an existing oversized document is split when next edited.
- Update this map and the relevant folder index whenever a doc is added or moved.

## 1. Architecture

- [`architecture/overview.md`](architecture/overview.md) — layers, pipelines, threading, determinism, status.
- [`roadmap/README.md`](roadmap/README.md) — V1 milestone checklists (moved from AGENTS.md), one file per milestone, priority tracks
- [`architecture/app-completeness-cross-check-v1.md`](architecture/app-completeness-cross-check-v1.md)
  — cross-check, canonical ownership, gap register, open questions
- [`architecture/app-completeness-gap-resolutions-v1.md`](architecture/app-completeness-gap-resolutions-v1.md)
  — resolved/deferred decisions for gaps G-01..G-28 and open questions Q-01..Q-26 (defined in the cross-check above)
- [`architecture/app-framework-gap-audit-v1.md`](architecture/app-framework-gap-audit-v1.md)
  — app-framework concerns (lifecycle, services, provisioning, app state, storage, background work)
  specified vs implemented, contradictions, and a Qt/JUCE/Flutter/Compose comparison (ADR-050)
- [`architecture/doc-contradiction-resolutions-v1.md`](architecture/doc-contradiction-resolutions-v1.md)
  — contradictions found between documents, the rule used to resolve each, and what is still undecided
- [`architecture/god-type-audit-v1.md`](architecture/god-type-audit-v1.md) — measured god classes,
  god enums and god functions (Node, VirtualRange, Event, Role, NodeKind, ...), with a
  standard-pattern split and an ordered, independently landable slice plan
- [`architecture/module-map.md`](architecture/module-map.md) — source tree, build targets,
  ownership, dependency direction; style areas and how consumers link them: [`architecture/style-areas.md`](architecture/style-areas.md); the foundation value layer below them: [`architecture/foundation-value.md`](architecture/foundation-value.md); the code generator as fourteen area libraries: [`architecture/codegen-areas.md`](architecture/codegen-areas.md).
- [`architecture/implementation-log.md`](architecture/implementation-log.md) — historical status
  narrative (formerly AGENTS.md "Current focus"); the worklist is [`roadmap/`](roadmap/README.md).

## 2. Decisions

[`../decisions/README.md`](../decisions/README.md) is the generated ADR index and metadata schema
(the status audit, supersede/amend links and evidence live there; the `decisions` gate validates them). Per-area decision registers are indexed in [`../decisions/registers/README.md`](../decisions/registers/README.md); the open questions and recorded decisions from the old register live there. The list below covers [ADR-005](../decisions/README.md) to [ADR-009](../decisions/ADR-009-deterministic-headless-golden-tests.md) and [ADR-016](../decisions/ADR-016-stylesheet-engine.md) to [ADR-037](../decisions/ADR-037-self-contained-wasm-designer.md) (layout, text, compiler, goldens, runtime, app-level, and design-time ADRs). [ADR-001](../decisions/ADR-001-vulkan-1-3-baseline.md) to [ADR-004](../decisions/ADR-004-buy-vector-path-rasterization.md) (rendering baseline) and [ADR-010](../decisions/ADR-010-macos-via-moltenvk-deferred.md) to [ADR-015](../decisions/ADR-015-code-style-build-cache.md) (macOS, shader authoring, static linking, license, project config, code style) appear only in the index:

- [ADR-005](../decisions/README.md) — Flexbox with a small Grid subset (superseded by ADR-143)
- [ADR-006](../decisions/ADR-006-text-stack.md) — FreeType/HarfBuzz/SheenBidi/ICU
- [ADR-007](../decisions/ADR-007-compiler-ir.md) — neutral IR (intermediate representation) before codegen
- [ADR-008](../decisions/ADR-008-protected-regions-and-manifest.md) — [superseded](../decisions/README.md): protected regions merged into one file
- [ADR-009](../decisions/ADR-009-deterministic-headless-golden-tests.md) — deterministic [goldens](reference/glossary.md)
- [ADR-016](../decisions/ADR-016-stylesheet-engine.md) — stylesheet engine
- [ADR-017](../decisions/ADR-017-input-and-fixed-step-runtime.md) — input + fixed-step loop
- [ADR-018](../decisions/ADR-018-dirty-rendering-and-frame-pacing.md) — dirty rendering +
  [frame pacing](reference/glossary.md)/VRR
- [ADR-019](../decisions/ADR-019-power-aware-runtime.md) — power-aware defaults; no full-load loop
- [ADR-020](../decisions/ADR-020-window-resize-and-lifecycle.md) — resize/DPI/lifecycle separation
- [ADR-021](../decisions/ADR-021-async-runtime.md) — async/await; never block the UI thread
- [ADR-022](../decisions/ADR-022-diagnostics-and-profiling.md) — diagnostics/profiling
- [ADR-023](../decisions/ADR-023-os-event-normalization-and-foldables.md) — OS events/foldables
- [ADR-024](../decisions/ADR-024-native-first-boundaries.md) — native-first; no production bridges
- [ADR-025](../decisions/ADR-025-error-boundaries.md) — error boundaries/exception isolation
- [ADR-026](../decisions/ADR-026-deep-links-and-external-activation.md) — deep links/activation
- [ADR-027](../decisions/ADR-027-agent-automation-and-audits.md) — numeric IDs/headless/audits
- [ADR-028](../decisions/ADR-028-custom-native-elements.md) — custom native elements/3D/input
- [ADR-029](../decisions/ADR-029-interaction-completeness.md) — text editing/scroll/overlays/forms
- [ADR-030](../decisions/ADR-030-app-platform-completeness.md) — navigation/restore/shell/i18n/a11y/data
- [ADR-031](../decisions/ADR-031-production-tooling-and-distribution.md) — devtools/updates/crash
- [ADR-032](../decisions/ADR-032-bundled-component-library.md) — component library/design tokens
- [ADR-033](../decisions/ADR-033-app-completeness-gap-resolutions.md) — gap resolutions/deferrals
- [ADR-034](../decisions/ADR-034-interaction-and-overscroll-animation.md) — interaction/overscroll animation
- [ADR-035](../decisions/ADR-035-view-transitions.md) — view transitions (global UI effects)
- [ADR-036](../decisions/ADR-036-own-jsx-frontend-and-react-like-model.md) — own JSX/TSX front end; React-like model
- [ADR-037](../decisions/ADR-037-self-contained-wasm-designer.md) — self-contained Wasm (WebAssembly) designer engine
- [ADR-039](../decisions/ADR-039-lowercase-html-tags-accepted.md) — lowercase HTML tags accepted as intrinsic aliases
- [ADR-050](../decisions/ADR-050/README.md) — application-framework layer (lifecycle, services
  resolved at mount, `useService<Interface>()`, task scopes, app state, native render surfaces);
  implemented. A folder of ten parts (context, layers/lifecycle, provisioning, service lifecycle,
  background work/app state, native surfaces, modules/tiers, consequences, roadmap, appendix),
  indexed by its own [`README.md`](../decisions/ADR-050/README.md)
- [ADR-051](../decisions/ADR-051-ir-record-types-and-record-values.md) — IR record types and record values (accepted; object-literal prop defaults, #158)
- [ADR-052](../decisions/ADR-052-networking-platform-stacks.md) — networking on platform HTTP stacks (accepted; #197)
- [ADR-053](../decisions/ADR-053-native-metal-backend.md) — native Metal backend for macOS/iOS (accepted; supersedes ADR-010 in part)
- [ADR-054](../decisions/ADR-054-studio-front-end-react-vite.md) — studio front end: React 19 + Vite over the static Wasm host page (accepted; amends the page-stack wording of ADR-045)
- [ADR-055](../decisions/ADR-055-studio-mock-services.md) — design-time mock services: `*.mock.ts` project files run in a sandboxed studio worker, never in the engine (accepted; narrows ADR-045 decision 7)

## 3. Specs (normative)

- [`specs/project-config-v1.md`](specs/project-config-v1.md) — `tessera.json` project schema; the app name, icon, id and generated platform files: [`specs/app-identity-v1.md`](specs/app-identity-v1.md) (ADR-128)
- [`specs/package-manifest-v1.md`](specs/package-manifest-v1.md) — `tessera-package.json` and package version checks; add-on fields (`requires`, `contributes`, ADR-082): [`specs/add-on-manifest-v1.md`](specs/add-on-manifest-v1.md); Extension API surface, version and conformance: [`specs/extension-api-v1.md`](specs/extension-api-v1.md)
- [`specs/config-v1.md`](specs/config-v1.md) — run-time app config (layers, key allowlist, sources, reload); [rationale](design/config.md). [`specs/host-override-v1.md`](specs/host-override-v1.md) — dev-only HTTP host override and banner. [`specs/runtime-config-v1.md`](specs/runtime-config-v1.md) — FPS cap, vsync/VRR, pacing,
  dirty rendering, resize, async, deterministic mode
- [`specs/stylesheet-v1.md`](specs/stylesheet-v1.md) — full CSS syntax + semantic matrix
- [`specs/grid-v1.md`](specs/grid-v1.md) — CSS Grid subset: supported values, track sizing, placement, alignment, engine seam; [`specs/grid-lanes-v1.md`](specs/grid-lanes-v1.md) — `display: grid-lanes`: lanes from the columns template, one measure per item, shortest-lane placement (ADR-143 slice 9)
- [`specs/stylesheet-property-status-v1.md`](specs/stylesheet-property-status-v1.md) — per registered longhand: applied / parsed only, with the consumer and proving test
- [`specs/component-parts-v1.md`](specs/component-parts-v1.md) — `::part(name)`: the `part` attribute, cross-boundary matching, specificity, `@supports selector()`; behavior hooks: [`specs/behavior-hooks-v1.md`](specs/behavior-hooks-v1.md), [`specs/use-focus-trap-v1.md`](specs/use-focus-trap-v1.md), [`specs/use-list-focus-v1.md`](specs/use-list-focus-v1.md), [`specs/use-press-feedback-v1.md`](specs/use-press-feedback-v1.md), [`specs/use-media-query-v1.md`](specs/use-media-query-v1.md), [`specs/use-scroll-lock-v1.md`](specs/use-scroll-lock-v1.md), [`specs/use-hotkeys-v1.md`](specs/use-hotkeys-v1.md), [`specs/use-clipboard-v1.md`](specs/use-clipboard-v1.md), [`specs/use-overflow-v1.md`](specs/use-overflow-v1.md), [`specs/use-interactive-role-v1.md`](specs/use-interactive-role-v1.md), [`specs/use-announce-v1.md`](specs/use-announce-v1.md), [`specs/use-merged-refs-v1.md`](specs/use-merged-refs-v1.md), [`specs/use-menu-aim-v1.md`](specs/use-menu-aim-v1.md); custom hooks: [`specs/custom-hooks-v1.md`](specs/custom-hooks-v1.md); pure project helpers: [`specs/pure-helpers-v1.md`](specs/pure-helpers-v1.md); component specs: [`template`](specs/components/_template.md), [`Button`](specs/components/Button.md), [`Heading`](specs/components/Heading.md), [`Divider`](specs/components/Divider.md), [`Spacer`](specs/components/Spacer.md), [`Card`](specs/components/Card.md), [`Stack`](specs/components/Stack.md), [`Icon`](specs/components/Icon.md), [`Item`](specs/components/Item.md), [`Selector`](specs/components/Selector.md), [`DropdownMenu`](specs/components/DropdownMenu.md), [`ButtonGroup`](specs/components/ButtonGroup.md), [`MoreMenu`](specs/components/MoreMenu.md), [`ContextMenu`](specs/components/ContextMenu.md), [`Carousel`](specs/components/Carousel.md), [`ClickableCard`](specs/components/ClickableCard.md), [`SelectableCard`](specs/components/SelectableCard.md), [`SelectableCardGroup`](specs/components/SelectableCardGroup.md), [`Dialog`](specs/components/Dialog.md), [`AlertDialog`](specs/components/AlertDialog.md), [`Toast`](specs/components/Toast.md), [`Lottie`](specs/components/Lottie.md), [`Indicator`](specs/components/Indicator.md), [`StatusDot`](specs/components/StatusDot.md), [`CheckboxList`](specs/components/CheckboxList.md), [`ScrollableArea`](specs/components/ScrollableArea.md), [`Kbd`](specs/components/Kbd.md), [`Code`](specs/components/Code.md), [`PasswordInput`](specs/components/PasswordInput.md), [`SearchInput`](specs/components/SearchInput.md), [`Label`](specs/components/Label.md), [`AspectRatio`](specs/components/AspectRatio.md), [`ToggleButton`](specs/components/ToggleButton.md), [`SegmentedControl`](specs/components/SegmentedControl.md), [`Grid`](specs/components/Grid.md), [`NumberInput`](specs/components/NumberInput.md), [`Accordion`](specs/components/Accordion.md), [`Section`](specs/components/Section.md), [`Breadcrumb`](specs/components/Breadcrumb.md), [`Pagination`](specs/components/Pagination.md), [`Stepper`](specs/components/Stepper.md), [`Timeline`](specs/components/Timeline.md), [`Stat`](specs/components/Stat.md), [`Descriptions`](specs/components/Descriptions.md), [`Gauge`](specs/components/Gauge.md), [`Table`](specs/components/Table.md), [`Tree`](specs/components/Tree.md), [`Toolbar`](specs/components/Toolbar.md), [`AppBar`](specs/components/AppBar.md), [`Sidebar`](specs/components/Sidebar.md), [`BottomNavigation`](specs/components/BottomNavigation.md), [`Rating`](specs/components/Rating.md), [`RangeSlider`](specs/components/RangeSlider.md), [`PinInput`](specs/components/PinInput.md), [`FieldSet`](specs/components/FieldSet.md), [`FieldLabel`](specs/components/FieldLabel.md), [`FieldStatus`](specs/components/FieldStatus.md), [`TextField`](specs/components/TextField.md), [`TextAreaField`](specs/components/TextAreaField.md), [`List`](specs/components/List.md), [`ListItem`](specs/components/ListItem.md), [`ValidationSummary`](specs/components/ValidationSummary.md), [`CopyButton`](specs/components/CopyButton.md), [`MenuBar`](specs/components/MenuBar.md), [`StatusBar`](specs/components/StatusBar.md), [`SplitButton`](specs/components/SplitButton.md), [`FloatingActionButton`](specs/components/FloatingActionButton.md), [`Popover`](specs/components/Popover.md), [`Tooltip`](specs/components/Tooltip.md), [`Menu`](specs/components/Menu.md), [`Select`](specs/components/Select.md), [`ComboBox`](specs/components/ComboBox.md), [`Calendar`](specs/components/Calendar.md), [`DataGrid`](specs/components/DataGrid.md), [`TreeTable`](specs/components/TreeTable.md), [`PropertyGrid`](specs/components/PropertyGrid.md), [`Masonry`](specs/components/Masonry.md), [`DatePicker`](specs/components/DatePicker.md), [`AgendaCalendar`](specs/components/AgendaCalendar.md), [`BannerCalendar`](specs/components/BannerCalendar.md), [`Countdown`](specs/components/Countdown.md), [`DateRangePicker`](specs/components/DateRangePicker.md), [`DateTimePicker`](specs/components/DateTimePicker.md), [`HeatmapCalendar`](specs/components/HeatmapCalendar.md), [`MonthPicker`](specs/components/MonthPicker.md), [`RangeCalendar`](specs/components/RangeCalendar.md), [`TimePicker`](specs/components/TimePicker.md), [`WeekStrip`](specs/components/WeekStrip.md), [`YearPicker`](specs/components/YearPicker.md), [`AvatarGroup`](specs/components/AvatarGroup.md), [`Blockquote`](specs/components/Blockquote.md), [`Citation`](specs/components/Citation.md), [`CodeBlock`](specs/components/CodeBlock.md), [`Markdown`](specs/components/Markdown.md), [`Thumbnail`](specs/components/Thumbnail.md), [`Timer`](specs/components/Timer.md), [`Timestamp`](specs/components/Timestamp.md), [`FileInput`](specs/components/FileInput.md), [`ColorPicker`](specs/components/ColorPicker.md), [`Sortable`](specs/components/Sortable.md), [`Kanban`](specs/components/Kanban.md), [`InputGroup`](specs/components/InputGroup.md), [`Tokenizer`](specs/components/Tokenizer.md), [`Typeahead`](specs/components/Typeahead.md), [`ListInput`](specs/components/ListInput.md), [`CircleCheckIndicator`](specs/components/CircleCheckIndicator.md), [`MultiSelector`](specs/components/MultiSelector.md), [`ComplexSelector`](specs/components/ComplexSelector.md), [`TransferList`](specs/components/TransferList.md), [`TransferListSelector`](specs/components/TransferListSelector.md), [`PowerSearch`](specs/components/PowerSearch.md), [`Center`](specs/components/Center.md), [`LineClamp`](specs/components/LineClamp.md), [`MetadataList`](specs/components/MetadataList.md), [`OverflowList`](specs/components/OverflowList.md), [`Resizable`](specs/components/Resizable.md), [`TwoPane`](specs/components/TwoPane.md), [`MediaTheme`](specs/components/MediaTheme.md), [`SyntaxTheme`](specs/components/SyntaxTheme.md), [`Layout`](specs/components/Layout.md), [`LinkProvider`](specs/components/LinkProvider.md), [`InternationalizationProvider`](specs/components/InternationalizationProvider.md), [`MobileNav`](specs/components/MobileNav.md), [`NavHeadingMenu`](specs/components/NavHeadingMenu.md), [`NavIcon`](specs/components/NavIcon.md), [`Outline`](specs/components/Outline.md), [`TopNav`](specs/components/TopNav.md), [`PageControl`](specs/components/PageControl.md), [`TabBarMoreList`](specs/components/TabBarMoreList.md), [`InfoTip`](specs/components/InfoTip.md), [`Tour`](specs/components/Tour.md), [`Overlay`](specs/components/Overlay.md), [`Drawer`](specs/components/Drawer.md), [`BottomSheet`](specs/components/BottomSheet.md), [`BottomSheetSwitcher`](specs/components/BottomSheetSwitcher.md), [`CommandPalette`](specs/components/CommandPalette.md), [`HoverCard`](specs/components/HoverCard.md), [`Lightbox`](specs/components/Lightbox.md), [`DialogHeroHeader`](specs/components/DialogHeroHeader.md), [`ChartSwatch`](specs/components/ChartSwatch.md), [`ChartErrorBar`](specs/components/ChartErrorBar.md), [`ChartCandlestick`](specs/components/ChartCandlestick.md), [`SankeyChart`](specs/components/SankeyChart.md), [`Tabs`](specs/components/Tabs.md), [`Link`](specs/components/Link.md), [`IconButton`](specs/components/IconButton.md), [`ChartLegend`](specs/components/ChartLegend.md), [`ChartAxisX`](specs/components/ChartAxisX.md), [`InfiniteScroll`](specs/components/InfiniteScroll.md), [`PullToRefresh`](specs/components/PullToRefresh.md), [`QRCode`](specs/components/QRCode.md), [`AnimatedIcon`](specs/components/AnimatedIcon.md), [`Dropzone`](specs/components/Dropzone.md) (ADR-064)
- [`specs/compiled-stylesheet-v1.md`](specs/compiled-stylesheet-v1.md) — precompiled stylesheet blob format (prepare/resolve split, ADR-048)
- [`specs/theme-versions-v1.md`](specs/theme-versions-v1.md) — theme versions, `assets.themePins` and `TESSERA_THEME_VERSION_PIN`, and the opt-in font pack a theme pins (ADR-047)
- [`specs/theme-generation-v1.md`](specs/theme-generation-v1.md) — deriving an Instrument token set
  from one seed color in OKLCH, with enforced WCAG 2.2 AA contrast (ADR-047); theme source: [`specs/theme-source-v1.md`](specs/theme-source-v1.md) — role tokens that build to plain CSS custom properties in `@layer` (spike #662)
- [`specs/diagnostics-config-v1.md`](specs/diagnostics-config-v1.md) — logging, tracing,
  profiling, crash, overlay
- [`specs/os-events-v1.md`](specs/os-events-v1.md) — normalized OS events, display
  capabilities, mobile/foldables
- [`specs/ir-v1.md`](specs/ir-v1.md) — compiler IR: module, components, nodes, record types, validation; named and indexed slots in [`specs/ir-v1-slots.md`](specs/ir-v1-slots.md) (ADR-131); multi-root components in [`specs/ir-v1-multi-root.md`](specs/ir-v1-multi-root.md) (ADR-133)
- [`specs/ir-v1-expr.md`](specs/ir-v1-expr.md) — compiler IR part 2: expressions (including the
  `record` value), loops, bindings, spans, validation and versioning [`specs/ir-v1-stage.md`](specs/ir-v1-stage.md) holds the `Stage` node (ADR-126). [`specs/ir-v1-flowfigure.md`](specs/ir-v1-flowfigure.md) holds the `FlowFigure` node (ADR-135). Interpreted-tier standard library: [`specs/interpreter-stdlib-v1.md`](specs/interpreter-stdlib-v1.md) (ADR-140 section 3.3, #1798).
- [`specs/ir-v1-example.md`](specs/ir-v1-example.md) — the worked Counter `ir.json` example
- [`specs/component-model-v1.md`](specs/component-model-v1.md) — JSX/hooks subset, lifecycle,
  reconciliation, generated C++
- [`specs/virtualization-v1.md`](specs/virtualization-v1.md) — virtualized lists/grids,
  recycling, scroll anchoring, accessibility
- [`specs/chart-series-v1.md`](specs/chart-series-v1.md) — chart series sample storage (#182):
  overwrite-oldest ring, spans; decimation + Sparkline/Line rasters: [`specs/chart-line-v1.md`](specs/chart-line-v1.md); chart TSX parts and BarChart: [`specs/chart-components-v1.md`](specs/chart-components-v1.md); options-object chart API (nice/time scales, bar/scatter layout, probes): [`design/chart-options-api.md`](design/chart-options-api.md), [`design/chart-apexcharts-parity.md`](design/chart-apexcharts-parity.md), [`design/chart-companion-types.md`](design/chart-companion-types.md), [`design/chart-time-model.md`](design/chart-time-model.md), matrix chart types (heatmap, treemap, box plot, range bar and area, timeline): [`design/chart-matrix-types.md`](design/chart-matrix-types.md), chart text (labels, titles, legend, data labels in the retained image): [`design/chart-text.md`](design/chart-text.md), [`design/chart-interaction.md`](design/chart-interaction.md), axes and composition (log, reversed, opposite and multiple axes, mixed charts, synced and brush charts): [`design/chart-axes-composition.md`](design/chart-axes-composition.md), polar charts (radialBar, gauge, polarArea, radar, funnel, pyramid): [`design/chart-polar.md`](design/chart-polar.md); chart states, annotations, responsive rules, update API and export: [`design/chart-states.md`](design/chart-states.md), [`design/chart-annotations.md`](design/chart-annotations.md), [`design/chart-responsive.md`](design/chart-responsive.md), [`design/chart-update-api.md`](design/chart-update-api.md), [`design/chart-export.md`](design/chart-export.md); option-level API coverage matrix against the reference options (counts, how to update): [`design/chart-api-coverage.md`](design/chart-api-coverage.md); raster map (Web-Mercator tiles, tile-source seam, async loader, bounded cache, markers): [`design/map-component.md`](design/map-component.md), [`design/chart-map-family.md`](design/chart-map-family.md) (projections, geometry join, choropleth, tile maps, arcs, drilldown), [`design/chart-apexmaps-parity.md`](design/chart-apexmaps-parity.md), [`specs/components/Map.md`](specs/components/Map.md), [ADR-101](../decisions/ADR-101-raster-map-component.md)
- [`specs/chart-node-v1.md`](specs/chart-node-v1.md) — chart nodes: retained segment geometry,
  damage rects, the hybrid immediate hook, frame-budget metrics (#183), streaming dashboard sample (#184)
- [`specs/memory-model-v1.md`](specs/memory-model-v1.md) — ownership, allocators, frame/GPU
  lifetime, caches, bridge memory, budgets; heavy-service extension: [`specs/heavy-memory-v1.md`](specs/heavy-memory-v1.md) (proposed) — pool leases, declared budgets, pressure ladder for camera/inference/simulation buffers
- [`specs/buffer-config-v1.md`](specs/buffer-config-v1.md) — buffer defaults, user tunables,
  ranges/scopes, memory budget, apply/restart rules
- [`specs/resource-lifecycle-v1.md`](specs/resource-lifecycle-v1.md) — lazy/preload/lease/
  unload/eviction, budgets, determinism
- [`specs/startup-api-v1.md`](specs/startup-api-v1.md) — developer startup surface: `App` root,
  replaceable framework loading screen, prioritized resource hints, launch modes, phases P0-P5
- [`specs/startup-tests-v1.md`](specs/startup-tests-v1.md) — acceptance tests of the startup
  surface, launch modes and stored state
- [`specs/window-chrome-v1.md`](specs/window-chrome-v1.md) — title bar, menu bar and status/navigation
  bars: appearance policy, launch phases, insets, platform support
- [`specs/error-boundaries-v1.md`](specs/error-boundaries-v1.md) — caught/not-caught errors,
  fallback/reset/retry, async errors, exception policy
- [`specs/deep-linking-v1.md`](specs/deep-linking-v1.md) — external activation, route mapping,
  single instance, auth gate, untrusted-link security
- [`specs/automation-ids-v1.md`](specs/automation-ids-v1.md) — numeric UiId/ComponentId,
  manifest, snapshots, trace correlation
- [`specs/headless-automation-v1.md`](specs/headless-automation-v1.md) — deterministic harness,
  scripts/actions/asserts, agent protocol
- [`specs/lighthouse-audit-v1.md`](specs/lighthouse-audit-v1.md) — response-time metrics,
  categories, scoring, reports, CI (continuous integration) thresholds
- [`specs/custom-elements-v1.md`](specs/custom-elements-v1.md) — JSX-declared native elements,
  RHI (render hardware interface)/shader API, 3D composition, element input, reuse, headless tests
- [`specs/element-transitions-v1.md`](specs/element-transitions-v1.md) — AnimatePresence and
  SharedElement: presence, shared groups, budgets (V1; #1808, #1811; see "As built")
- [`specs/size-change-events-v1.md`](specs/size-change-events-v1.md) — `onSizeChange` (ADR-041);
  [`specs/glass-v1.md`](specs/glass-v1.md) — backdrop-filter glass and translucent windows: grammar,
  two-pass Gaussian, OS backdrop table, damage rules, always-on decision (proposed, V1)
- [`specs/safe-area-v1.md`](specs/safe-area-v1.md) — SafeArea: insets, cutouts, keyboard, hinge,
  edges/sources/minimum (proposed, stage 1)
- [`specs/live-capsule-v1.md`](specs/live-capsule-v1.md) — LiveCapsule: placement around the
  cutout, states, activity queue, focus, accessibility, power (stage 2, C++ core in)
- [`specs/media-components-v1.md`](specs/media-components-v1.md) — Video, AudioPlayer;
  [`specs/media-capture-v1.md`](specs/media-capture-v1.md) — camera, mic, recording; fake device + `MediaCaptureService`/`CapturePipeline` policy in-tree (draft, real OS back ends follow-up)
- [`specs/map-view-v1.md`](specs/map-view-v1.md) — MapView: tile source, camera, markers, network
  and memory bounds, accessibility (proposed, stage 6)
- [`specs/pdf-viewer-v1.md`](specs/pdf-viewer-v1.md) — PdfViewer: engine seam, virtualized pages,
  security limits, phases (proposed, stage 6)
- [`specs/text-editing-v1.md`](specs/text-editing-v1.md) — selection/caret/IME/undo/clipboard,
  TextInput/TextArea, secure fields; detail design in [`specs/text-editing-v1/detail-design.md`](specs/text-editing-v1/detail-design.md)
- [`specs/drag-and-drop-v1.md`](specs/drag-and-drop-v1.md) — in-app drag and drop (ADR-091); [`specs/scroll-and-gestures-v1.md`](specs/scroll-and-gestures-v1.md) — scroll physics, nested
  scroll, gesture arena, sticky/anchoring; [`specs/interaction-defaults-v1.md`](specs/interaction-defaults-v1.md) (Tessera-owned defaults, OS-consulted list, focus ring, hover and press, undo scope)
- [`specs/animation-v1.md`](specs/animation-v1.md) — transitions/springs, interaction feedback,
  scroll fling/snap, overscroll stretch/spring-back, reduced motion
- [`specs/designer-protocol-v1.md`](specs/designer-protocol-v1.md) — host/viewer messages: source sync, picker, style overrides, text patches
- [`specs/designer-studio-v1.md`](specs/designer-studio-v1.md) — hosted studio: GitHub Pages deploy,
  page-as-host, skins and simulated system chrome, project import/export, MCP stdio mode
- [`specs/mcp-server-v1.md`](specs/mcp-server-v1.md) — `tessera-mcp` project folder, shared file policy, error codes, tool schema and surface version
- [`specs/studio-services-v1.md`](specs/studio-services-v1.md) — studio service workers: plain-data protocol, versions, cancellation, capabilities
- [`specs/studio-device-profiles-v1.md`](specs/studio-device-profiles-v1.md) — studio device profiles as data,
  simulated platform events and hardware buttons, restart on device change, live edit without Run
- [`specs/studio-mock-services-v1.md`](specs/studio-mock-services-v1.md) — design-time mock services: `*.mock.ts` project files, sandboxed studio worker, calls/responses and traces; the native dev tool's runner (ADR-055)
- [`specs/studio-workbench-v1.md`](specs/studio-workbench-v1.md) — studio workbench as data: command registry, menus, toolbar, slice plan (#516);
  [`studio-workbench-layout-v1.md`](specs/studio-workbench-layout-v1.md): dock model, constraints, library evaluation and W0 results ([ADR-062](../decisions/ADR-062-studio-dock-library-flexlayout-react.md)); [`design/studio-workbench-core.md`](design/studio-workbench-core.md): the core as built (registry, keymap, menus, palette, notifications); [`design/studio-focus.md`](design/studio-focus.md): the code-and-preview focus pass (chrome removed, About, status bar, accent tokens)
- [`specs/compiler-diagnostics-v1.md`](specs/compiler-diagnostics-v1.md) — machine-readable compiler
  diagnostics document (`--diagnostics-json`), spans, determinism, native/Wasm parity; the optimize stage's `compiler` config and `--remarks`: [`specs/compiler-config-v1.md`](specs/compiler-config-v1.md) (ADR-097)
- [`specs/jsx-subset-v1.md`](specs/jsx-subset-v1.md) — accepted JSX/TSX syntax: grammar, expressions,
  handlers, hooks (sections 0-9)
- [`specs/jsx-subset-v1-jsx.md`](specs/jsx-subset-v1-jsx.md) — part 2 of the JSX/TSX subset: JSX,
  intrinsic elements, rejected constructs, diagnostics, error-tolerant parsing, limits (sections 10-18); guards and narrowing of nullable values: [`specs/jsx-subset-v1-nullable.md`](specs/jsx-subset-v1-nullable.md); formatter (comment rules, style table, CSS, tessera.json, `tessera fmt`): [`specs/source-format-v1.md`](specs/source-format-v1.md)
- [`specs/jsx-intrinsics-v1/`](specs/jsx-intrinsics-v1/README.md) — intrinsic element table: children,
  props, events and payloads, refs, IR lowering, lowercase HTML aliases, React compatibility,
  machine-readable form (folder with index); `Image onLoad`/`onError` deliver the paint sink's load outcome per resolved selection from the flush ([ADR-098](../decisions/ADR-098-image-load-events.md))
- [`specs/view-transitions-v1.md`](specs/view-transitions-v1.md) — window-wide transitions
  (`startViewTransition`, theme circle reveal, shader effects like glitch)
- [`specs/overlays-and-layers-v1.md`](specs/overlays-and-layers-v1.md) — overlay/modal/popover/
  tooltip/toast layers, focus/dismiss/anchoring; TSX lowering and anchor decision:
  [`design/overlay-lowering.md`](design/overlay-lowering.md)
- [`specs/forms-and-validation-v1.md`](specs/forms-and-validation-v1.md) — field state, sync/async
  validation, submit/focus/reset, zod/react-hook-form bridge, shim and codemod (ADR-107)
- [`specs/forms-bridge-v1.md`](specs/forms-bridge-v1.md) — section 10 of the forms spec: the
  react-hook-form/zod mapping, schema subset, `FieldArray`, `useForm` lowering and codemod
- [`specs/navigation-v1.md`](specs/navigation-v1.md) — route table, back stack, guards, modal routes, deep-link/startup integration
- [`specs/state-updates-v1.md`](specs/state-updates-v1.md) — when a state write takes effect and what handlers, timers and developer C++ read (ADR-153)
- [`specs/state-restoration-v1.md`](specs/state-restoration-v1.md) — versioned route/window/scroll/focus/draft restoration
- [`specs/platform-shell-v1.md`](specs/platform-shell-v1.md) — clipboard, drag/drop, context
  menus, file dialogs, menu bar/tray; [`specs/permissions-v1.md`](specs/permissions-v1.md) — the
  permission state model and declaration; [`specs/notifications-v1.md`](specs/notifications-v1.md) — local and push notifications, consent, activation, badges; [`specs/sensors-v1.md`](specs/sensors-v1.md) — the sensor seam: closed kind set, copy-in samples, rate negotiation, the bounded ring, power/lifecycle; [`specs/dom-substitutes-v1.md`](specs/dom-substitutes-v1.md) — typed substitutes for DOM/browser APIs and the `TESSERA_JSX_SUBSET_DOM` hints (ADR-110)
- [`specs/i18n-v1.md`](specs/i18n-v1.md) — locale negotiation, ICU catalogs, formatting, RTL, pseudo-localization
- [`specs/accessibility-v1.md`](specs/accessibility-v1.md) — semantics/roles/actions/focus/
  announcements/platform bridges/tests
- [`specs/networking-v1.md`](specs/networking-v1.md) — the `net` module: `fetch`-shaped interface, normative behavior, back ends and contract suite (ADR-052); typed queries, mutations and interceptors over it: [`specs/query-v1.md`](specs/query-v1.md) (ADR-108); the live connection (topics as observables, reconnect, polling fallback, invalidation, opt-in cookie jar): [`specs/live-v1.md`](specs/live-v1.md) (ADR-112; its TSX surface, the built-in `LiveHub` service, section 8, ADR-114); OpenAPI → typed services at build time: [`specs/openapi-services-v1.md`](specs/openapi-services-v1.md), rationale: [`design/openapi-services.md`](design/openapi-services.md) (ADR-129)
- [`specs/async-data-v1.md`](specs/async-data-v1.md) — resource cache, fetch policy, mutations,
  offline, pagination; pending UI (accepted, normative, #656 implemented but `.error`): [`specs/pending-ui-v1.md`](specs/pending-ui-v1.md)
- [`specs/devtools-protocol-v1.md`](specs/devtools-protocol-v1.md) — local inspector, events,
  screenshots/traces, hot reload
- [`specs/updates-and-distribution-v1.md`](specs/updates-and-distribution-v1.md) — signed
  manifest, staging/rollback, signing/notarization, channels; [`specs/platform-caps-v1.md`](specs/platform-caps-v1.md) — capability registry, detect-once hardware dispatch, ISA build options, `minimal` preset, build variant manifest and store mapping (ADR-119)
- [`specs/crash-reporting-v1.md`](specs/crash-reporting-v1.md) — dumps, symbols, version
  matching, opt-in upload, redaction
- [`specs/security-review-v1.md`](specs/security-review-v1.md) — the #198 review:
  trust boundaries, compiler resource limits (two confirmed stack overflows), IO, and
  update/crash findings, plus what was not reviewed
- [`specs/golden-tests-v1.md`](specs/golden-tests-v1.md) — golden case/report format and comparison rules
- [`specs/services-manifest-v1.md`](specs/services-manifest-v1.md) — `ui/services.json`: the service interfaces TSX may name and the methods it may call (draft, #177); shim packages (ADR-058 class B): [`specs/router-shim-v1.md`](specs/router-shim-v1.md), [`specs/store-i18n-shims-v1.md`](specs/store-i18n-shims-v1.md) (i18n namespaces, typed keys, defaults, i18next import: ADR-106)
- [`specs/services-manifest-v1.md`](specs/services-manifest-v1.md) — `ui/services.json`: the service interfaces TSX may name and the methods it may call (draft, #177); shim packages (ADR-058 class B): [`specs/router-shim-v1.md`](specs/router-shim-v1.md) (guards, query and `Navigate`: [ADR-105](../decisions/ADR-105-router-guards-and-query.md)), [`specs/store-i18n-shims-v1.md`](specs/store-i18n-shims-v1.md) (catalog commands, context/ordinal, dynamic keys: [ADR-116](../decisions/ADR-116-router-i18n-completions.md))
- [`specs/shader-manifest-v1.md`](specs/shader-manifest-v1.md) — shared Vulkan/WebGPU shader
  interface
- [`specs/versioning-v1.md`](specs/versioning-v1.md) — SemVer (semantic versioning), schema/IR/manifest versions,
  migrations
- [`specs/error-model-v1.md`](specs/error-model-v1.md) — error codes, severity, propagation,
  redaction
- [`specs/dependencies.md`](specs/dependencies.md) — canonical dependency and license map

## 4. Design

- [`design/renderer.md`](design/renderer.md) — B1 renderer summary, batched 2D, Vulkan backend; build-time analysis (include fan-in, slow TUs, PCH/ccache/linker ranking; `scripts/include_fanin.py`, `scripts/include_reach.py`, `scripts/trace_summary.py`): [`design/build-time-analysis.md`](design/build-time-analysis.md); the opt-in data-driven generator output (ADR-149, #1893): [`design/data-driven-components.md`](design/data-driven-components.md)
- [`design/paint-pass.md`](design/paint-pass.md) — computed-style box paint: background/border quads, rounded overflow clips, `PaintData` text runs, source coordinates, sink seam, limits; [`design/paint-cull-measurement.md`](design/paint-cull-measurement.md) — why the cull needs no cache (#789)
- [`design/background-layers.md`](design/background-layers.md) — `background-image` layer list: parse, bottom-to-top order, interpolation, baselines (#614); [`background-layer-geometry.md`](design/background-layer-geometry.md) — per-layer `background-size`/`-position`/`-repeat` (#1883 slice 5, implemented)
- [`design/theme-scoping.md`](design/theme-scoping.md) — nested theme regions: the `:has()`/`@scope` decision, matching cost, `@layer`/source-order interaction (#622)
- [`architecture/implementation-log/README.md`](architecture/implementation-log/README.md) — implementation-log parts split by theme (the Studio canvas day: #690, #599, #598, #617)
- [`design/dials-and-gauges.md`](design/dials-and-gauges.md) — dials and gauges: the conic-gradient-then-mask-then-filter decision, and what a live `Path` would need (#617)
- [`design/activity-and-idle.md`](design/activity-and-idle.md) — user inactivity as one shared seam: a per-window activity tracker plus an idle deadline the runtime loop parks against (proposed; no code yet)
- [`design/decorative-animation.md`](design/decorative-animation.md) — ambient/decorative animation: optionality declared not inferred, the ambient gate, and the wake bound (proposed; `non_essential` classification implemented)
- [`design/flow-figure.md`](design/flow-figure.md) — declarative flow figures (ADR-135 sample slice): spec data compiled to Timeline tracks + MotionPaths, allocation-free painter, whole-frame damage host
- [`design/rendering-production-plan.md`](design/rendering-production-plan.md) — production plan: static-linking and license gates, rendering workstreams, dependency matrix
- [`design/thorvg-spike/README.md`](design/thorvg-spike/README.md) — ThorVG P1 spike and the path pipeline: pinned bring-up, `PathRasterizer`, texture cache, SVG decode/document cache, measurements, Go decision
- [`design/gpu/README.md`](design/gpu/README.md) — GPU docs index: RHI, frames/sync, resources, pipelines, backends, tests
- [`design/gpu/rhi.md`](design/gpu/rhi.md) — device/resource/command contract, lifetime, errors
- [`design/gpu/external-textures.md`](design/gpu/external-textures.md) — external texture import (RHI 1.35/1.37/1.38/1.39, #1302, #1902): handle seam, capabilities, fence handshake, NV12 sampling, video colour, verification status
- [`design/gpu/frames.md`](design/gpu/frames.md) — frame lifecycle, frames in flight, barriers, uploads/readbacks, resize; render-thread vs UI-thread recording spike in [`design/gpu/render-thread.md`](design/gpu/render-thread.md) (#1855); frame graph above the RHI and OS compositor in [`design/gpu/frame-graph.md`](design/gpu/frame-graph.md) (ADR-146, #1854); GPU pixel-format conversion and debayer in [`design/gpu/frame-conversion.md`](design/gpu/frame-conversion.md) (#1836)
- [`design/gpu/resources.md`](design/gpu/resources.md) — buffers/textures/targets/samplers/memory
- [`design/gpu/pipelines.md`](design/gpu/pipelines.md) — pipeline cache, descriptors, vertex layout, shaders
- [`design/gpu/backends.md`](design/gpu/backends.md) — Vulkan/WebGPU/null/software parity, capabilities
- [`design/gpu/compute.md`](design/gpu/compute.md) — RHI compute 1.16 to 1.18, conformance kernels
- [`design/gpu/offscreen-layers.md`](design/gpu/offscreen-layers.md) — render-pass break, the bounded
  offscreen pool (#242) and [retained layers](design/gpu/offscreen-layers-retention.md) (#617); also
  [`clip-records.md`](design/gpu/clip-records.md), the per-frame clip-record buffer (ADR-068)
- [`design/gpu/webgpu-backend.md`](design/gpu/webgpu-backend.md) — WebGPU backend first slice: RHI
  requirements, mapping tables, WGSL registry, unbuilt device skeleton
- [`design/gpu/metal-backend.md`](design/gpu/metal-backend.md) — Metal backend design: completion values,
  resource lifetime, `CAMetalLayer` presentation, errors
- [`design/gpu/d3d12-backend.md`](design/gpu/d3d12-backend.md) — Direct3D 12 backend: shaders, root signature, DXGI flip; old-device Direct3D 11 backend in [`design/gpu/d3d11-backend.md`](design/gpu/d3d11-backend.md)
- [`design/gpu/testing.md`](design/gpu/testing.md) — GPU test pyramid/tree, goldens, CI
- [`design/antialiasing.md`](design/antialiasing.md) — current SDF (signed distance field) AA, text/path/MSAA gaps; display-dependent AA proposal in [`design/display-aware-rendering.md`](design/display-aware-rendering.md); CPU glyph rasterization cost and the GPU-route question in [`design/text-gpu-raster.md`](design/text-gpu-raster.md) (#686)
- [`design/startup-and-loading.md`](design/startup-and-loading.md) — startup, loading screen,
  auth gate, route load, failure/offline; startup caches across launches in [ADR-145](../decisions/ADR-145-startup-caches-across-launches.md)
- [`design/scene-graph.md`](design/scene-graph.md) — node tree, hit-testing, events, dirty bits
- [`design/click-synthesis.md`](design/click-synthesis.md) — `onClick` as a synthesized `Click` (pointer, keyboard, accessibility)
- [`design/ui-model.md`](design/ui-model.md) — components, retained scene, reconciliation, frame
- [`design/layout.md`](design/layout.md) — the formatting-context engine: flex, block, grid and table contexts, text measurement, rounding; [`design/table-layout.md`](design/table-layout.md) for HTML tables; [`design/layout-parity-corpus.md`](design/layout-parity-corpus.md) for the parity corpus, snapshots, edit scripts and work baselines recorded from the engine for the ADR-143 rewrite; [`design/layout-contexts.md`](design/layout-contexts.md) for the layer's interface, dispatcher, cache and per-context rules (ADR-143 slices 2-9)
- [`design/layout-observation.md`](design/layout-observation.md) — size observation, read model, settle rounds, container queries (ADR-041)
- [`design/text.md`](design/text.md) — shaping, bidi, line breaking, glyph atlas, paint-time runs; [`design/text-line-flow.md`](design/text-line-flow.md) for `overflow-wrap`, `word-break`, `text-indent`, `text-wrap` and `line-clamp`; [`design/text-decoration.md`](design/text-decoration.md) for `text-decoration` and `vertical-align`; [`design/inline-size-runs.md`](design/inline-size-runs.md) for `sub`/`sup`/`small` size runs; [`design/text-shadow.md`](design/text-shadow.md) for `text-shadow`; [`design/text-font-family.md`](design/text-font-family.md) for `font-family` selection; [`design/list-style.md`](design/list-style.md) and [`design/list-style-inside.md`](design/list-style-inside.md) and [`design/list-style-image.md`](design/list-style-image.md) for `list-style` and the `ul`/`ol` markers, and [`design/counters.md`](design/counters.md) for CSS counters, `content: counter()` and `::marker`
- [`design/icu-data.md`](design/icu-data.md) — ICU reduced static data spike: measured blob,
  locale subset, build cost, go/no-go
- [`design/animation.md`](design/animation.md) — transitions, keyframes, springs, fixed-step
  sampling
- [`design/animation-runtime/README.md`](design/animation-runtime/README.md) — implemented runtime (folder): [model and lifecycle](design/animation-runtime/model-and-lifecycle.md), [reconciliation and loop](design/animation-runtime/reconciliation-and-loop.md),
  [reentrancy and tests](design/animation-runtime/reentrancy-and-tests.md), [interpolation, composition, scroll](design/animation-runtime/interpolation-composition-scroll.md)
- [`design/responsive.md`](design/responsive.md) — breakpoints, safe areas, multi-window, fold
  postures
- [`design/accessibility.md`](design/accessibility.md) — semantics tree, platform bridges,
  focus, contrast/motion
- [`design/input.md`](design/input.md) — input normalization, focus, capture, IME (input method editor)
- [`design/game-loop.md`](design/game-loop.md) — fixed timestep, frame cap, vsync, VRR (variable refresh rate)
- [`design/app-host.md`](design/app-host.md) — the production frame loop that wires style, layout, sync, damage, paint and present (steps 3-8 implemented by `tessera_app`; input/present are the driver)
- [`design/multi-window.md`](design/multi-window.md) — one device, one loop, many windows: the ownership split, the renderer frame ring, device-loss fan-out, resize isolation (#228); [`design/tray-apps.md`](design/tray-apps.md) is the window-less case: hiding stops presenting, and the group loop parks with no window (#181)
- [`design/shell-design-preview.md`](design/shell-design-preview.md) — mock captures of the startup P0/P2/P4 frames and the system vs framework window chrome, rendered through the real style/layout/paint path
- [`design/dirty-rendering.md`](design/dirty-rendering.md) — invalidation, caches, damage, multi-frame execution, render-side damage present-loop evidence (`damage_min`/`damage_present`); retained draw list per clean subtree in [`design/retained-draw-list.md`](design/retained-draw-list.md)
- [`design/performance.md`](design/performance.md) — power-aware defaults, budgets, adaptive
  quality, hardware utilization; [`performance-cpu-benchmark.md`](design/performance-cpu-benchmark.md) holds the 12k-node CPU benchmark, its current numbers and the allocation ratchet (section 9.1); [`performance-findings.md`](design/performance-findings.md) is the measured hotspot report (sampler method, before/after, open issues); [`performance-audit-2026-12.md`](design/performance-audit-2026-12.md) is the Phase 0 audit of the 2026-12 performance campaign (Fusion Node model, hotpaths, chart/animation scaling, allocation and object-size censuses, SIMD/platform matrix, prioritized backlog); [`perf-diagnostics-wiring.md`](design/perf-diagnostics-wiring.md) is the Phase 1 (P1) production-diagnostics wiring — the stage timers, the per-frame record, the frame-budget gauges and the promoted counters, with the allocations/bytes/arena fields' remaining gaps stated honestly; [`perf-list-services-scale.md`](design/perf-list-services-scale.md) is the Phase 1 (P2/P12) pinned measurement — keyed-list churn at 1 000/10 000 rows (no-op/park-restore/fresh-restore/one-changed allocation and time, and the O(N²) scene-detach finding) and background-service scale (completion-queue throughput, ManualClock wake ticks, DataStore fan-out, UI responsiveness under a worker); [`perf-animation-scale.md`](design/perf-animation-scale.md) is the Phase 1 (P3) pinned animation-scaling measurement — active/held/paused allocs-per-tick formulas, linear control-op evidence, and the Phase 3 fix targets; [`perf-chart-scale.md`](design/perf-chart-scale.md) is the Phase 1 (P5) pinned chart-scaling measurement — the streaming ring/decimation path vs the options append path at 1k/10k/100k, with the O(N²) options verdict and the Phase 3 fix targets; [`perf-phase1-baseline.md`](design/perf-phase1-baseline.md) is the Phase 1 baseline report (fresh pinned numbers, the four new probes, the P1 diagnostics wiring, verified verdicts and the loop guardrails); [`perf-phase9-closeout.md`](design/perf-phase9-closeout.md) is the campaign closeout — Phase 1 vs final numbers per slice, the PMU table with its measurement-environment caveat, and what deliberately did not move; [`canvas-seam.md`](design/canvas-seam.md) is the P18 Canvas seam design: the embedding contract for foreign drawing surfaces inside the tree (mode (a) sink commands now, mode (b) library texture later), the in-pass paint route, the "no change, no redraw" dirty rule, lifetime rules, and why Rive stays an app-level dependency; [`perf-scale-with-rows.md`](design/perf-scale-with-rows.md) holds the guibench 1 000 vs 3 000 row tables and the walks that no longer visit off-screen rows (ADR-123); [`benchmark-vs-qt.md`](design/benchmark-vs-qt.md) fixes the rules for the Tessera vs Qt size/performance/RAM/VRAM comparison (harness in [`tools/bench/`](../tools/bench/README.md)); [`cache-lines.md`](design/cache-lines.md) covers false sharing and the `ui::Node` locality layout; [`perf-735-baseline.md`](design/perf-735-baseline.md) has the measured probe rows; [`perf-adr-085-089-baseline.md`](design/perf-adr-085-089-baseline.md) is the Linux perf baseline and recipe for ADR-085 to ADR-089; [`perf-fusion-slice0.md`](design/perf-fusion-slice0.md) holds the hand-flattened guibench upper bound for node fusion (#1298 slice 0); [`perf-native-gpu/`](design/perf-native-gpu/README.md) keeps the dated native-Windows GPU comparison of Tessera, egui and gpui-kit with its driver and raw results, one row per optimization round; [`perf-reports/`](../perf-reports/README.md) keeps repeatable perf-counter and top-K reports across rounds; [`node-footprint.md`](design/node-footprint.md) is the per-node byte ledger of the guibench scene at 3 000 rows, the old engine's arena compaction and the ranked list of what is left; [`born-parked-rows.md`](design/born-parked-rows.md) is ranked item 1 of it, a `content-visibility: auto` row that starts outside the window never gets a style slot, layout node or retained node (ADR-125); [`node-cache-line-groups.md`](design/node-cache-line-groups.md) is the 64-byte-group rule for every per-node record, its compile-time and probe gate, and the records that are still above a line; [`hook-cost-ledger.md`](design/hook-cost-ledger.md) is the per-hook size and allocation ledger of the generated components and its gate (#1559)
- [`design/window-resize.md`](design/window-resize.md) — resize/DPI/lifecycle, declarative vs
  infrastructure, OS compliance, present-path hardening (`--msaa 4`, `--simulate-loss`);
  [`design/hal.md`](design/hal.md) — window/display/input/power/lifecycle abstraction;
  [`design/mobile-integration.md`](design/mobile-integration.md) — Android/iOS surface, input,
  IME, accessibility, lifecycle, and manifest/Info.plist declarations
- [`design/bridges.md`](design/bridges.md) — native-first bridge policy (JNI (Java Native Interface)/ObjC/Wasm/IPC)
- [`design/async.md`](design/async.md) — C++20 coroutines, executors, cancellation, no blocking; [`design/disk-saturation.md`](design/disk-saturation.md) — I/O lanes, bounded shutdown and disk-saturation responsiveness (#1859)
- [`design/diagnostics.md`](design/diagnostics.md) — logging, tracing, metrics, profiling,
  crash, capture
- [`design/error-boundaries.md`](design/error-boundaries.md) — routing classes, RTTI-free catch
  order, retry state machine, cleanup seam, not-caught list, test map
- [`design/compiler.md`](design/compiler.md) — JSX/TSX -> IR -> C++ pipeline; [`design/compiler-optimizations.md`](design/compiler-optimizations.md) inventories every compiler optimization and analysis by stage and names the gaps behind [ADR-097](../decisions/ADR-097-compiler-analysis-and-pass-pipeline.md); hooks as engine behaviors: [`design/behavior-hooks.md`](design/behavior-hooks.md)
- [`design/genui-spike.md`](design/genui-spike.md) — generative UI spike (#1566, ADR-122): in-process TSX pipeline timings, binary size, tessera-ui coverage, service channel, caches, limits, evaluator gaps; [`design/compiler-wasm.md`](design/compiler-wasm.md) — the compiler built to Wasm for the
  design-time preview (Emscripten target, `NODERAWFS`, the native-versus-Wasm IR parity gate); [`design/web-target.md`](design/web-target.md) — the web target HAL (#290: DOM input, rAF policy, host page)
- [`design/studio-page.md`](design/studio-page.md) — the hosted studio `index.html` (#392, #422, #431): React 19 + Vite chrome over the dock workspace, the React/engine boundary (React never renders the canvas), the old-URL redirect keeping `#p5=` links working, the gates that moved with the stack, and the three re-recorded P6 download budgets (#395 weighs all three Wasm modules).
- [`design/studio-workbench-dock.md`](design/studio-workbench-dock.md) — the studio dock (W4/W5, #516): pure model, flexlayout adapter, persistent panel hosts
- [`design/canvas-input-session.md`](design/canvas-input-session.md) — the persistent canvas session
  (#388): pointer events into one kept evaluation, `:hover`/`:active` through the stylesheet engine,
  one frame per change, the CSS-to-logical coordinate rule; [`design/canvas-text-input.md`](design/canvas-text-input.md) — typed text and IME (#601)
- [`design/studio-project-io.md`](design/studio-project-io.md) — the studio's zip container, project load/save and its shell wiring
  (`studio-zip.js`, STORE-only writer, DEFLATE reader, no dependency) and the path-confinement rule
  (`project-paths.js`): the two framework-independent pieces of #391, their named refusals, and what
  the React shell (#422) takes from them
- [`design/compiler-node-state.md`](design/compiler-node-state.md) — per-branch and per-item
  component instance state, keyed list item records, presence seam
- [`design/preview-dynamic-children.md`](design/preview-dynamic-children.md) — conditional and
  repeated children in the preview (#389): which state a branch reads, what supplies a `map`'s items,
  the bounded subset, why both branches build, and the item-key rule
- [`design/jsx-frontend.md`](design/jsx-frontend.md) — own JSX/TSX lexer/parser: slice plan, modes, diagnostics, spec gaps decided
- [`design/jsx-ir-lowering.md`](design/jsx-ir-lowering.md) — AST to IR lowering design: construct
  mapping, analysis pass, spans, bind ids, layout, tests, slices, open questions
- [`design/css-isolation.md`](design/css-isolation.md) — CSS isolation: `*.module.css` class scoping
- [`design/designer.md`](design/designer.md) — Wasm/WebGPU preview, IPC (inter-process communication), hot reload
- [`design/threading-and-memory.md`](design/threading-and-memory.md) — threads, ownership,
  allocators, GPU memory, shutdown; [`design/std-function-audit.md`](design/std-function-audit.md) — `std::function` hot/cold (#707); [`design/memory-pressure.md`](design/memory-pressure.md) — eviction order, OOM retry (#705)
- [`design/resources.md`](design/resources.md) — assets, caches, uploads, lifetime, hot reload; [`design/network-images.md`](design/network-images.md) — `https://` Image sources: fetch, memory/disk cache, revalidation, cancellation (#1300); [`design/image-decoders.md`](design/image-decoders.md) — open image decoder registry, framework limits, EXIF/ICC stages, animated sequences and the shared frame scheduler (#1791); [`design/cache-decisions.md`](design/cache-decisions.md) — shaped-run/pipeline caches measured, not built (#706); startup pipeline cache blob and pre-warm ([ADR-145](../decisions/ADR-145-startup-caches-across-launches.md))
- [`design/services/README.md`](design/services/README.md) — services docs index: the common service
  contract, i18n (internationalization), navigation, storage, and the platform modules
- [`design/services/common-contract.md`](design/services/common-contract.md) — section 1: the
  `Service`/`Result` contract, the async rules, and the AF1 start/stop shape that landed
- [`design/services/i18n.md`](design/services/i18n.md) — section 2: ICU, catalogs, locale negotiation,
  and the dirty mask a locale change produces (AF8)
- [`design/services/navigation.md`](design/services/navigation.md) — section 3: routes, stack and back
  priority, deep links, restore snapshots (issue #196)
- [`design/services/storage.md`](design/services/storage.md) — section 4: settings/documents/cache,
  atomic replace, durability, corruption fallback (AF7)
- [`design/services/platform-modules.md`](design/services/platform-modules.md) — sections 5, 6 and 8:
  networking, notifications, security and privacy rules
- [`design/services/background-and-lifecycle.md`](design/services/background-and-lifecycle.md) —
  section 7 and 11.4: suspend/resume, `TaskScope`, the layer-0 timer wake source (AF2)
- [`design/services/app-lifecycle-rulings.md`](design/services/app-lifecycle-rulings.md) — sections
  11-11.3: `Application`, ordered dispatch, the in-frame lookup mark, the start deadline (AF3)
- [`design/services/service-injection.md`](design/services/service-injection.md) — sections 11.5-11.6:
  `useService<T>()` in IR and codegen, and what the TSX half still needs (AF5)
- [`design/services/status-and-open-questions.md`](design/services/status-and-open-questions.md) —
  sections 9 and 10: implementation order and what is still open
- [`design/storage-module.md`](design/storage-module.md) — the `storage` module: the atomic-replace
  sequence, `Durability` and the per-platform fsync policy, the corruption fallback, cancellation and
  temp-file cleanup, and the `IoTaskExecutor` seam it runs on (ADR-050 AF7); the opt-in SQLite adapter is in [`design/storage-sqlite.md`](design/storage-sqlite.md) (#837)
- [`design/networking-module.md`](design/networking-module.md) — the `net` module: the
  fetch-shaped interface, named outcomes, redirects, the transport seam and `FakeNet`
  (issue #197)
- [`design/shell-module.md`](design/shell-module.md) — the `shell` module: the policy/back-end
  split, capability negotiation, the path rule, capability handles, and the Win32 back end (#450)- [`design/native-render-surfaces.md`](design/native-render-surfaces.md) — typed refs to native
  render surfaces drawn through the RHI: lifecycle, threading, dirty/idle rules (ADR-050 section 7); also [`design/viewer3d.md`](design/viewer3d.md), the glTF 3D viewer proposal (ADR-099: loader choice, additive RHI 1.27, composition, goldens, budgets, a11y, phased plan); [`design/stage/README.md`](design/stage/README.md), the Stage 3D scene component system design (ADR-126, a folder of parts: scene and elements, frame expressions and render pipeline, tiers and resources, runtime concerns, extensibility with the data and simulation layer, delivery and risks)
- [`design/service-resolve-benchmark.md`](design/service-resolve-benchmark.md) — measured cost of
  resolving app services (per call, per mount, cache effects, virtual vs static dispatch)
- [`design/observable.md`](design/observable.md) — `Observable<T>`: coalescing over
  `UpdateScheduler` (one notification per flush), the `const T&` delivery model, unsubscribe
  semantics, and the zero-allocation `set()` proof (ADR-050 section 6, AF4); TSX render read: [`observable-render-read.md`](design/observable-render-read.md); shims: [`router-shim.md`](design/router-shim.md), [`store-i18n-shims.md`](design/store-i18n-shims.md); ICU MessageFormat engine and the catalog-message IR read: [`message-format.md`](design/message-format.md)
- [`design/background-work.md`](design/background-work.md) — `TaskScope`'s structured cancellation
  (bounded children, deadline-bounded `close()`, cancellation while a child is suspended) and the
  layer-0 timer wake source (`TimerQueue` ordering, coalescing, and the pacer/timer park join), plus the OS job contract and headless host
  (ADR-050 section 5, AF2)
- [`design/app-framework-open-questions.md`](design/app-framework-open-questions.md) — proposed answers to ADR-050's open questions and the spec contradictions they fix; see also the [gap survey](design/appfw-gap-survey.md), [compute dataflow](design/compute-dataflow.md) (+ its [implementation-status note](design/compute-dataflow-status.md)), [frame handles](design/frame-handles.md), [heavy workloads](design/heavy-workloads.md) (the eight-gap map: simulation/replay, job graph, GPU interop, heavy memory, determinism, isolation, add-on ABI, stage profiling), [appfw vs GPUI](design/appfw-vs-gpui.md) (reference study, not normative)
- [`design/reference-equantic-ui.md`](design/reference-equantic-ui.md) — reference study of
  eQuantic.UI (C# web + native GPU engine): architecture, maturity, lessons, playground slice plan
- [`design/security.md`](design/security.md) — threat model, compiler/runtime/designer,
  supply chain, privacy
- [`design/testing.md`](design/testing.md) — test pyramid, determinism, goldens, CI; [`app-testing-tsx.md`](design/app-testing-tsx.md) framework adoption, JUnit, TSX/typed-locator app tests
- [`design/build-and-packaging.md`](design/build-and-packaging.md) — CMake, static linking,
  assets, notices, SBOM (software bill of materials), release
- [`design/component-library.md`](design/component-library.md) — tokens, accessible primitives, data grid, packaging, roadmap; [`library-farm-plan.md`](design/library-farm-plan.md) build order and parity gate; [`v1-widget-set.md`](design/v1-widget-set.md) V1 widget set decision note (#527, superseded by the built library); [`design/component-catalogue/`](design/component-catalogue/README.md) the Astryx component list and per-component named anatomy, mapped to Tessera (ADR-064)
- [`design/media-and-export.md`](design/media-and-export.md) — video/audio seams, printing, PDF,
  image/vector export; [`design/media-engine/`](design/media-engine/README.md) — engine design (independent `SourceSelectionPolicy` vs `PlaybackExecutionPolicy`), including the implemented runtime and provider seams in [`runtime.md`](design/media-engine/runtime.md), playback on Windows in [`windows.md`](design/media-engine/windows.md) and on Linux in [`linux.md`](design/media-engine/linux.md) and the shared frame-processor contract in [`frame-processors.md`](design/media-engine/frame-processors.md)

## 5. Guides

- [`guides/getting-started.md`](guides/getting-started.md) — build, run tests/demos, troubleshoot
- [`guides/consume.md`](guides/consume.md) — consume Tessera from another project: CMake package + components, FetchContent, vcpkg overlay port, Conan recipe, `tessera_add_app()`
- [`guides/project-generator.md`](guides/project-generator.md) — create/configure/build a project; name, icon and id of an app (replacing the default icon): [`guides/app-identity.md`](guides/app-identity.md)
- [`guides/developer-workflow.md`](guides/developer-workflow.md) — generated base vs developer
  class, `bind::` members, regeneration
- [`guides/real-gpu-ci.md`](guides/real-gpu-ci.md) — the real-GPU lane: a local script (not a GitHub workflow) that runs the window and Vulkan tests hosted CI skips
- [`guides/code-style.md`](guides/code-style.md) — style, file size, build-cache rules; [`guides/shared-build-box.md`](guides/shared-build-box.md) — the shared Linux build box: the `boxq` lease queue, rules for agents, lines for briefs, install
- [`guides/sx-to-stylesheet.md`](guides/sx-to-stylesheet.md) — porting MUI `sx`/emotion styles: dynamic values as CSS custom properties, `tessera sx-classify`, palette to theme token mapping, the project-wide `sx-classify --project` (ADR-113, ADR-114); [`guides/tailwind-and-sass.md`](guides/tailwind-and-sass.md) — Tailwind and Sass build output as ordinary stylesheets (ADR-058 class C): measured results, build setup, limits
- [`guides/tsx-port-helpers.md`](guides/tsx-port-helpers.md) — port project helper functions/utility modules: allowlisted pure calls, top-level constants, `use*` custom hooks as the workaround, native handlers plus developer C++ for the rest (ADR-128, #552)
- [`guides/testing.md`](guides/testing.md) — run/add tests, sanitizers, CI, triage; [`guides/sanitizers-msan-cfi.md`](guides/sanitizers-msan-cfi.md) — the by-hand MSan and CFI lanes; [`guides/testing-your-app.md`](guides/testing-your-app.md) — app-level test support (`tessera_testing`): service fakes, `tap`/`find`/`advance`, structural assertions; [`guides/android-lane.md`](guides/android-lane.md) — NDK cross-compile and emulator tests
- [`guides/chrome-parity.md`](guides/chrome-parity.md) — compare what the engine paints with Chrome for the same markup and stylesheet; [`guides/studio-keyboard.md`](guides/studio-keyboard.md) — the studio's keyboard model (F6, panel moves, separators, zen, presets)
- [`guides/packaging.md`](guides/packaging.md) — release checklist: gates, per-OS install/package, artifact names, manual signing/notarization; app installers (`tessera package`, issue #1863): [`specs/packaging-v1.md`](specs/packaging-v1.md), [`guides/app-packaging.md`](guides/app-packaging.md)
- [`guides/debugging.md`](guides/debugging.md) — validation, GPU tools, debugger pretty-printers, common failures
- [`guides/tunables.md`](guides/tunables.md) — expose a few buffer/runtime knobs to users
- [`guides/runtime-config-examples.md`](guides/runtime-config-examples.md) — worked `runtime` blocks per target with the resulting frame-cap behaviour
- [`guides/loading-matrix.md`](guides/loading-matrix.md) — choose startup/loading/auth/resource
  strategy by app profile
- [`guides/vendor-runtime-release.md`](guides/vendor-runtime-release.md) — vendor inference runtime release contract: `PauseAndRelease` (graph bypass, completion-based GPU release, session/context destruction, zero reported bytes), re-admission on `resume`, and ONNX Runtime / TensorRT / DirectML notes
- [`guides/deep-linking.md`](guides/deep-linking.md) — declare schemes/hosts/routes and test browser/file activation; [`guides/os-message-hooks.md`](guides/os-message-hooks.md) — typed OS events (`SystemEventBridge` cells) vs the non-portable raw per-window filter, and `native_handle()` guidance (#1849)
- [`guides/agent-automation.md`](guides/agent-automation.md) — use IDs/snapshots/actions/traces
  and audits from a coding agent, [`guides/preview-cli.md`](guides/preview-cli.md) (`tessera_preview`) and [`guides/dev-tool.md`](guides/dev-tool.md) (`tessera_dev`: a hot-reload session without a C++ build, and an app's dev binary with its own services)
- [`guides/running-tsx.md`](guides/running-tsx.md) — run TSX in process without a C++ build (`tessera_tsx`): scripted steps, deterministic `--json`, `--profile`, `--budget`/`--sandbox`
- [`tools/wiki/README.md`](../tools/wiki/README.md) — static React client for the GitHub Wiki (guides with examples; design docs stay here in the source repo), themed with a Tessera stylesheet
- [`tools/reference/instrument-mock/README.md`](../tools/reference/instrument-mock/README.md) — candidate "Device" theme and demo, ported to the Tessera TSX subset (#1884): a tactile hardware-instrument look, not the first-party design language (see [ADR-064](../decisions/ADR-064-astryx-style-component-system.md)), with a material token layer, a contrast report, tessera-gap tags, conservative port substitutions and the gaps found in the theme
- [`guides/custom-elements.md`](guides/custom-elements.md) — declare/implement/test a custom
  native element with shaders, 3D, input and reuse
- [`guides/writing-a-backend.md`](guides/writing-a-backend.md) — add a GPU backend: tiers and what
  each promises, the RHI members to implement, RHI version/`capabilities()`, shaders (including the
  opt-in `TESSERA_SHADER_CROSS` step), build wiring,
  running the suite, review checklist; [`guides/metal-on-windows-wsm.md`](guides/metal-on-windows-wsm.md) — optional, non-authoritative Metal debug loop through a WSM macOS guest
- [`guides/sample-apps.md`](guides/sample-apps.md) — templates and feature-coverage matrix
  (notes/dashboard/settings/3D/chat); [`guides/native-app.md`](guides/native-app.md) — building a complete native app (Notes): structure, workarounds, gap issues

## 6. Reference

- [`reference/glossary.md`](reference/glossary.md) — terms and abbreviations; React core coverage: [`reference/react-core-coverage.md`](reference/react-core-coverage.md) (measured on a 43-file port corpus: [`design/react-port-corpus-measurement.md`](design/react-port-corpus-measurement.md)); [`reference/chart-options-typed.md`](reference/chart-options-typed.md) — the typed chart options surface (groups, closed values, defaults, diagnostics) derived from the ApexCharts public API
- [`reference/open-questions.md`](reference/open-questions.md) — pointer to the per-area decision registers: [`../decisions/registers/README.md`](../decisions/registers/README.md), one living page per subsystem area with the ADRs in force (generated from metadata) and every `Open questions` entry moved from here (recorded decision, deferral trigger, and unblocking list); [`reference/ua-audit.md`](reference/ua-audit.md) — the user-agent audit (ADR-063, #606): every element against Chromium, fixed, open and named exceptions; [`reference/samples.md`](reference/samples.md) — what each sample shows, mapped to a React + Vite checklist (#607)

## 7. Reading orders

### New contributor

1. [Architecture overview](architecture/overview.md)
2. [Module map](architecture/module-map.md)
3. [App-completeness cross-check](architecture/app-completeness-cross-check-v1.md)
4. [Gap resolutions](architecture/app-completeness-gap-resolutions-v1.md)
5. [Getting started](guides/getting-started.md)
6. [Code style](guides/code-style.md)
7. [Developer workflow](guides/developer-workflow.md)
8. [Testing](guides/testing.md)

### Runtime / UI

1. [Stylesheet spec](specs/stylesheet-v1.md)
2. [Scene graph](design/scene-graph.md)
3. [UI model](design/ui-model.md)
4. [UI virtualization](specs/virtualization-v1.md)
5. [Layout](design/layout.md)
   - [Layout observation](design/layout-observation.md)
6. [Text](design/text.md)
7. [Animation](design/animation.md)
8. [Animation runtime](design/animation-runtime/README.md)
9. [Responsive](design/responsive.md)
10. [Accessibility](design/accessibility.md)
11. [Input handler](design/input.md)
12. [Game loop](design/game-loop.md)
13. [Dirty rendering](design/dirty-rendering.md)
14. [Performance & power](design/performance.md)
15. [Window resize & lifecycle](design/window-resize.md)
16. [OS events & foldables](specs/os-events-v1.md)
17. [HAL](design/hal.md)
18. [Mobile integration](design/mobile-integration.md)
19. [Async runtime](design/async.md)
20. [Diagnostics](design/diagnostics.md)
21. [Runtime config](specs/runtime-config-v1.md)
22. [Diagnostics config](specs/diagnostics-config-v1.md)
23. [Memory model](specs/memory-model-v1.md)
24. [Buffer config & tunables](specs/buffer-config-v1.md)
25. [Tunables guide](guides/tunables.md)
26. [Bridges](design/bridges.md)

### GPU rendering

1. [GPU docs index](design/gpu/README.md)
2. [RHI contract](design/gpu/rhi.md)
3. [Frame execution/sync](design/gpu/frames.md)
4. [Resources/memory](design/gpu/resources.md)
5. [Pipelines/shaders](design/gpu/pipelines.md)
6. [Backends/parity](design/gpu/backends.md)
7. [GPU testing](design/gpu/testing.md)

### Startup / loading / auth

1. [Startup & loading design](design/startup-and-loading.md)
2. [Startup API](specs/startup-api-v1.md)
3. [Window chrome & system bars](specs/window-chrome-v1.md)
4. [Resource lifecycle](specs/resource-lifecycle-v1.md)
5. [Error boundaries](specs/error-boundaries-v1.md)
6. [Deep linking](specs/deep-linking-v1.md)
7. [Loading strategy matrix](guides/loading-matrix.md)
8. [Resources & assets](design/resources.md)
9. [Async runtime](design/async.md)
10. [Performance & power](design/performance.md)
11. [Security](design/security.md)

### Custom native elements

1. [Custom elements spec](specs/custom-elements-v1.md)
2. [Custom elements guide](guides/custom-elements.md)
3. [IR](specs/ir-v1.md)
4. [Shader manifest](specs/shader-manifest-v1.md)
5. [Renderer](design/renderer.md)
6. [Input](design/input.md)
7. [Headless automation](specs/headless-automation-v1.md)

### App interaction

1. [Text editing](specs/text-editing-v1.md)
2. [Scroll and gestures](specs/scroll-and-gestures-v1.md)
3. [Animation](specs/animation-v1.md)
4. [Overlays and layers](specs/overlays-and-layers-v1.md)
5. [Forms and validation](specs/forms-and-validation-v1.md)
6. [Input](design/input.md)
7. [Text](design/text.md)

### App platform

1. [Navigation](specs/navigation-v1.md)
2. [State restoration](specs/state-restoration-v1.md)
3. [Platform shell](specs/platform-shell-v1.md)
4. [i18n](specs/i18n-v1.md)
5. [Accessibility](specs/accessibility-v1.md)
6. [Async data](specs/async-data-v1.md)
7. [Services](design/services/README.md)
   - [Common contract](design/services/common-contract.md)
   - [i18n](design/services/i18n.md)
   - [Navigation](design/services/navigation.md)
   - [Storage](design/services/storage.md)
   - [Platform modules](design/services/platform-modules.md)
   - [Background and lifecycle](design/services/background-and-lifecycle.md)
   - [Application lifecycle rulings](design/services/app-lifecycle-rulings.md)
   - [Service injection](design/services/service-injection.md)
   - [Status and open questions](design/services/status-and-open-questions.md)

### Production readiness

1. [Devtools protocol](specs/devtools-protocol-v1.md)
2. [Updates and distribution](specs/updates-and-distribution-v1.md)
3. [Crash reporting](specs/crash-reporting-v1.md)
4. [Component library](design/component-library.md)
5. [Sample apps](guides/sample-apps.md)
6. [Packaging](guides/packaging.md)

### Automation / observability

1. [Numeric automation IDs](specs/automation-ids-v1.md)
2. [Headless automation](specs/headless-automation-v1.md)
3. [Agent automation guide](guides/agent-automation.md)
4. [Lighthouse-style audits](specs/lighthouse-audit-v1.md)
5. [Diagnostics](design/diagnostics.md)
6. [Diagnostics config](specs/diagnostics-config-v1.md)
7. [Testing](guides/testing.md)

### Compiler / codegen

1. [Compiler](design/compiler.md)
2. [IR spec](specs/ir-v1.md)
3. [Component model](specs/component-model-v1.md)
4. [Project generator](guides/project-generator.md)
5. [Developer workflow](guides/developer-workflow.md)
6. [Testing](guides/testing.md)

### Platform / HAL

1. [HAL](design/hal.md)
2. [Window resize](design/window-resize.md)
3. [OS events](specs/os-events-v1.md)
4. [Runtime config](specs/runtime-config-v1.md)
5. [Async](design/async.md)
6. [Diagnostics](design/diagnostics.md)

### Design-time viewer

1. [Designer](design/designer.md)
2. [Designer studio](specs/designer-studio-v1.md)
3. [Designer protocol](specs/designer-protocol-v1.md)
4. [Compiler](design/compiler.md)
5. [IR](specs/ir-v1.md)
6. [Compiler diagnostics document](specs/compiler-diagnostics-v1.md)
6. [Renderer](design/renderer.md)
7. [Shader manifest](specs/shader-manifest-v1.md)
8. [Security](design/security.md)

## 8. Status

In the State column, B1, B2, and B3 are the phases of [Big Step B](../AGENTS.md#big-steps-group-work-dont-micro-step) (renderer core, runtime slice, window/swapchain/OS); C, D, E, and F are Big Steps C (compiler vertical slice), D (design-time preview), E (data-heavy UI), and F (production breadth), defined in the same AGENTS.md section. "Proposed" and "accepted" repeat the ADR status from the [ADR index](../decisions/README.md); "design only" means documentation exists and no code does. V1 is the first release scope described under Big Steps in AGENTS.md.

| Area | State |
|---|---|
| RHI + Vulkan batched 2D | B1 implemented; swapchain/present seam B3; device-loss status + one-shot recovery with generation guards (D7) landed; the windowed POC proves offscreen-4x resolve present (`--msaa 4`) and end-to-end loss recovery (`--simulate-loss`), and `present_hardening` covers 3 deterministic frames + 4x resolve + the loss cycle; render-side damage present loop proven (`begin_damaged`: 1 region / 3-26% area on small changes, pixel-identical to a same-sink full redraw, full-redraw fallback, idle renders nothing) |
| Anti-aliasing | B1 partial: SDF rounded rects + grayscale text coverage + analytic rounded-rect clip intersection with a scissor fast path; MSAA 4x implemented (opt-in; offscreen resolve bridge in the POC); no path AA for geometry edges |
| Vector paths (ThorVG, D1) | P1 implemented; `TESSERA_ENABLE_THORVG` defaults **ON** since [ADR-057](../decisions/ADR-057-vector-paths-thorvg-default-and-exit.md) (meson-only upstream so a CMake wrapper compiles pinned v1.1.3 sources; the Windows lane pins it OFF for its build budget): `rendering::PathRasterizer` + null backend, bounded `PathTextureCache` (rasterize -> RHI texture, D7-aware), static SVG decode into path geometry, embedded asset bundles generated by the host-side `cmake/embed_assets.cmake` script, scene-node vector painting (`PaintKind::Vector`) with GPU readback and a bit-exact CPU paint golden; next is codegen emission of vector payloads ([spike](design/thorvg-spike/README.md), [plan](design/rendering-production-plan.md)) |
| [Scene graph](reference/glossary.md) + events | B1 implemented; pointer boundary events, gesture arena, scroll offsets/clipping, node metadata (id/class/role/aria/automation), event bindings and the accessibility semantics snapshot landed |
| Box paint pass | B2 implemented: computed-style backgrounds/borders -> batched 2D, wired into `FramePipeline::paint_frame` when a frame is due, damage-clipped via the redraw plan, `overflow`/border-radius children clipped with rounded-rect clip intersection, text runs from `ui::PaintData` through `PaintSink::draw_text`/`TextRenderer` (D9), embedded vector assets from `PaintData::Vector` through `PaintSink::draw_vector` (D10), embedded raster images from `PaintData::Image` through `PaintSink::draw_image` (D12: stb_image decode, bounded decode/texture caches with D7 handling, authored-sRGB format rule, bit-exact CPU image golden) and linear gradients with rounded-clip and CPU/GPU parity (D13) — all with damage replay and deterministic CPU/GPU goldens ([design](design/paint-pass.md)) |
| Codegen path | B1 prototype retired: the ADR-040 generated base + developer class is the only output (see [workflow](guides/developer-workflow.md)) |
| JSX/TSX front end ([ADR-036](../decisions/ADR-036-own-jsx-frontend-and-react-like-model.md)) | C implemented through codegen: lexer, JSX/expression/type/module parser, native handlers, `bind::` pairing, Tier 1 rules, lowering (expressions, hooks/bindings, nodes, conditionals/loops, components/imports), IR writer/validator coverage and a C++ codegen CLI that emits the ADR-040 generated base and scaffolds the developer class, with a sample screen that compiles; remaining: state interpolation/regeneration and controlled input wiring ([design](design/jsx-ir-lowering.md), [workflow](guides/developer-workflow.md)) |
| Stylesheet engine | B2 implemented: tokenizer/parser, selectors and specificity, cascade and computed style with inheritance, `@layer`/media/`@supports`, keyframes, `var()` substitution with fallback and cycle detection, and the text-layer properties (`letter-spacing`, `word-spacing`, `text-transform`, `text-overflow`) ([ADR-016](../decisions/ADR-016-stylesheet-engine.md)) |
| old engine layout / text / glyph atlas | B2 implemented: the old engine adapter, FreeType/HarfBuzz shaping, glyph atlas and text batching; ICU segmentation is opt-in (`TESSERA_ICU_REDUCED_DATA`) and proven by the dedicated `icu-text` CI job in `.github/workflows/linux.yml` |
| Input handler | B2 implemented: normalized queue/coalescing with pointer kinds, per-pointer capture, focus/keyboard, wheel/text routing, Tab traversal, hover/active/`:focus-visible` and pointer over/out/enter/leave boundary events, per-tick `InputPump`, Windows touch/pen translation (WM_POINTER + WM_TOUCH), IME composition plumbing, bounded keyboard accelerator registry, gesture arena driven by the pump; Linux/Wayland touch, text editing and scrolling pending ([ADR-017](../decisions/ADR-017-input-and-fixed-step-runtime.md)) |
| Fixed-step loop | B2 implemented: accumulator, clock, `RuntimeLoop`, pacer ([ADR-017](../decisions/ADR-017-input-and-fixed-step-runtime.md)) |
| Dirty rendering + frame pacing | B2 implemented (dirty flags/damage/redraw plan/frame pipeline/pacer); B3 present landed on Win32/X11 (two frames in flight); the pacer follows a scripted cap/refresh/VRR rate change, platform refresh/VRR queries and present-path damage pending ([ADR-018](../decisions/ADR-018-dirty-rendering-and-frame-pacing.md)) |
| Power-aware idle/adaptive defaults | B2 partial: render-on-demand idle implemented; adaptive quality pending ([ADR-019](../decisions/ADR-019-power-aware-runtime.md)) |
| Window resize/DPI/lifecycle | B3 implemented on Windows/X11 (resize/DPI/focus/close, swapchain retirement); Wayland and macOS pending ([ADR-020](../decisions/ADR-020-window-resize-and-lifecycle.md)) |
| Async/await runtime | B2 partial: cancellation/executor/completion queue and lazy coroutine `Task` implemented; I/O executor pending ([ADR-021](../decisions/ADR-021-async-runtime.md)) |
| Diagnostics/profiling | B2 partial: per-frame counters implemented; tracing/profiling/crash pending ([ADR-022](../decisions/ADR-022-diagnostics-and-profiling.md)) |
| Static-link + license gates | Production gates implemented: dependency/notice allowlist checker, per-OS static-link allowlist, forbidden dynamic C++ runtime rule, Release static-runtime proof, full license texts + generated bundle, deterministic SPDX 2.3 SBOM, byte-reproducible CPack archives (SOURCE_DATE_EPOCH/TZ) shipping SHA256SUMS + RELEASE-NOTES with content and checksum validation, install/package gates on Linux, Windows and macOS, docs link/index/fence/size gate, pinned formatter version gate, fixtures and CI wiring ([plan](design/rendering-production-plan.md), [packaging](guides/packaging.md)) |
| OS events / foldables | B3 accepted 2026-11-13, not yet implemented ([ADR-023](../decisions/ADR-023-os-event-normalization-and-foldables.md)) |
| Compiler/IR/codegen | C implemented: IR model, JSON writer/validator, full lowering chain, `tessera_schema` intrinsic/style table, C++ codegen (static tree, hooks, handlers, refs/effects, event wiring, the ADR-040 generated base and developer-class scaffold) conditional branches and keyed-list templates (bounded, hash-first updates, stable ids), inline styles, and the `tessera_codegen` CLI with `--check`/`--write` regeneration; the generated sample compiles and a headless integration demo proves click -> state -> repaint with CPU goldens ([design](design/compiler.md), [demo](guides/developer-workflow.md)) |
| UI virtualization (list/grid) | B2/E proposed |
| Mobile integration (Android first) | design only |
| Memory model / bridge policy | proposed / [ADR-024](../decisions/ADR-024-native-first-boundaries.md) accepted |
| Buffer config / user tunables | B2/B3 proposed |
| Startup / loading / auth | design only; startup surface, chrome and Windows custom title bar specs proposed with owner decisions recorded (`startup-api-v1.md`, `window-chrome-v1.md`, [ADR-042](../decisions/ADR-042-jsx-startup-surface.md), [ADR-043](../decisions/ADR-043-launch-modes-and-state-reuse.md), [ADR-044](../decisions/ADR-044-system-window-chrome-in-v1.md)) |
| Resource lifecycle (lazy/preload/unload) | B2/F proposed |
| Error boundaries | C/F proposed ([ADR-025](../decisions/ADR-025-error-boundaries.md) accepted) |
| Deep links / external activation | F proposed ([ADR-026](../decisions/ADR-026-deep-links-and-external-activation.md) accepted) |
| Numeric automation IDs / headless | C proposed ([ADR-027](../decisions/ADR-027-agent-automation-and-audits.md) accepted) |
| Lighthouse-style audits | B2/F proposed ([ADR-027](../decisions/ADR-027-agent-automation-and-audits.md) accepted) |
| Custom native elements / 3D | B2/C/D proposed ([ADR-028](../decisions/ADR-028-custom-native-elements.md) accepted) |
| Text editing / forms | B2 implemented editing: grapheme-aware UTF-8 buffer, IME composition + preedit underline, caret/selection decoration, caret blink scheduling, bounded undo/redo with deterministic coalescing, and a HAL clipboard seam with cut/copy/paste (Win32 native, others documented); forms/validation model and bidi platform backends pending ([ADR-029](../decisions/ADR-029-interaction-completeness.md) accepted) |
| Scroll / gestures | B2 proposed ([ADR-029](../decisions/ADR-029-interaction-completeness.md) accepted) |
| Animation / overscroll | B2 runtime slice implemented; overscroll interaction design remains ([ADR-034](../decisions/ADR-034-interaction-and-overscroll-animation.md) accepted) |
| Overlays / layers | B2/C proposed ([ADR-029](../decisions/ADR-029-interaction-completeness.md) accepted) |
| Navigation / state restore | F proposed ([ADR-030](../decisions/ADR-030-app-platform-completeness.md) accepted) |
| Platform shell / i18n | F proposed ([ADR-030](../decisions/ADR-030-app-platform-completeness.md) accepted) |
| Accessibility | F partial: deterministic semantics snapshot (roles/names/states/actions from node metadata, hidden rules, focus) in `tessera_accessibility`; platform bridges (UIA/AT-SPI/NSAccessibility/Android) pending ([ADR-030](../decisions/ADR-030-app-platform-completeness.md) accepted) |
| Async data / offline | F proposed ([ADR-030](../decisions/ADR-030-app-platform-completeness.md) accepted) |
| Devtools / hot reload | C/D proposed ([ADR-031](../decisions/ADR-031-production-tooling-and-distribution.md) accepted) |
| Updates / signing / crash | F proposed ([ADR-031](../decisions/ADR-031-production-tooling-and-distribution.md) accepted) |
| Component library | after V1; proposed ([ADR-032](../decisions/ADR-032-bundled-component-library.md) accepted) |
| Samples / media / export | planned/deferred |
| Designer/Wasm | D proposed; hosted studio, data-driven skins, startup-phase preview and a `tessera-mcp` stdio adapter proposed with owner decisions recorded (`designer-studio-v1.md`, [ADR-045](../decisions/ADR-045-browser-hosted-studio.md)) |
| Packaging/release | F proposed |
| Pixel goldens on [lavapipe](reference/glossary.md)/software | B2 implemented: committed lavapipe (batched2d/dashboard/overlay/text/shapes, CSS animation/transition contact sheets under `tests/golden/gpu/animation/`) and CPU-canvas (rects/text/vector/image) baselines compared in CTest, plus the harness frame-capture baseline under `tests/golden/baseline/harness/` and the LiveCapsule baselines under `tests/golden/baseline/live_capsule/`; the Linux `icu-text` job proves the opt-in ICU engine ([`golden-tests-v1.md`](specs/golden-tests-v1.md), [`testing.md`](guides/testing.md)) |
