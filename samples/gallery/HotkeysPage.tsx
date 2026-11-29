// SPDX-License-Identifier: MIT

// The hotkeys page (issue #1200): one `useHotkeys` chord and a counter it bumps. It exists for the
// browser acceptance of the behavior route on the web driver: scripts/ci/web_hotkey_browser.mjs
// presses Ctrl+S on `?page=hotkeys`, expects the counter to repaint the canvas and the page to
// cancel the browser's save dialog, and expects a chord nothing registered to be left alone.
import { useState } from "tessera";

export function HotkeysPage() {
  const [saves, setSaves] = useState<int>(0);
  const keys = useHotkeys({ chords: "ctrl+s", onTrigger: () => setSaves(saves + 1) });
  return (
    <View>
      <Text>Press Ctrl+S</Text>
      <Text>{saves}</Text>
    </View>
  );
}
