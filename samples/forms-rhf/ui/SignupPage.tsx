// SPDX-License-Identifier: MIT

// A sign-up form written the way a react-hook-form + zod app writes one (ADR-107, forms spec
// section 10.4). Nothing here is Tessera-specific: the compiler's forms shim lowers `useForm`,
// `register`, `handleSubmit`, `formState`, `reset`, `setValue`, `trigger`, `useWatch` and the zod
// schema onto the library `Form` and `Field`, so the generated C++ validates through the forms library and no JS runs.
//
// Run by `tests/unit/forms_rhf` under `tessera_testing`'s TestApp.

import { useForm, useWatch } from "react-hook-form";
import { zodResolver } from "@hookform/resolvers/zod";
import { z } from "zod";
import { useState } from "tessera";
import { Checkbox } from "tessera-ui/Checkbox";
import { HtmlSelect } from "tessera-ui/HtmlSelect";

const schema = z.object({
  name: z.string().min(2, "Name is too short"),
  email: z.string().email("Enter a valid email"),
  age: z.number().int().min(18, "Adults only"),
  role: z.enum (["admin", "member"]),
  password: z.string().min(8, "Use at least 8 characters"),
  confirm: z.string(),
  rating: z.number().min(0.5).max(5, "At most 5"),
  terms: z.boolean(),
  plan: z.enum (["free", "pro"]),
}).refine((d) => d.password === d.confirm, { message: "Passwords differ", path: ["confirm"] });

export function SignupPage() {
  const [saved, setSaved] = useState<string>("");
  const [total, setTotal] = useState<int>(0);
  const [summary, setSummary] = useState<string>("");
  const {
    register,
    handleSubmit,
    reset,
    setValue,
    trigger,
    control,
    formState: { errors, isDirty, isSubmitted, submitCount },
  } = useForm({
    resolver: zodResolver(schema),
    defaultValues: {
      name: "",
      email: "",
      age: 0,
      role: "member",
      password: "",
      confirm: "",
      rating: 1.5,
      terms: false,
      plan: "free",
    },
  });
  const plan = useWatch({ control, name: "plan" });
  const fill = () => {
    setValue("name", "Grace");
    setValue("age", 40);
    setValue("terms", true);
    setValue("plan", "pro");
  };
  const onSubmit = (data) => {
    setSaved(data.name);
    setSummary(`${data.rating}/${data.terms ? "yes" : "no"}/${data.plan}`);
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
        <input {...register("rating")} automationId="2007" />
        <input
          type="checkbox"
          {...register("terms", { required: "Accept the terms" })}
          automationId="2008"
        />
        <select {...register("plan")} aria-label="Plan">
          <option value="free">Free</option>
          <option value="pro">Pro</option>
        </select>
        <button type="button" automationId="2012" onClick={fill}>Fill</button>
        <button
          type="button"
          automationId="2013"
          onClick={() => {
            trigger();
          }}
        >
          Check
        </button>
        <button
          type="button"
          automationId="2014"
          onClick={() => reset({ name: "Loaded", age: 30 })}
        >
          Load
        </button>
        <button type="submit" automationId="2010">Save</button>
        <button type="button" automationId="2011" onClick={() => reset()}>Reset</button>
      </form>
      <Text automationId="2020">{saved}</Text>
      <Text automationId="2021">{total}</Text>
      <Text automationId="2022">{isDirty ? "dirty" : "clean"}</Text>
      <Text automationId="2023">{isSubmitted ? "submitted" : "pristine"}</Text>
      <Text automationId="2024">{submitCount}</Text>
      <Text automationId="2025">{summary}</Text>
      <Text automationId="2026">{plan}</Text>
    </View>
  );
}
