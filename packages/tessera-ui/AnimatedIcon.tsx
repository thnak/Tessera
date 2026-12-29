// SPDX-License-Identifier: MIT

// `AnimatedIcon`, an icon that draws itself or keeps moving (docs/specs/components/AnimatedIcon.md).
// It draws one icon of the emitted animated set (`icons/AnimatedIconGlyph.tsx`, produced by
// `tessera icons add` from SVG SMIL animations) by `<set>:<name>`; `icons/animated-icons.css` holds
// the keyframes, so the sheet must be loaded with `icon.css`. The animation starts when the icon is
// mounted, runs on the animation runtime (it pauses when hidden and a finished one presents
// nothing), and under `prefers-reduced-motion` shows its end state. Size and `currentColor` work as
// for `Icon`. An unknown name draws nothing and keeps its box.
//
// Accessibility: as `Icon`: with a `label` it is an `img` of that name, without one it is
// `presentation` and hidden.

import { AnimatedIconGlyph } from "./icons/AnimatedIconGlyph";

export type AnimatedIconProps = { name: string; label?: string; size?: string };

export function AnimatedIcon({ name, label = "", size = "md" }: AnimatedIconProps) {
  return (
    <View className={`ticon ticon-${size} ticon-fixed`}>
      {label !== "" && (
        <View role="img" aria-label={label} className="ticon-box">
          <AnimatedIconGlyph name={name} />
        </View>
      )}
      {label === "" && (
        <View role="presentation" aria-hidden={true} className="ticon-box">
          <AnimatedIconGlyph name={name} />
        </View>
      )}
    </View>
  );
}
