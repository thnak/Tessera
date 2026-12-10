// SPDX-License-Identifier: MIT

// `FileInput`, the file chooser field of the Instrument library (docs/specs/components/FileInput.md,
// ADR-064 tier 3). This is the **presentational shell**: a label, a description, a drop zone that
// shows the chosen file's name (or a placeholder), a clear button, a Spinner while `loading` and a
// status message. The file itself is **not** chosen here: the platform has no file picker and no
// file-drop events yet (#1247), so the zone only reports a press through `onBrowse` and the caller
// supplies `fileName` after it obtained a file through its own host capability. Until a picker
// service lands the component is blocked from being a working chooser (the spec, section 9).
//
// The caller owns the value: `fileName` is the display text, `onBrowse` the zone press (click, Enter,
// Space) and `onClear` the clear button; no callback carries a string (#1091). Parts: `tfin`,
// `tfin-label`, `tfin-description`, `tfin-zone`, `tfin-name`, `tfin-placeholder`, `tfin-clear`,
// `tfin-error` from `file-input.css`; the label carries the shared `field-label` part and the
// description and error `field-status`. State classes: `tfin-filled`/`tfin-empty`, `tfin-invalid`,
// `tfin-disabled`.
//
// Accessibility: the zone is one focusable `button` named "<label> <browseLabel>" with
// `aria-disabled`; the clear control is a separate `button` named `clearLabel` (never nested in the
// zone); the Spinner is a `progressbar` named "Loading"; the error is visible text. The upload glyph
// is `tabler:upload`, which the app imports with `tessera icons add`; an unimported name draws nothing
// and keeps its box (Icon.tsx).

import { Icon } from "./Icon";
import { Spinner } from "./Spinner";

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
  onBrowse,
  onClear,
}: FileInputProps) {
  return (
    <View className={`tfin ${fileName !== "" ? "tfin-filled" : "tfin-empty"} ${error !== "" ? "tfin-invalid" : "tfin-valid"} ${disabled ? "tfin-disabled" : "tfin-enabled"}`}>
      <Text part="field-label" className="tfin-label">{label}</Text>
      {description !== "" && (
        <Text part="field-status" className="tfin-description">{description}</Text>
      )}
      <View className="tfin-row">
        <View
          role="button"
          tabIndex={0}
          aria-label={`${label} ${browseLabel}`}
          aria-disabled={disabled || loading}
          className="tfin-zone"
          onClick={() => !disabled && !loading && onBrowse()}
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
    </View>
  );
}
