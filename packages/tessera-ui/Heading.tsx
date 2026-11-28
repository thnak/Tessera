// SPDX-License-Identifier: MIT

// `Heading`, the section title of the Instrument library (issue #1063, docs/design/v1-widget-set.md
// section 2). A `heading` that reports its `aria-level` (1 to 3 are styled: page title, section,
// sub-section; the default is 2). The look is `layout.css`, theme tokens only.

import { Children } from "tessera";

export type HeadingProps = { level?: int; children: Children };

export function Heading({ level = 2, children }: HeadingProps) {
  return (
    <View role="heading" aria-level={level} className={`thd thd-${level}`}>{children}</View>
  );
}
