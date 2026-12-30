// SPDX-License-Identifier: MIT

// `FileInput`, the file chooser field of the Instrument library (docs/specs/components/FileInput.md,
// ADR-064 tier 3): a label, a description, a drop zone that shows the chosen file's name (or a
// placeholder), a clear button, a Spinner while `loading` and a status message. A press on the zone
// opens the operating system's file dialog (`useFileDialog`) and files dragged from the desktop can
// be dropped on it (`useDropTarget`); both report through `onFile`, so an app needs no C++.
//
// The caller owns the value: `onFile(path, name, index, count)` reports a chosen or dropped file and
// `fileName` is the display text. Without `multiple` only the first file is reported. `onBrowse` also
// runs on a press; `manual` leaves obtaining the file to the caller (no dialog, no drop). `onClear`
// is the clear button. Parts: `tfin`, `tfin-label`, `tfin-description`, `tfin-zone`, `tfin-name`,
// `tfin-placeholder`, `tfin-clear`, `tfin-error` from `file-input.css`; the label carries the shared
// `field-label` part and the description and error `field-status`. State classes:
// `tfin-filled`/`tfin-empty`, `tfin-invalid`, `tfin-disabled`, `tfin-over`.
//
// Accessibility: the zone is one focusable `button` named "<label> <browseLabel>" with
// `aria-disabled`, which is the keyboard way to what a drop does; the clear control is a separate
// `button` named `clearLabel` (never nested in the zone); the Spinner is a `progressbar` named
// "Loading"; the error is visible text. The upload glyph is `tabler:upload`, one of the icons the
// library ships (icons.references).

import { Icon } from "./Icon";
import { Spinner } from "./Spinner";
import { useDropTarget, useFileDialog, useRef, useState } from "tessera";

export type FileInputProps = {
  label: string;
  description?: string;
  fileName?: string;
  placeholder?: string;
  browseLabel?: string;
  clearLabel?: string;
  error?: string;
  loading?: boolean;
  disabled?: boolean;
  accept?: string;
  multiple?: boolean;
  manual?: boolean;
  onFile?: (path: string, name: string, index: int, count: int) => void;
  onFilesRejected?: (count: int) => void;
  onBrowse?: () => void;
  onClear?: () => void;
};

export function FileInput({
  label,
  description = "",
  fileName = "",
  placeholder = "Choose a file",
  browseLabel = "Browse",
  clearLabel = "Clear file",
  error = "",
  loading = false,
  disabled = false,
  accept = "",
  multiple = false,
  manual = false,
  onFile,
  onFilesRejected,
  onBrowse,
  onClear,
}: FileInputProps) {
  const zone = useRef<View>(null);
  const [browsing, setBrowsing] = useState<bool>(false);
  const dialog = useFileDialog({
    open: browsing,
    title: label,
    accept: accept,
    multiple: multiple,
    onFile: (path, name, index, count) => onFile(path, name, index, count),
    onClose: () => setBrowsing(false),
  });
  const drop = useDropTarget(zone, {
    disabled: disabled || loading || manual,
    accept: accept,
    onFile: (path, name, index, count) => {
      if (multiple || index === 0) {
        onFile(path, name, index, multiple ? count : 1);
      }
    },
    onFilesRejected: (count) => onFilesRejected(count),
  });

  return (
    <View className={`tfin ${fileName !== "" ? "tfin-filled" : "tfin-empty"} ${error !== "" ? "tfin-invalid" : "tfin-valid"} ${disabled ? "tfin-disabled" : "tfin-enabled"} ${drop.over ? "tfin-over" : "tfin-rest"}`}>
      <Text part="field-label" className="tfin-label">{label}</Text>
      {description !== "" && (
        <Text part="field-status" className="tfin-description">{description}</Text>
      )}
      <View className="tfin-row">
        <View
          ref={zone}
          role="button"
          tabIndex={0}
          aria-label={`${label} ${browseLabel}`}
          aria-disabled={disabled || loading}
          className="tfin-zone"
          onClick={() => {
            if (!disabled && !loading) {
              onBrowse();
              setBrowsing(!manual);
            }
          }}
        >
          <Icon name="tabler:upload" size="sm" />
          {fileName !== "" && <Text className="tfin-name">{fileName}</Text>}
          {fileName === "" && <Text className="tfin-placeholder">{placeholder}</Text>}
          {loading && <Spinner label="Loading" size="sm" />}
        </View>
        {fileName !== "" && !disabled && !loading && (
          <View
            role="button"
            tabIndex={0}
            aria-label={clearLabel}
            className="tfin-clear"
            onClick={() => onClear()}
          >
            <Text aria-hidden={true}>×</Text>
          </View>
        )}
      </View>
      {error !== "" && <Text part="field-status" className="tfin-error">{error}</Text>}
      {error === "" && dialog.failed && (
        <Text part="field-status" className="tfin-error">Could not choose a file</Text>
      )}
    </View>
  );
}
