// SPDX-License-Identifier: MIT

// A list of records with a secret column, with reset (ADR-165).

import { useState } from "tessera";
import { Field } from "tessera-ui/Field";
import { FieldArray } from "tessera-ui/FieldArray";
import { Form } from "tessera-ui/Form";

export function AccountsPage() {
  const [sent, setSent] = useState<int>(0);
  return (
    <View>
      <Form
        initial={{ accounts: [{ user: "ann", pass: "hunter2" }, { user: "bo", pass: "" }] }}
        onSubmit={() => setSent(sent + 1)}
      >
        <FieldArray name="accounts">
          {(accounts) => (
            <View automationId="5000">
              {accounts.map((account, index) => (
                <View key={account.id}>
                  <Field name={`accounts.${index}.user`}>
                    <TextInput automationId="5101" />
                  </Field>
                  <Field name={`accounts.${index}.pass`} required={true}>
                    <TextInput automationId="5102" secure={true} />
                  </Field>
                  <button type="button" automationId="5103" onClick={() => accounts.remove(index)}>
                    -
                  </button>
                </View>
              ))}
              <button
                type="button"
                automationId="5001"
                onClick={() => accounts.append({ pass: "p", user: "new" })}
              >
                Add
              </button>
            </View>
          )}
        </FieldArray>
        <button type="submit" automationId="5002">
          Submit
        </button>
        <button type="reset" automationId="5004">
          Reset
        </button>
      </Form>
      <Text automationId="5003">{`sent ${sent}`}</Text>
    </View>
  );
}
