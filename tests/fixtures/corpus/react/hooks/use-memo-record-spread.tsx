// SPDX-License-Identifier: MIT

// Corpus fixture: a block-body `useMemo` that builds a record copy with a spread (issue #1533),
// then a setter takes the memo local.

import { useMemo, useState } from "react";

type Form = { first: string; last: string };

export function MemoSpread() {
  const [form, setForm] = useState<Form>({ first: "", last: "" });
  const next = useMemo(() => {
    const copy = { ...form, first: "x" };
    return copy;
  }, [form]);
  const apply = () => { setForm(next); };
  return <View onClick={apply}><Text>{form.first}</Text></View>;
}
