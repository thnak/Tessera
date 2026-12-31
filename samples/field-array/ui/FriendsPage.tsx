// SPDX-License-Identifier: MIT

// A list of plain values written with `FieldArray` (ADR-165, decisions/ADR-165-field-arrays.md):
// rows are ordinary JSX, and the submit handler reads `data.friends`. Run by
// tests/unit/field_array_app under tessera_testing's TestApp.

import { useState } from "tessera";
import { Field } from "tessera-ui/Field";
import { FieldArray } from "tessera-ui/FieldArray";
import { Form } from "tessera-ui/Form";

export function FriendsPage() {
  const [sent, setSent] = useState<int>(0);
  const [got, setGot] = useState<string>("");
  const save = (data) => {
    setSent(sent + 1);
    setGot(data.friends.reduce((all, one) => `${all}${one},`, ""));
  };
  return (
    <View>
      <Form initial={{ friends: ["jared", "ian", "brent"] }} onSubmit={save}>
        <FieldArray name="friends">
          {(friends) => (
            <View automationId="4000">
              {friends.map((friend, index) => (
                <View key={friend.id}>
                  <Field name={`friends.${index}`} required={true}>
                    <TextInput automationId="4101" />
                  </Field>
                  <button type="button" automationId="4102" onClick={() => friends.remove(index)}>
                    -
                  </button>
                  <button
                    type="button"
                    automationId="4103"
                    onClick={() => friends.insert(index, "")}
                  >
                    +
                  </button>
                </View>
              ))}
              {friends.length === 0 && (
                <button type="button" automationId="4001" onClick={() => friends.append("")}>
                  Add a friend
                </button>
              )}
            </View>
          )}
        </FieldArray>
        <button type="submit" automationId="4002">Submit</button>
      </Form>
      <Text automationId="4003">{`sent ${sent}`}</Text>
      <Text automationId="4004">{got}</Text>
    </View>
  );
}
