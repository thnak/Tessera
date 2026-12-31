// SPDX-License-Identifier: MIT

// A `Form` without `validateOnSubmit`: a submit needs every field touched, which leaving a field
// does (docs/specs/forms-and-validation-v1.md sections 1 and 2).

import { useState } from "tessera";
import { Field } from "tessera-ui/Field";
import { Form } from "tessera-ui/Form";

export function BlurForm() {
  const [sent, setSent] = useState<int>(0);
  return (
    <View>
      <Form initial={{ first: "", second: "two" }} onSubmit={() => setSent(sent + 1)}>
        <Field name="first" required={true}>
          <TextInput automationId="3301" />
        </Field>
        <Field name="second">
          <TextInput automationId="3302" />
        </Field>
        <button type="submit" automationId="3303">
          save
        </button>
      </Form>
      <Text automationId="3304">{`sent ${sent}`}</Text>
    </View>
  );
}
