// SPDX-License-Identifier: MIT

// One row of a `FieldArray` (ADR-165). The front end wraps a row's element in it; its `Field`
// elements bind to the row's own form, which the generated binding looks up by `rowKey` in the
// array the owning component lends. Presentational, like `Form`.

import { Children } from "tessera";

export type FieldArrayRowProps = { name: string; rowKey: int; children: Children };

export function FieldArrayRow({ name, rowKey, children }: FieldArrayRowProps) {
  return <View className="field-array-row">{children}</View>;
}
