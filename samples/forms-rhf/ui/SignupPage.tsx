// SPDX-License-Identifier: MIT

// A sign-up form written the way a react-hook-form + zod app writes one (ADR-107, forms spec
// section 10.4). Nothing here is Tessera-specific: the compiler's forms shim lowers `useForm`,
// `register`, `handleSubmit`, `formState`, `reset` and the zod schema onto the library `Form` and
// `Field`, so the generated C++ validates through the forms library and no JS runs.
//
// Run by `tests/unit/forms_rhf` under `tessera_testing`'s TestApp.

import { useForm } from "react-hook-form";
import { zodResolver } from "@hookform/resolvers/zod";
import { z } from "zod";
import { useState } from "tessera";

const schema = z
  .object({
    name: z.string().min(2, "Name is too short"),
    email: z.string().email("Enter a valid email"),
    age: z.number().int().min(18, "Adults only"),
    role: z.enum(["admin", "member"]),
    password: z.string().min(8, "Use at least 8 characters"),
    confirm: z.string(),
  })
  .refine((d) => d.password === d.confirm, { message: "Passwords differ", path: ["confirm"] });

export function SignupPage() {
  const [saved, setSaved] = useState<string>("");
  const [total, setTotal] = useState<int>(0);
  const {
    register,
    handleSubmit,
    reset,
    formState: { errors, isDirty, isSubmitted, submitCount },
  } = useForm({
    resolver: zodResolver(schema),
    defaultValues: { name: "", email: "", age: 0, role: "member", password: "", confirm: "" },
  });
  const onSubmit = (data) => {
    setSaved(data.name);
    setTotal(total + data.age);
    reset();
  };
  return (
    <View automationId="2000">
      <form onSubmit={handleSubmit(onSubmit)}>
        <input {...register("name")} automationId="2001" />
        {errors.name && <Text>{errors.name.message}</Text>}
        <input {...register("email")} automationId="2002" />
        <input {...register("age", { valueAsNumber: true })} automationId="2003" />
        <input {...register("role")} automationId="2004" />
        <input {...register("password")} automationId="2005" />
        <input {...register("confirm")} automationId="2006" />
        <button type="submit" automationId="2010">Save</button>
        <button type="button" automationId="2011" onClick={() => reset()}>Reset</button>
      </form>
      <Text automationId="2020">{saved}</Text>
      <Text automationId="2021">{total}</Text>
      <Text automationId="2022">{isDirty ? "dirty" : "clean"}</Text>
      <Text automationId="2023">{isSubmitted ? "submitted" : "pristine"}</Text>
      <Text automationId="2024">{submitCount}</Text>
    </View>
  );
}
