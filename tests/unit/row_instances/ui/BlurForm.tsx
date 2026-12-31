// SPDX-License-Identifier: MIT

// A `Form` whose submit validates fields nobody has touched
// (docs/specs/forms-and-validation-v1.md section 3).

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
