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
  const [email, setEmail] = useState<string>("");
  const [bio, setBio] = useState<string>("");
  const [code, setCode] = useState<string>("");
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
        onChange={(value: string) => {
          setEdits(edits + 1);
          setEmail(value);
        }}
      />
      <TextField label="Disabled" defaultValue="Unavailable" disabled={true} />
      <TextAreaField
        label="Bio"
        defaultValue="Wrote the first program."
        rows={3}
        onFocus={() => setEdits(edits + 1)}
        onBlur={() => setEdits(edits + 1)}
        onChange={(value: string) => {
          setEdits(edits + 1);
          setBio(value);
        }}
      />
      <TextField
        label="Code"
        controlled
        value={code}
        helper="Up to four characters."
        onChange={(value: string) => {
          const next: string = value;
          if (next.slice(4, 5) === "") setCode(next);
        }}
      />
      <View role="button" tabIndex={0} aria-label="Clear code" onClick={() => setCode("")}>
        <Text className="g-note">Clear code</Text>
      </View>
      <List label="Recent files">
        <ListItem selected={true}><Text>Notes.md</Text></ListItem>
        <ListItem><Text>Budget.csv</Text></ListItem>
        <ListItem><Text>Slides.pdf</Text></ListItem>
      </List>
      <Text className="g-note">Edited {edits}</Text>
      {email !== "" && <Text className="g-note">{`Email: ${email}`}</Text>}
      {bio !== "" && <Text className="g-note">{`Bio: ${bio}`}</Text>}
    </View>
  );
}
