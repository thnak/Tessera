// SPDX-License-Identifier: MIT

// `Center`, the layout primitive that centres its content (ADR-064 item 3, the Layout family,
// docs/specs/components/Center.md). `axis` is `both` (default), `horizontal` or `vertical`; the
// content rides a `content` part so a theme can pad or cap it. It adds layout, not semantics.
// Parts: `tctr`, `tctr-<axis>`, `tctr-content`, from `center.css`.
//
// Accessibility: no role and no tab stop; children keep their own semantics.

import { Children } from "tessera";

export type CenterProps = { axis?: string; children: Children };

export function Center({ axis = "both", children }: CenterProps) {
  return (
    <View className={`tctr tctr-${axis}`}>
      <View part="content" className="tctr-content">{children}</View>
    </View>
  );
}
