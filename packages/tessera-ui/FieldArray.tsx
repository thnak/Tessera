// SPDX-License-Identifier: MIT

// `FieldArray`, a list of form rows (ADR-165). The author writes a render function; the front end
// turns the body of its `.map` into a row component and passes what remains as the content, with
// the row keys in `rows`. This component is presentational: the generated binding of the component
// that owns it holds the `tessera::ui::forms::FieldArray` model, built from `columns` and `seed`.

import { Children } from "tessera";

// `columns` are the field names of one row, `seed` the initial cells as `row.column=value`, `rows`
// the row keys in order, `maxRows` the cap of the model and `data` the state the submit handler
// reads the values from.
export type FieldArrayProps = {
  name: string;
  columns?: string[];
  seed?: string[];
  rows?: int[];
  maxRows?: int;
  data?: string;
  children: Children;
};

export function FieldArray({
  name,
  columns = [],
  seed = [],
  rows = [],
  maxRows = 64,
  data = "",
  children,
}: FieldArrayProps) {
  return <View className="field-array">{children}</View>;
}
