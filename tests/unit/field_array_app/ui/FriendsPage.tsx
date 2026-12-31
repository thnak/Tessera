// SPDX-License-Identifier: MIT

// The ADR-165 example: a list of plain values.

import { useState } from "tessera";
import { Field } from "tessera-ui/Field";
import { FieldArray } from "tessera-ui/FieldArray";
import { Form } from "tessera-ui/Form";

export function FriendsPage() {
  const [sent, setSent] = useState<int>(0);
  const [got, setGot] = useState<string>("");
  return (
    <View>
      <Form initial={{ friends: ["jared", "ian", "brent"] }} onSubmit={(data) => {
        setSent(sent + 1);
        setGot(data.friends.reduce((all, one) => `${all}${one},`, ""));
      }}>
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
        <button type="submit" automationId="4002">
          Submit
        </button>
      </Form>
      <Text automationId="4003">{`sent ${sent}`}</Text>
      <Text automationId="4004">{got}</Text>
    </View>
  );
}
