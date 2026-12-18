// SPDX-License-Identifier: MIT

// The inputs gallery page (issue #240, ADR-047 item 10): TextField, TextAreaField, List and
// ListItem. The page counts the edits its fields report, so the payload-free callback
// contract the library documents is the one the golden and the runtime test exercise. The host
// switches theme, density and direction; the page holds no appearance logic.

import { useState } from "tessera";
import { TextField } from "./TextField";
import { TextAreaField } from "./TextAreaField";
import { List } from "./List";
import { ListItem } from "./ListItem";

export function InputsPage() {
  const [edits, setEdits] = useState<int>(0);
  return (
    <View className="g-page">
      <Text className="g-title">TextField, TextAreaField, List</Text>
      <TextField
        label="Display name"
        defaultValue="Ada Lovelace"
        helper="Shown on your profile."
        required={true}
        onFocus={() => setEdits(edits + 1)}
        onBlur={() => setEdits(edits + 1)}
        onChange={() => setEdits(edits + 1)}
      />
      <TextField
        label="Email"
        defaultValue="ada@analytical"
        error="Enter a full address."
        onChange={() => setEdits(edits + 1)}
      />
      <TextField label="Disabled" defaultValue="Unavailable" disabled={true} />
      <TextAreaField
        label="Bio"
        defaultValue="Wrote the first program."
        rows={3}
        onFocus={() => setEdits(edits + 1)}
        onBlur={() => setEdits(edits + 1)}
        onChange={() => setEdits(edits + 1)}
      />
      <List label="Recent files">
        <ListItem selected={true}><Text>Notes.md</Text></ListItem>
        <ListItem><Text>Budget.csv</Text></ListItem>
        <ListItem><Text>Slides.pdf</Text></ListItem>
      </List>
      <Text className="g-note">Edited {edits}</Text>
    </View>
  );
}
