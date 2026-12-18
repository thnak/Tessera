# Platform decision register

One living entry point for platform decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `platform`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-020](../ADR-020-window-resize-and-lifecycle.md) — Window resize, DPI, and lifecycle separation — **Implemented** (amended by ADR-083, ADR-142, ADR-146).
- [ADR-023](../ADR-023-os-event-normalization-and-foldables.md) — OS event normalization and foldable metrics — **Implemented**.
- [ADR-026](../ADR-026-deep-links-and-external-activation.md) — Deep links and external activation — **Implemented**.
- [ADR-044](../ADR-044-system-window-chrome-in-v1.md) — Window chrome policy in V1: system by default, Windows client-side title bar opt-in — **Implemented**.
- [ADR-046](../ADR-046-web-target-for-demos.md) — Web (Wasm + WebGPU) as a secondary target for running apps in the browser — **Implemented** (amends ADR-002, ADR-024).
- [ADR-078](../ADR-078-secret-storage-platform-keystore.md) — Secret storage: a SecretStore over the platform keystore, no insecure fallback — **Implemented**.
- [ADR-119](../ADR-119-platform-and-hardware-capabilities.md) — Platform and hardware capabilities: compile-time platform and backend, detect-once runtime hardware dispatch, one capability registry, per-ISA build options, variant manifest — **Accepted**.
- [ADR-142](../ADR-142-process-platform-layer.md) — A process-level platform layer owns the event loop, displays, system events and OS services; `hal::Window` keeps only surface and input — **Accepted** (amends ADR-020, ADR-050).

### Proposed

- [ADR-073](../ADR-073-window-presets-in-project-config.md) — Window presets declared in tessera.json — **Proposed**.

### Superseded or withdrawn

