# navigator

A photo gallery whose route changes run as view transitions: `<Navigator effect="crossfade">`
([ADR-152](../../decisions/ADR-152-navigator-route-transitions.md)) sets the policy, `<Routes>` shows
the screen of the active route.

```text
navigator_demo --windowed          interactive window
navigator_demo --auto OUT_DIR      hidden window, scripted clicks; writes before/mid/after PNGs and fails
                                   unless the route changed and the middle frame shows both screens
```
