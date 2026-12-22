# photo-viewer

Issue #1861: a photo viewer whose photo sits in a `zoomable` `Scroll` (pinch and double-tap zoom about
the fingers, drag to pan) and whose caption strip takes `onSwipe`, with two buttons as the
non-gesture equivalent. The swipe is on the strip and not on the photo, because a swipe over a zoomed
photo is a pan. The zoom stays when the photo changes. Driven headless by `photo_viewer` (ctest).
