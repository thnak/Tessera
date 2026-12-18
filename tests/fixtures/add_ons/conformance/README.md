# Add-on conformance fixture (ADR-082 slice 7)

This project is the reference package for the add-on conformance bar of
[ADR-082](../../../../decisions/ADR-082-add-on-packages-and-extension-api.md) section 5 and
[`docs/specs/extension-api-v1.md`](../../../../docs/specs/extension-api-v1.md). One add-on package,
`acme.conformance`, carries all three contributions a build-time add-on can make besides TSX:

| Contribution | Manifest / file | What it proves |
|---|---|---|
| Stylesheet | `packages/conformance/style/conformance.css` (`contributes.stylesheets`) | Add-on CSS is compiled with the application sheet, keeps its own `@layer acme-conformance`, and joins the cascade **before** the application's sheet (an equal key is won by the application, `ui/app.css`) |
| Service | `packages/conformance/ui/services.json` + `native/include/acme/conformance_service.hpp` + `native/conformance.cpp` | `useService<ConformanceService>()` in `ui/App.tsx` resolves the add-on's interface through the merged registry, the generated base checks `kServiceId`, and the native implementation runs |
| Element | `packages/conformance/ui/elements.json` + `ui/elements/ConformanceGauge.cpp` + `native/include/acme/conformance_gauge.hpp` | `elements.d.ts` is generated from the merged registry, and the native element attaches through `ElementSceneHost` with focus, semantics, events and an automation snapshot |

The application is tiny on purpose: `ui/App.tsx` renders a styled panel, a counter label, a Button
that calls the service's `pulse()` and an application override rule. The test executable
`add_on_conformance_tests` (ctest `add_on_conformance`) runs the real `tessera_codegen` CLI at build
time, compiles the generated component and links the add-on's native sources through
`tessera_apply_add_ons` (`cmake/TesseraAddOns.cmake`). It then checks the cascade geometry, the
service call, the generated typings, and the element's automation and accessibility behaviour on the
host-only deterministic stack (`tessera_testing`); no GPU, wall clock or network is used.

## How to run

Linux lane: the full CI build compiles all targets and runs `ctest --preset ci`; the conformance
binary is also in the Linux static-link allowlist check. Windows: the PR build lists
`add_on_conformance_tests` among its targets, runs it in the PR ctest filter, and checks it with
`scripts/check_static_link.py --os windows`; a push to `main` builds and runs the whole suite.

```bash
ctest --preset dev -R add_on_conformance --output-on-failure
```

## Accessibility notes

The fixture follows the ADR-032 item 4 bar for every interactive piece it contributes. Notes below
describe the fixture itself; an add-on that claims conformance documents the same fields for its
own components in its package documentation.

### Custom element `acme.ConformanceGauge`

- **Role, name and state.** Role `slider`; default accessible name `Conformance gauge` (the `label`
  prop replaces it, and `on_semantics` reports the value as a percentage text, e.g. `50%`). The
  description is `A gauge contributed by the acme.conformance add-on`. The scene node is focusable
  (`focusable: true`), so the accessibility tree carries the `Focusable` state; `Focused` follows
  the framework focus manager, not the element. States and actions are derived by the a11y builder
  from the role and focusability; the element does not publish extra ARIA states.
- **Actions and events.** Activating the element (pointer up, Enter or Space) emits the manifest's
  `select` event with the current `value` (0..1, bounds enforced by the host's prop validation). A
  non-activating event is ignored. Changing `value` or `label` through an update refreshes the
  semantics and snapshot on the next query.
- **Keyboard and focus.** The element is reachable by pointer focus and Tab traversal because the
  manifest declares `focusable` and `input: ["pointer", "key"]`; the scene bridge installs those
  input bindings and stamps the node's focusable flag from the manifest. Enter and Space activate
  it, matching the framework's Button activation keys. Focus painting is the framework's focus
  style, not element-drawn.
- **Disabled and read-only.** There is no `disabled` or `read-only` prop in the manifest. Parking
  the element through `ElementSceneHost` suppresses updates and input while it stays attached;
  a host-disabled instance (after a failed virtual call) answers with the manifest's seeded
  semantics and surfaces the host error in its snapshot instead of rendering a partial state.
- **Touch target.** The fixture button (`conformance-action`) gets `min-height: 44px` from the
  add-on stylesheet, meeting the 44 px pointer target floor. The gauge itself is a non-interactive
  visual/automation surface in this fixture; a production add-on that makes it directly tappable
  must give its own box at least the same floor.
- **Text scale.** No fixed `font-size` is set by the add-on stylesheet; the label uses the
  framework's text style, so the active text scale applies. The gauge reports its value as text
  through semantics rather than baking pixels into an image.
- **High contrast.** The engine has no `forced-colors` media feature; high contrast is a theme
  (role-token) mode. The add-on does not replace framework control tokens: the Button keeps the
  active theme's colours and focus ring. The panel's backdrop is decorative and carries no text.
- **Reduced motion.** `@media (prefers-reduced-motion: reduce)` sets `.conformance-panel {
  animation: none; }`; the fixture has no motion of its own, so the rule guards against future
  decorative animation and matches the reduced-motion path the framework resolves at cascade time.
- **Loading, empty and error.** The service call is synchronous and has no pending state, so there
  is no loading UI. A value of `0` is valid (empty is not a separate state; the default is `0`).
  Host validation rejects an out-of-range or wrong-typed prop with a named
  `TESSERA_ELEMENT_PROP_*` error and the element keeps its last valid state; an element exception
  disables it and is reported by the host rather than drawn as success.

### Application controls used with the add-on

- **`Pulse` Button (`automationId` 4103).** Framework Button semantics and keyboard activation
  come from the framework component; the add-on stylesheet contributes only `min-height: 44px`.
  It is enabled at rest, and its `automationId` lets an automation test locate it without reading
  generated internals.
- **Panel and counter text (4101, 4102).** Non-focusable presentation content; the counter carries
  its label as visible text, so the state after activation is readable by both sighted and
  assistive-technology users.

## Conformance statement

This package is the framework's reference fixture and satisfies the conformance set of
`docs/specs/extension-api-v1.md`: it builds on both the Windows and Linux lanes, passes the
link-graph check on both, ships an automation test for its visual contribution, and documents the
accessibility behaviour above. The framework keeps no list of third-party packages and owns none of
their code; passing is not a registry or endorsement.
