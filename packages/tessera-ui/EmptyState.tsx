// SPDX-License-Identifier: MIT

// `EmptyState`, the placeholder for a list or screen with nothing to show (issue #240, stage 1,
// ADR-047): an optional icon, a `title`, then the Children slot for the explanation and the
// call to action (a `Button`, a `Link`). Parts: `tes`, `tes-icon`, `tes-title` and `tes-body`, from
// `empty-state.css`, theme tokens only.
//
// Accessibility: a `status` region named by `title` (polite), so a list that becomes empty is
// announced once; the icon is decorative. `icon` is an `<set>:<name>` of the emitted icon set, empty
// for none.

import { Children } from "tessera";
import { Icon } from "./Icon";

export type EmptyStateProps = { title: string; icon?: string; children: Children };

export function EmptyState({ title, icon = "", children }: EmptyStateProps) {
  return (
    <View role="status" aria-label={title} className="tes">
      {icon !== "" && <View className="tes-icon"><Icon name={icon} /></View>}
      <Text className="tes-title">{title}</Text>
      <View className="tes-body">{children}</View>
    </View>
  );
}
