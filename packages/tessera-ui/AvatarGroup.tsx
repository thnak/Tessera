// SPDX-License-Identifier: MIT

// `AvatarGroup`, the overlapping-identity row of the Instrument library (docs/specs/components/AvatarGroup.md,
// catalogue docs/design/component-catalogue/content.md). The Children slot holds the `Avatar`s the owner
// chooses to show (a component cannot count or clip its children, so the owner passes the first `max` and
// the rest as `overflow`); when `overflow` is above zero a "+N" indicator follows them. Parts: `tavg`,
// `tavg-items`, `tavg-overflow` and `tavg-overflow-text`, from `avatar-group.css`.
//
// Accessibility: a `group` named by `label` ("Reviewers"); each Avatar keeps its own `img` name. The
// indicator is an `img` named "<N> <overflowLabel>" ("3 more"), so the hidden count is spoken, never
// only drawn. The group is not focusable.

import { Children } from "tessera";

export type AvatarGroupProps = {
  label: string;
  overflow?: int;
  overflowLabel?: string;
  children: Children;
};

export function AvatarGroup({
  label,
  overflow = 0,
  overflowLabel = "more",
  children,
}: AvatarGroupProps) {
  return (
    <View role="group" aria-label={label} className="tavg">
      <View className="tavg-items">{children}</View>
      {overflow > 0 && (
        <View role="img" aria-label={`${overflow} ${overflowLabel}`} className="tavg-overflow">
          <Text className="tavg-overflow-text">{`+${overflow}`}</Text>
        </View>
      )}
    </View>
  );
}
