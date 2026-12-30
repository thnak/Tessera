// SPDX-License-Identifier: MIT

// `Dropzone`, the file drop area of the Instrument library (docs/specs/components/Dropzone.md): a
// dashed area that takes files dragged from the desktop (`useDropTarget`) and, on a press, opens the
// operating system's file dialog (`useFileDialog`). An app needs no C++: both report every file
// through `onFile(path, name, index, count)`, and files that `accept` or the platform refuses through
// `onFilesRejected(count)`.
//
// The caller owns the files: the component keeps no list. `index` runs from 0 to `count - 1`, so a
// handler that replaces a list starts over at `index === 0`. `disabled` takes neither a drop nor a
// press. `multiple` (default) lets the dialog choose several files; without it only the first file is
// reported. Parts: `tdzn`, `tdzn-area`, `tdzn-title`, `tdzn-description`, `tdzn-error` from
// `dropzone.css`. State classes: `tdzn-over`, `tdzn-invalid`, `tdzn-disabled`.
//
// Accessibility: the area is one focusable `button` named "<label> <browseLabel>" with
// `aria-disabled`, the keyboard way to what a drop does; the description and the error are visible
// text.

import { Icon } from "./Icon";
import { useDropTarget, useFileDialog, useRef, useState } from "tessera";

export type DropzoneProps = {
  label: string;
  description?: string;
  browseLabel?: string;
  overLabel?: string;
  accept?: string;
  multiple?: boolean;
  error?: string;
  disabled?: boolean;
  onFile?: (path: string, name: string, index: int, count: int) => void;
  onFilesRejected?: (count: int) => void;
};

export function Dropzone({
  label,
  description = "",
  browseLabel = "Browse files",
  overLabel = "Release to add",
  accept = "",
  multiple = true,
  error = "",
  disabled = false,
  onFile,
  onFilesRejected,
}: DropzoneProps) {
  const area = useRef<View>(null);
  const [browsing, setBrowsing] = useState<bool>(false);
  const dialog = useFileDialog({
    open: browsing,
    title: label,
    accept: accept,
    multiple: multiple,
    onFile: (path, name, index, count) => onFile(path, name, index, count),
    onClose: () => setBrowsing(false),
  });
  const drop = useDropTarget(area, {
    disabled: disabled,
    accept: accept,
    onFile: (path, name, index, count) => {
      if (multiple || index === 0) {
        onFile(path, name, index, multiple ? count : 1);
      }
    },
    onFilesRejected: (count) => onFilesRejected(count),
  });

  return (
    <View className={`tdzn ${error !== "" ? "tdzn-invalid" : "tdzn-valid"} ${disabled ? "tdzn-disabled" : "tdzn-enabled"} ${drop.over ? "tdzn-over" : "tdzn-rest"}`}>
      <View
        ref={area}
        role="button"
        tabIndex={0}
        aria-label={`${label} ${browseLabel}`}
        aria-disabled={disabled}
        className="tdzn-area"
        onClick={() => {
          if (!disabled) {
            setBrowsing(true);
          }
        }}
      >
        <Icon name="tabler:upload" size="lg" />
        <Text className="tdzn-title">{drop.over ? overLabel : label}</Text>
        {description !== "" && <Text className="tdzn-description">{description}</Text>}
        <Text className="tdzn-browse">{browseLabel}</Text>
      </View>
      {error !== "" && <Text part="field-status" className="tdzn-error">{error}</Text>}
      {error === "" && dialog.failed && (
        <Text part="field-status" className="tdzn-error">Could not choose a file</Text>
      )}
    </View>
  );
}
