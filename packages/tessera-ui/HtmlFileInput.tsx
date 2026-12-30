// SPDX-License-Identifier: MIT

// `HtmlFileInput`, what `input type="file"` lowers onto (html-aliases.md section 3.8, #1133): the
// library `FileInput` with `manual`. There is no `FileList` in a component, so `value` is the file
// name to show, `onClick` runs the app's own picker and `onChange` reports the clear control with
// `""`. An app that wants the built-in dialog and drop uses `FileInput` and its `onFile`.

import { FileInput } from "./FileInput";

export type HtmlFileInputProps = {
  label: string;
  value?: string;
  disabled?: boolean;
  onBrowse?: () => void;
  onChange?: (value: string) => void;
};

export function HtmlFileInput({
  label,
  value = "",
  disabled = false,
  onBrowse,
  onChange,
}: HtmlFileInputProps) {
  return (
    <FileInput
      label={label}
      fileName={value}
      disabled={disabled}
      manual={true}
      onBrowse={() => onBrowse()}
      onClear={() => onChange("")}
    />
  );
}
