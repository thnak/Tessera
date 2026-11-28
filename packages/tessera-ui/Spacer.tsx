// SPDX-License-Identifier: MIT

// `Spacer`, flexible empty space (issue #1063): it grows to take the free space of its Stack, so
// the siblings after it sit at the far end. Presentational, with no accessible role.

export function Spacer() {
  return <View role="presentation" className="tspc"></View>;
}
