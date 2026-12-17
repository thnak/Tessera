// SPDX-License-Identifier: MIT

// `AspectRatio`, the tier-1 layout primitive (ADR-064 item 3, docs/specs/components/AspectRatio.md):
// a container that keeps one width-to-height ratio, so a media box or a card does not jump as its
// content settles. The ratio is a unitless number (`16 / 9` is `1.7778`); the engine's
// `aspect-ratio` style (docs/design/layout.md) does the work, so the component is one box with an
// inline style and the caller's children at a centred content part.
//
// Accessibility: the box has no role of its own; it is a layout container, and its children keep
// their own semantics.

import { Children } from "tessera";

export type AspectRatioProps = {
  // width / height, unitless: 1.7778 for 16:9, 1 for a square.
  ratio?: double;
  children: Children;
};

export function AspectRatio({ ratio = 1, children }: AspectRatioProps) {
  return (
    <View className="tar" style={{ aspectRatio: ratio, flexGrow: 0 }}>
      <View part="content" className="tar-content">{children}</View>
    </View>
  );
}
