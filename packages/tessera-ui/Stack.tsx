// SPDX-License-Identifier: MIT

// `Stack`, a flex container with a token gap (issue #1063). `direction` is "column" (default) or
// "row"; `gap` is "none", "sm", "md" (default) or "lg" (space tokens 1, 2, 3 and 4); `align` is
// "start", "center" or "stretch" (default) on the cross axis. Presentational: it adds layout, not
// semantics. The look is `layout.css`.

import { Children } from "tessera";

export type StackProps = {
  direction?: string;
  gap?: string;
  align?: string;
  children: Children;
};

export function Stack({
  direction = "column",
  gap = "md",
  align = "stretch",
  children,
}: StackProps) {
  return (
    <View className={`tstk tstk-${direction} tstk-gap-${gap} tstk-align-${align}`}>{children}</View>
  );
}
