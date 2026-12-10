// SPDX-License-Identifier: MIT

// `TabBarMoreList`, the page behind the "More" tab of a tab bar (ADR-064 item 3, family Navigation,
// lab package, docs/specs/components/TabBarMoreList.md): a titled column of the destinations that do
// not fit in the bar, each a `TabBarMoreItem` (TabBarMoreItem.tsx) in the Children slot. It is a
// `BottomNavigation`'s overflow list: the bar shows the first destinations plus a "More" item, and
// selecting that item shows this list. It owns no state: the caller keeps the selected item. Parts:
// `ttbm`, `ttbm-title` and `ttbm-list`, from `tab-bar-more-list.css`.
//
// Accessibility: `role="navigation"` named by the required `label`, with the `title` (empty hides
// it) as a level 2 heading; the items are Tab stops in order.

import { Children } from "tessera";

export type TabBarMoreListProps = { label: string; title?: string; children: Children };

export function TabBarMoreList({ label, title = "More", children }: TabBarMoreListProps) {
  return (
    <View role="navigation" aria-label={label} className="ttbm">
      {title !== "" && (
        <View role="heading" aria-level={2} className="ttbm-title"><Text>{title}</Text></View>
      )}
      <View className="ttbm-list">{children}</View>
    </View>
  );
}
