// SPDX-License-Identifier: MIT

// `HtmlFileInput`, what `input type="file"` lowers onto (html-aliases.md section 3.8, #1133): the
// library `FileInput`. There is no `FileList` in a component and no built-in picker (FileInput.md
// section 9), so `value` is the file name to show, `onClick` runs the app's own picker (for example
// over `ShellService::open_file`) and `onChange` reports the clear control with `""`.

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
      onBrowse={() => onBrowse()}
      onClear={() => onChange("")}
    />
  );
}