- [ADR-010](../ADR-010-macos-via-moltenvk-deferred.md) — macOS through MoltenVK, deferred from V1 — **Superseded** (superseded by ADR-053).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the platform specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/design/window-resize.md`](../../docs/design/window-resize.md#6-open-questions)**

- **design/window-resize.md#1** — One `resizeMode=adaptive` default on every platform; debounce/recreate are runtime keys (`resizeDebounceMs`, `swapchainRecreateDelayMs`), not per-platform branches. _resolved; ADR-020 §4 says no component branches on the mode; runtime-config-v1 owns the knobs._
- **design/window-resize.md#2** — Already decided: fixed knobs `swapchainRecreateDelayMs=16` and `resizeDebounceMs=16` (0..1000 ms); no slow-GPU adaptive heuristic. _resolved; runtime-config-v1 defines both keys and defaults; `resizeMode=adaptive` already defers large/slow frames (ADR-020 §4)._
- **design/window-resize.md#3** — V1 desktop windows use zero insets plus the work area; no safe-area query exists until a mobile/macOS backend lands. _DEFERRED; Deferred trigger: the Android (Big Step F) or macOS (ADR-010) backend starts reporting cutout/notch insets into `WindowMetrics`._
- **design/window-resize.md#4** — Keep resize internal: apps react through styles/media queries and `WindowMetrics`; no public `onResize`/`ResizeObserver` until container queries ship. _resolved; ADR-020 §1 keeps the declarative layer on immutable metrics; an OS-cadence callback would leak platform behavior into components._ **Superseded:** [ADR-041](../ADR-041-layout-observation.md) (Accepted 2026-11-11) keeps OS events internal but adds a post-layout, per-tick `onSizeChange` observer and a layout read model ahead of container queries; see [`layout-observation.md`](../../docs/design/layout-observation.md). Implementation is staged in the design note; until the observer ships, apps still react through styles and `WindowMetrics`.
- ***design/window-resize.md#5** — Text rasterizes at the window's device scale and re-rasterizes on DPI change; scales quantize to 0.25 steps (1.0/1.25/1.5/2.0) with one atlas per scale. _resolved; ADR-020 §9 plus the golden scale matrix in antialiasing.md §7 and ADR-009; per-scale atlas keeps goldens deterministic._ Implemented as `ui/scale/render_scale.hpp` (`quantize_render_scale`, nearest with ties up, clamped, 1.5→2.0 has no 1.75 step) and `ui/text/scale_glyph_atlas.hpp` (one `GlyphAtlas` per ladder step, bounded at 4, no cross-scale reuse, per-step invalidation); tests `scale_quantize`/`scale_state`/`scale_atlas`/`text_renderer_scale`. `TextRenderer` now selects its atlas by ladder step and releases only the step it leaves (text.md §5).

**[`docs/design/mobile-integration.md`](../../docs/design/mobile-integration.md#7-status-and-open-questions)**

- **design/mobile-integration.md#1** — One path: a custom View/SurfaceView using onTouchEvent/onGenericMotionEvent/onKeyDown with ANativeWindow for Vulkan; NativeActivity/AInputQueue is not supported. _resolved; mobile-integration 3.2 requires one consistent path; IME (InputConnection) and accessibility (AccessibilityNodeProvider) already need a real View._
- **design/mobile-integration.md#2** — A custom InputConnection on the focused view is the V1 path; the off-screen EditText stays a documented fallback only and is not implemented. _resolved; mobile-integration 3.3 makes InputConnection primary and EditText a documented fallback; text-editing-v1 owns the IME semantics._
- **design/mobile-integration.md#3** — Expose the whole semantics tree via AccessibilityNodeProvider/ExploreByTouchHelper; charts get one summary node plus virtual children per data point, text exposes runs and selection. _resolved; accessibility-v1 requires explicit semantics for interactive/custom nodes (ADR-033 G-17..G-19) and non-visual fallbacks for custom elements._
- **design/mobile-integration.md#4** — Declare the full configChanges list and handle it in place by updating WindowMetrics, style environment and layout; process death still restores from the snapshot. _resolved; mobile-integration 3.7 makes configChanges a contract; ADR-020 normalizes resize/DPI in the HAL; state restoration covers process death._
- **design/mobile-integration.md#5** — Deferred: iOS follows Android, so no renderer choice in V1. Trigger: iOS backend start, then pick Metal via a new RHI backend unless MoltenVK proves Vulkan 1.3 parity. _DEFERRED; ADR-010 defers MoltenVK/macOS and excludes iOS; ADR-001/ADR-003 keep the backend choice behind the thin RHI._
- **design/mobile-integration.md#6** — Deferred until the iOS target is chosen. Trigger: iOS backend start, then implement UITextInput with marked text, selection, edit menu and UITextContentType autofill per text-editing-v1. _DEFERRED; Scope depends on the deferred iOS renderer/lifecycle decision (mobile-integration section 4); the semantics are already fixed by text-editing-v1._
- **design/mobile-integration.md#7** — Uniform rule: background stops the loop, releases surface/swapchain and cancels or checkpoints work; foreground resumes and restores. No background rendering anywhere. _resolved; mobile-integration 3.1/4.1 plus ADR-019 power-aware defaults; lifecycle normalization belongs to the HAL per ADR-020._
- **design/mobile-integration.md#8** — V1 ships an App Bundle with arm64-v8a first (per-ABI splits), 16 KB-aligned native libs, and a privacy manifest generated from the declared data list. _resolved; mobile-integration 3.7 requires 16 KB page compatibility and a data-safety declaration; packaging.md owns the package gate that enforces it._
- **design/mobile-integration.md#9** — Logic and state run on the deterministic headless harness (automation ids); surfaces, IME and accessibility use Espresso/UIAutomator emulator tests; XCUITest waits for iOS. _resolved; ADR-027 headless automation gives deterministic coverage; mobile-integration section 6 keeps OS-only behavior on device tests._
- **design/mobile-integration.md#10** — Deferred: store rules are external and change. Trigger: first Play Store submission, then add a review checklist covering declarations, permissions and the TalkBack/vendor accessibility review. _DEFERRED; Needs vendor policy input outside V1; ADR-033 gives external/platform decisions an explicit entry point instead of an open question._

**[`docs/specs/deep-linking-v1.md`](../../docs/specs/deep-linking-v1.md#10-open-questions)**

- **specs/deep-linking-v1.md#1** — existing for every profile in V1 (the schema default); newWindow is opt-in per app and requires multi-window support. _resolved; deep-linking-v1 sections 3 and 6 already default openIn=existing; focusing beats window sprawl for a single-document shell._
- **specs/deep-linking-v1.md#2** — Single-slot latest-wins pending activation, with identical normalized URLs deduped within 1 s; no queue in V1. _resolved; deep-linking-v1 sections 2 and 8 require a bounded policy; latest-wins stays deterministic and bounded under activation storms._
- **specs/deep-linking-v1.md#3** — No secrets or tokens in URLs: auth-required links stay pending and resume after login in the same process; cross-process code exchange is not in V1. _resolved; security.md section 6 and deep-linking sections 5/7 ban tokens in URLs; the pending activation already covers the auth delay._
- **specs/deep-linking-v1.md#4** — The generator emits assetlinks.json and apple-app-site-association templates for the declared hosts and ids into the build output; hosting and upload stay the app's job. _resolved; deep-linking-v1 section 4 requires declarations to match the schema; generator emission keeps one source of truth per ADR-014._
- **specs/deep-linking-v1.md#5** — Both come from one config: unpackaged builds get HKCU protocol/file-association entries and MSIX builds get uap:Protocol/FileTypeAssociation, with a parity test comparing them. _resolved; deep-linking-v1 section 4 lists both Windows forms and leaves emit-vs-check open; ADR-014 makes tessera.json the single source._
- **specs/deep-linking-v1.md#6** — Support the XDG contract only (.desktop with %u/%f, xdg-mime, update-desktop-database); no per-DE code, and DE-specific quirks are documented and best-effort. _resolved; deep-linking-v1 section 4 already specifies XDG registration; per-DE integration would need vendor decisions outside V1._
- **specs/deep-linking-v1.md#7** — Serve a neutral interstitial with an Open app button (user gesture, custom scheme) and Continue in browser; no UA sniffing, auto-launch or install detection. _resolved; deep-linking-v1 section 8 warns browsers may prompt and forbids assuming auto-launch; a user gesture is the only portable signal._
- **specs/deep-linking-v1.md#8** — Notification actions carry an opaque one-time token resolved locally, never secrets; payloads are validated and redacted like any external activation. _resolved; security.md section 6 and deep-linking section 7 treat notification payloads as untrusted, and section 5 forbids secrets in URLs._

**[`docs/specs/platform-shell-v1.md`](../../docs/specs/platform-shell-v1.md#10-deferredopen-questions)**

- **specs/platform-shell-v1.md#1** — Deferred: V1 ships text/plain only. Trigger: the first app needing file/URI clipboard, or a platform paste-permission prompt (macOS/Android 13), then add per-format capabilities and a prompt flow. _DEFERRED; platform-shell section 1 marks clipboard files/URI as later and ADR-033 defers rich/HTML clipboard; capabilities already return Unsupported._
- **specs/platform-shell-v1.md#2** — Global shortcuts are out of V1; app/menu shortcuts never override OS accessibility hotkeys, and reserved-key conflicts are startup diagnostics. _resolved; platform-shell section 1 marks global shortcuts later and G-15/Q-14 defers them; section 9.1 requires conflict diagnostics without stealing platform keys._
- **specs/platform-shell-v1.md#3** — Deferred: no tray in V1 (the action is hidden with an accessible reason). Trigger: a Linux app needs a status icon, then implement StatusNotifierItem over D-Bus, best-effort. _DEFERRED; G-15/Q-14 declares Linux tray best-effort and out of V1; section 9.1 hides unavailable capabilities instead of no-oping._
- **specs/platform-shell-v1.md#4** — Hold a security-scoped URL only for the operation lifetime: start/stop access in the HAL around the shell call, with no persisted bookmarks in V1. _resolved; platform-shell sections 5 and 9.1 already hold URLs only for the operation; ADR-020/ADR-024 keep the ObjC call at the HAL edge._
- **specs/platform-shell-v1.md#5** — Deferred: V1 drag payloads stay in-process. Trigger: cross-process file DnD is required, then add native promises (IStream/NSPasteboardItemDataProvider/XDND). _DEFERRED; G-15/Q-14 defers cross-process DnD; section 9.1 already caps file promises at 64 MiB/16 files for the in-process case._

**[`docs/specs/os-events-v1.md`](../../docs/specs/os-events-v1.md#13-open-questions)**

- **specs/os-events-v1.md#1** — already decided: section 10 - Windows foldables degrade to display topology plus DPI and orientation events (Display*/Dpi/Resize); no hinge events and no vendor assumption. _resolved; Section 10 desktop-foldable row and the compliance note; FoldInfo stays empty on Windows because there is no stable cross-vendor hinge API._
- **specs/os-events-v1.md#2** — Only DisplayManager.DisplayListener and onMultiWindowModeChanged are treated as stable; topology beyond Display*/MultiWindowChanged is best-effort and verified per OEM. _resolved; Section 7 tables list exactly those sources, and section 10 requires resize without restart, so no OEM-specific signal may become required._
- **specs/os-events-v1.md#3** — already decided: section 5 and section 10 - no Wayland fold or hinge protocol exists, so foldables degrade to output mode and scale changes and FoldInfo stays empty. _resolved; Section 5 says treat such hardware as output/mode/scale changes and the section 10 Linux foldable row says best-effort Display/Scale._
- **specs/os-events-v1.md#4** — already decided: section 8 - each external display or Stage Manager window is a separate scene, normalized as DisplayAdded/Removed plus MultiWindowChanged; never one window. _resolved; Section 8 rows for external display and multitasking plus the compliance note that says do not assume one window._
- **specs/os-events-v1.md#5** — One ladder ThermalState{Unknown,Nominal,Fair,Serious,Critical}; Android getCurrentThermalStatus and iOS thermalState map onto it, and Windows/Linux report Unknown without a source. _resolved; Sections 7 and 8 both map to ThermalStateChanged; the four-step ladder is the common Android/Apple subset that performance.md power policy can consume._
- **specs/os-events-v1.md#6** — No raw OS events in V1: the HAL normalizes everything and apps see WindowMetrics plus events; only a diagnostics tap may expose raw data, never a public capability. _resolved; ADR-023 and AGENTS non-negotiable 13 keep OS messages out of styles and components; a public raw path would leak platform ABI into apps._
