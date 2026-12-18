// SPDX-License-Identifier: MIT

// `PowerSearchEditor`, the typed filter editor of a `PowerSearch` (PowerSearch.tsx,
// docs/specs/components/PowerSearch.md): a presentational `group` with the field, operator and
// value pickers, the value input, and Save/Cancel. Picker callbacks report the 0-based index of
// the chosen suggestion, which the owner reads from its `fields`/`operators`/`values` lists; the
// value input forwards its `TextChangeEvent`. It renders once in the inline overlay (popup) and
// once inline in the sheet.

import { TextChangeEvent } from "tessera";

export type PowerSearchEditorProps = {
  label: string;
  fields?: string[];
  operators?: string[];
  values?: string[];
  field?: string;
  op?: string;
  value?: string;
  disabled?: boolean;
  saveLabel?: string;
  cancelLabel?: string;
  onPickField?: (index: int) => void;
  onPickOperator?: (index: int) => void;
  onPickValue?: (index: int) => void;
  onValueChange?: (e: TextChangeEvent) => void;
  onSave?: () => void;
  onCancel?: () => void;
};

export function PowerSearchEditor({
  label,
  fields = [],
  operators = [],
  values = [],
  field = "",
  op = "",
  value = "",
  disabled = false,
  saveLabel = "Apply",
  cancelLabel = "Cancel",
  onPickField,
  onPickOperator,
  onPickValue,
  onValueChange,
  onSave,
  onCancel,
}: PowerSearchEditorProps) {
  return (
    <View role="group" aria-label={label + " filter editor"} className="tps-editor">
      <View className="tps-editor-row">
        <Text className="tps-editor-label">Field</Text>
        <View className="tps-editor-options">
          {fields.map((name, i) => (
            <View
              key={name}
              role="button"
              tabIndex={0}
              aria-label={"Field " + name}
              aria-pressed={field === name}
              aria-disabled={disabled}
              className={`tps-editor-opt ${field === name ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
              onClick={() => !disabled && onPickField && onPickField(i)}
            >
              <Text>{name}</Text>
            </View>
          ))}
        </View>
      </View>
      <View className="tps-editor-row">
        <Text className="tps-editor-label">Operator</Text>
        <View className="tps-editor-options">
          {operators.map((name, i) => (
            <View
              key={name}
              role="button"
              tabIndex={0}
              aria-label={"Operator " + name}
              aria-pressed={op === name}
              aria-disabled={disabled}
              className={`tps-editor-opt ${op === name ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
              onClick={() => !disabled && onPickOperator && onPickOperator(i)}
            >
              <Text>{name}</Text>
            </View>
          ))}
        </View>
      </View>
      <View className="tps-editor-row">
        <Text className="tps-editor-label">Value</Text>
        <TextInput
          className="tps-editor-input"
          aria-label={label + " filter value"}
          value={value}
          placeholder="Value"
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => onValueChange && onValueChange(e)}
        />
        <View className="tps-editor-options">
          {values.map((name, i) => (
            <View
              key={name}
              role="button"
              tabIndex={0}
              aria-label={"Value " + name}
              aria-pressed={value === name}
              aria-disabled={disabled}
              className={`tps-editor-opt ${value === name ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
              onClick={() => !disabled && onPickValue && onPickValue(i)}
            >
              <Text>{name}</Text>
            </View>
          ))}
        </View>
      </View>
      <View className="tps-editor-actions">
        <View
          role="button"
          tabIndex={0}
          aria-label={cancelLabel}
          aria-disabled={disabled}
          className="tps-editor-cancel"
          onClick={() => !disabled && onCancel && onCancel()}
        >
          <Text>{cancelLabel}</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-label={saveLabel}
          aria-disabled={disabled}
          className="tps-editor-save"
          onClick={() => !disabled && onSave && onSave()}
        >
          <Text>{saveLabel}</Text>
        </View>
      </View>
    </View>
  );
}
