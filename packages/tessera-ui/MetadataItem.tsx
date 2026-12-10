// SPDX-License-Identifier: MIT

// `MetadataItem`, one label/value row of `MetadataList` (MetadataList.tsx). `label` is the muted
// name; the value is the Children slot (a `Text`, a `Badge`, a `Link`...). Parts: `tml-item`,
// `tml-label`, `tml-value`, from `metadata-list.css`.
//
// Accessibility: `role="listitem"`; the label is read first, then the value. Not focusable.

import { Children } from "tessera";

export type MetadataItemProps = { label: string; children: Children };

export function MetadataItem({ label, children }: MetadataItemProps) {
  return (
    <View role="listitem" className="tml-item">
      <Text className="tml-label">{label}</Text>
      <View className="tml-value">{children}</View>
    </View>
  );
}
