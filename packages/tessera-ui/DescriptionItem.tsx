// SPDX-License-Identifier: MIT

// `DescriptionItem`, one term/detail row of `Descriptions`. `term` is the label text; the detail is
// the Children slot (a `Text`, a `Badge`, a `Link`...). Parts: `tdesc-item`, `tdesc-term`,
// `tdesc-detail`, from `descriptions.css`.
//
// Accessibility: `role="listitem"`; the term is read first, then the detail. Not focusable.

import { Children } from "tessera";

export type DescriptionItemProps = { term: string; children: Children };

export function DescriptionItem({ term, children }: DescriptionItemProps) {
  return (
    <View role="listitem" className="tdesc-item">
      <Text className="tdesc-term">{term}</Text>
      <View className="tdesc-detail">{children}</View>
    </View>
  );
}
