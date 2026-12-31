// SPDX-License-Identifier: MIT

// A row that owns a `Form`: the generated binding (controller, `Field`, text editor) lives in the
// per-item instance, which is the shape a `FieldArray` row has (ADR-165).

import { useState } from "tessera";
import { Field } from "tessera-ui/Field";
import { Form } from "tessera-ui/Form";

export function FormRow({ title }: { title: string }) {
  const [sent, setSent] = useState<int>(0);
  return (
    <View>
      <Text automationId="3200">{title}</Text>
      <Form
        initial={["name=seed"]}
        validate={() => {}}
        onSubmit={() => setSent(sent + 1)}
      >
        <Field name="name" required={true}>
          <TextInput automationId="3201" />
        </Field>
        <button type="submit" automationId="3202">
          save
        </button>
      </Form>
      <Text automationId="3203">{`sent ${sent}`}</Text>
    </View>
  );
}
