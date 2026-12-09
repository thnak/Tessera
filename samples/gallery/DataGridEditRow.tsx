// SPDX-License-Identifier: MIT

// One row of the editable grid of the DataGrid gallery page (DataGridPage.tsx): cell navigation, an
// editable name cell (Enter or F2 swaps in a `TextInput` with the `tdg-editor` look, Enter commits,
// Escape cancels; a callback prop cannot carry a string, so the row holds the draft itself), a
// team cell and a score cell. The row keeps the committed name itself (a keyed row keeps its state). `flip` swaps the last two columns (the reorder demo of the header);
// the first column is pinned to the start. Scalar props only, so a caller can keep it in a list.

import { KeyEvent, TextChangeEvent, useEffect, useRef, useState } from "tessera";
import { DataGridNavRow } from "./DataGridNavRow";
import { DataGridCell } from "./DataGridCell";
import { DataGridNavCell } from "./DataGridNavCell";

export type DataGridEditRowProps = {
  id: int;
  initial: string;
  editing: boolean;
  flip: boolean;
  nameWidth: int;
  onBegin: (id: int) => void;
  onDone: () => void;
};

export function DataGridEditRow({
  id,
  initial,
  editing,
  flip,
  nameWidth,
  onBegin,
  onDone,
}: DataGridEditRowProps) {
  const [name, setName] = useState<string>(initial);
  const [draft, setDraft] = useState<string>(initial);
  const field = useRef<TextInput>(null);
  useEffect(() => {
    if (editing) {
      field.focus();
    }
  }, [editing]);
  return (
    <DataGridNavRow rowId={id} index={id - 1} label={name}>
      {!editing && (
        <DataGridNavCell
          width={nameWidth}
          pin="start"
          colIndex={1}
          label={`${name}, editable`}
          onActivate={() => onBegin(id)}
        >
          <Text>{name}</Text>
        </DataGridNavCell>
      )}
      {editing && (
        <DataGridCell width={nameWidth} pin="start" colIndex={1}>
          <TextInput
            ref={field}
            className="tdg-editor"
            aria-label="Name"
            value={draft}
            onChange={(e: TextChangeEvent) => setDraft(e.value)}
            onKeyDown={(e: KeyEvent) => {
              e.key === "Enter" && setName(draft);
              e.key === "Enter" && onDone();
              e.key === "Escape" && setDraft(name);
              e.key === "Escape" && onDone();
            }}
          />
        </DataGridCell>
      )}
      {!flip && (
        <DataGridNavCell colIndex={2} label={`Team of ${name}`}>
          <Text>{id === 2 || id === 4 || id === 6 ? "Compiler" : "Engine"}</Text>
        </DataGridNavCell>
      )}
      <DataGridNavCell width={96} align="end" colIndex={flip ? 2 : 3} label={`Score of ${name}`}>
        <Text>{100 - id * 9}</Text>
      </DataGridNavCell>
      {flip && (
        <DataGridNavCell colIndex={3} label={`Team of ${name}`}>
          <Text>{id === 2 || id === 4 || id === 6 ? "Compiler" : "Engine"}</Text>
        </DataGridNavCell>
      )}
    </DataGridNavRow>
  );
}
