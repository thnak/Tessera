// SPDX-License-Identifier: MIT

// A theme switch that animates with a window-wide view transition: the click handler calls
// `startViewTransition` (ADR-151), so the new theme is revealed as a circle growing from the pointer
// instead of snapping. The class names are styled by the sheet in main.cpp.

import { useState } from "tessera";

export function ThemeSwitch() {
  const [dark, setDark] = useState<bool>(false);

  return (
    <View className={dark ? "page dark" : "page light"}>
      <Text className="title">{dark ? "Night" : "Day"}</Text>
      <Text className="hint">Click the button: the theme is revealed by a circle.</Text>
      <Button
        className="toggle"
        onClick={() => {
          startViewTransition(() => {
            setDark(!dark);
          }, {
            effect: "circle-reveal",
            origin: "pointer",
            duration: "slow",
            easing: "ease-in-out",
          });
        }}
      >
        Switch theme
      </Button>
    </View>
  );
}
