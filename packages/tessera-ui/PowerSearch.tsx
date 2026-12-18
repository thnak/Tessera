// SPDX-License-Identifier: MIT

// `PowerSearch`, the token-based filter bar (docs/specs/components/PowerSearch.md, ADR-064 tier 5):
// committed filters show as removable tokens in a row, followed by the search input where the next
// one is typed. Pressing Enter commits the input text as a token ("status:open", "bug") without
// typing metadata; a field quick button opens the filter editor for a new typed filter, and a
// token's main button opens the same editor prefilled with that token's field, operator and value.
// The editor picks a field from `fields`, an operator from `operators` and a value from `values` or
// the value input, and either replaces the edited token or appends a new one. A token's trailing
// button removes it, and "Clear all" empties the row. `onChange(count)` runs before the state write
// so the count reads the pre-change list under both React semantics and the eager runtime.
//
// The tokens are four parallel scalar lists (`string[]`): the display label, the field, the
// operator and the value. Parallel scalar lists are the V1 model: the subset has no record list
// updated by index yet, and a string or list is not a callback payload (#1091). The caller keeps its
// own copy of what it cares about. `defaultValue` seeds the labels and values; seeded tokens have no
// field or operator, so editing one starts with the value only. `endContent` is a named slot drawn
// at the end of the inline field row.
//
// A touch layout passes `sheet={true}` (issue #1618): the bar collapses to a trigger button that
// opens the same token field, input, field buttons, editor and live count in a modal bottom sheet
// (`<Overlay layer="modal" side="bottom">`) under a heading. The default stays the inline bar; the
// caller picks the variant from its layout instead of the component assuming the input form.
//
// Accessibility: a `group` named by `label` holding a `list` of tokens (each a `listitem`), a
// `textbox` named by `label`, and `button`s; a polite live region announces "<n> filters" after a
// change. The filter editor is a `group` named "<label> filter editor" with a value `textbox` named
// "<label> filter value", picker buttons named "Field <field>", "Operator <operator>" and
// "Value <value>", and a button named by each of `saveLabel` and `cancelLabel`. Parts: `tps`,
// `tps-label`, `tps-bar`, `tps-field`, `tps-tokens`, `tps-input`, `tps-fields`, `tps-field-btn`,
// `tps-clear`, `tps-status`, `tps-editor`, `tps-editor-row`, `tps-editor-label`, `tps-editor-options`,
// `tps-editor-opt`, `tps-editor-input`, `tps-editor-actions`, `tps-editor-save`, `tps-editor-cancel`,
// `tps-end`, `tps-sheet-trigger`, `tps-chevron`, `tps-value`, `tps-placeholder`, `tps-sheet`,
// `tps-sheet-heading` from `powersearch.css`; tokens are `PowerSearchToken`'s. Not built (spec
// section 9): no automatic sheet selection, no controlled token list, and `endContent` is inline
// only (a named slot is placed once, ADR-131, so the sheet's copy is left out).

import type { ReactNode } from "react";
import { KeyEvent, TextChangeEvent, useRef, useState } from "tessera";
import { PowerSearchToken } from "./PowerSearchToken";

export type PowerSearchProps = {
  label: string;
  fields?: string[];
  operators?: string[];
  values?: string[];
  placeholder?: string;
  clearLabel?: string;
  saveLabel?: string;
  cancelLabel?: string;
  disabled?: boolean;
  sheet?: boolean;
  defaultValue?: string[];
  endContent?: ReactNode;
  onChange?: (count: int) => void;
};

export function PowerSearch({
  label,
  fields = [],
  operators = ["is"],
  values = [],
  placeholder = "Search or add a filter",
  clearLabel = "Clear all",
  saveLabel = "Apply",
  cancelLabel = "Cancel",
  disabled = false,
  sheet = false,
  defaultValue = [],
  endContent,
  onChange,
}: PowerSearchProps) {
  const [tokenLabels, setTokenLabels] = useState<string[]>(defaultValue);
  const [tokenFields, setTokenFields] = useState<string[]>(defaultValue.map((v) => (v + "").slice(0, 0)));
  const [tokenOps, setTokenOps] = useState<string[]>(defaultValue.map((v) => (v + "").slice(0, 0)));
  const [tokenValues, setTokenValues] = useState<string[]>(defaultValue);
  const [text, setText] = useState<string>("");
  const [open, setOpen] = useState<bool>(false);
  const [editIndex, setEditIndex] = useState<int>(-1);
  const [editField, setEditField] = useState<string>("");
  const [editOp, setEditOp] = useState<string>("");
  const [editValue, setEditValue] = useState<string>("");
  const fieldRef = useRef<View>(null);
  const cancelEdit = () => {
    setEditIndex(-1);
    setEditField("");
    setEditOp("");
    setEditValue("");
  };
  const saveEdit = () => {
    if (!disabled && editValue !== "") {
      const nextLabel = editField !== "" && editOp !== "" ? `${editField} ${editOp} ${editValue}` : editField !== "" ? `${editField}:${editValue}` : editOp !== "" ? `${editOp} ${editValue}` : editValue;
      if (editIndex >= 0) {
        onChange(tokenLabels.length);
        setTokenLabels([
          ...tokenLabels.slice(0, editIndex),
          nextLabel,
          ...tokenLabels.slice(editIndex + 1),
        ]);
        setTokenFields([
          ...tokenFields.slice(0, editIndex),
          editField,
          ...tokenFields.slice(editIndex + 1),
        ]);
        setTokenOps([
          ...tokenOps.slice(0, editIndex),
          editOp,
          ...tokenOps.slice(editIndex + 1),
        ]);
        setTokenValues([
          ...tokenValues.slice(0, editIndex),
          editValue,
          ...tokenValues.slice(editIndex + 1),
        ]);
      } else {
        onChange(tokenLabels.length + 1);
        setTokenLabels([...tokenLabels, nextLabel]);
        setTokenFields([...tokenFields, editField]);
        setTokenOps([...tokenOps, editOp]);
        setTokenValues([...tokenValues, editValue]);
      }
      setEditIndex(-1);
      setEditField("");
      setEditOp("");
      setEditValue("");
    }
  };
  return (
    <View
      role="group"
      aria-label={label}
      className={`tps ${disabled ? "tps-disabled" : "tps-enabled"}`}
    >
      {sheet ? (
        <View
          role="button"
          tabIndex={0}
          aria-label={label}
          aria-expanded={open ? "true" : "false"}
          aria-haspopup="dialog"
          aria-disabled={disabled}
          className="tps-sheet-trigger"
          onClick={() => !disabled && setOpen(!open)}
          onKeyDown={(e: KeyEvent) =>
            (e.key === "ArrowDown" || e.key === "ArrowUp") && !disabled && setOpen(true)}
        >
          <View aria-live="polite" className="tps-value">
            {tokenLabels.length === 0 && <Text className="tps-placeholder">{placeholder}</Text>}
            {tokenLabels.length > 0 && <Text>{`${tokenLabels.length} filters`}</Text>}
          </View>
          <Text className="tps-chevron" aria-hidden={true}>v</Text>
        </View>
      ) : (
        <View className="tps-bar">
          <Text part="field-label" className="tps-label">{label}</Text>
          <View ref={fieldRef} className="tps-field">
            <View role="list" aria-label={label + " filters"} className="tps-tokens">
              {tokenLabels.map((token, i) => (
                <View key={i} role="listitem" className="tps-item">
                  <PowerSearchToken
                    label={token}
                    disabled={disabled}
                    onEdit={() => {
                      setEditIndex(i);
                      setEditField(tokenFields[i]);
                      setEditOp(tokenOps[i]);
                      setEditValue(tokenValues[i]);
                    }}
                    onRemove={() => {
                      onChange(tokenLabels.length - 1);
                      setTokenLabels([...tokenLabels.slice(0, i), ...tokenLabels.slice(i + 1)]);
                      setTokenFields([...tokenFields.slice(0, i), ...tokenFields.slice(i + 1)]);
                      setTokenOps([...tokenOps.slice(0, i), ...tokenOps.slice(i + 1)]);
                      setTokenValues([...tokenValues.slice(0, i), ...tokenValues.slice(i + 1)]);
                      setEditIndex(-1);
                    }}
                  />
                </View>
              ))}
            </View>
            <TextInput
              className="tps-input"
              aria-label={label}
              value={text}
              placeholder={placeholder}
              disabled={disabled}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => setText(e.value)}
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "Enter" && text !== "" && !disabled) {
                  onChange(tokenLabels.length + 1);
                  setTokenLabels([...tokenLabels, text]);
                  setTokenFields([...tokenFields, ""]);
                  setTokenOps([...tokenOps, ""]);
                  setTokenValues([...tokenValues, text]);
                  setText("");
                }
              }}
            />
            {tokenLabels.length > 0 && !disabled && (
              <View
                role="button"
                tabIndex={0}
                aria-label={clearLabel}
                className="tps-clear"
                onClick={() => {
                  onChange(0);
                  setTokenLabels([]);
                  setTokenFields([]);
                  setTokenOps([]);
                  setTokenValues([]);
                  setEditIndex(-1);
                }}
              >
                <Text>{clearLabel}</Text>
              </View>
            )}
            {endContent && <View className="tps-end">{endContent}</View>}
          </View>
          {fields.length > 0 && (
            <View className="tps-fields">
              {fields.map((field, i) => (
                <View
                  key={i}
                  role="button"
                  tabIndex={0}
                  aria-label={"Filter by " + field}
                  aria-disabled={disabled}
                  className="tps-field-btn"
                  onClick={() => {
                    if (!disabled) {
                      setEditIndex(-2);
                      setEditField(field);
                      setEditOp(operators.length > 0 ? operators[0] : "");
                      setEditValue("");
                    }
                  }}
                >
                  <Text>{field}</Text>
                </View>
              ))}
            </View>
          )}
          <Text aria-live="polite" className="tps-status">{`${tokenLabels.length} filters`}</Text>
        </View>
      )}
      <Overlay
        open={!sheet && editIndex !== -1 && !disabled}
        anchor={fieldRef}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="editor"
        onDismiss={cancelEdit}
      >
        <View role="group" aria-label={label + " filter editor"} className="tps-editor">
          <View className="tps-editor-row">
            <Text className="tps-editor-label">Field</Text>
            <View className="tps-editor-options">
              {fields.map((field) => (
                <View
                  key={field}
                  role="button"
                  tabIndex={0}
                  aria-label={"Field " + field}
                  aria-pressed={editField === field}
                  aria-disabled={disabled}
                  className={`tps-editor-opt ${editField === field ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
                  onClick={() => !disabled && setEditField(field)}
                >
                  <Text>{field}</Text>
                </View>
              ))}
            </View>
          </View>
          <View className="tps-editor-row">
            <Text className="tps-editor-label">Operator</Text>
            <View className="tps-editor-options">
              {operators.map((op) => (
                <View
                  key={op}
                  role="button"
                  tabIndex={0}
                  aria-label={"Operator " + op}
                  aria-pressed={editOp === op}
                  aria-disabled={disabled}
                  className={`tps-editor-opt ${editOp === op ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
                  onClick={() => !disabled && setEditOp(op)}
                >
                  <Text>{op}</Text>
                </View>
              ))}
            </View>
          </View>
          <View className="tps-editor-row">
            <Text className="tps-editor-label">Value</Text>
            <TextInput
              className="tps-editor-input"
              aria-label={label + " filter value"}
              value={editValue}
              placeholder="Value"
              disabled={disabled}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => setEditValue(e.value)}
            />
            <View className="tps-editor-options">
              {values.map((value) => (
                <View
                  key={value}
                  role="button"
                  tabIndex={0}
                  aria-label={"Value " + value}
                  aria-pressed={editValue === value}
                  aria-disabled={disabled}
                  className={`tps-editor-opt ${editValue === value ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
                  onClick={() => !disabled && setEditValue(value)}
                >
                  <Text>{value}</Text>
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
              onClick={cancelEdit}
            >
              <Text>{cancelLabel}</Text>
            </View>
            <View
              role="button"
              tabIndex={0}
              aria-label={saveLabel}
              aria-disabled={disabled}
              className="tps-editor-save"
              onClick={saveEdit}
            >
              <Text>{saveLabel}</Text>
            </View>
          </View>
        </View>
      </Overlay>
      <Overlay
        open={open && !disabled && sheet}
        layer="modal"
        side="bottom"
        align="center"
        focus="content"
        dismissOnOutside={true}
        id="sheet"
        onDismiss={() => {
          setOpen(false);
          setEditIndex(-1);
        }}
      >
        <View role="region" aria-label={label} className="tps-sheet">
          <View role="heading" aria-level={2} className="tps-sheet-heading">
            <Text>{label}</Text>
          </View>
          <View className="tps-field">
            <View role="list" aria-label={label + " filters"} className="tps-tokens">
              {tokenLabels.map((token, i) => (
                <View key={i} role="listitem" className="tps-item">
                  <PowerSearchToken
                    label={token}
                    disabled={disabled}
                    onEdit={() => {
                      setEditIndex(i);
                      setEditField(tokenFields[i]);
                      setEditOp(tokenOps[i]);
                      setEditValue(tokenValues[i]);
                    }}
                    onRemove={() => {
                      onChange(tokenLabels.length - 1);
                      setTokenLabels([...tokenLabels.slice(0, i), ...tokenLabels.slice(i + 1)]);
                      setTokenFields([...tokenFields.slice(0, i), ...tokenFields.slice(i + 1)]);
                      setTokenOps([...tokenOps.slice(0, i), ...tokenOps.slice(i + 1)]);
                      setTokenValues([...tokenValues.slice(0, i), ...tokenValues.slice(i + 1)]);
                      setEditIndex(-1);
                    }}
                  />
                </View>
              ))}
            </View>
            <TextInput
              className="tps-input"
              aria-label={label}
              value={text}
              placeholder={placeholder}
              disabled={disabled}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => setText(e.value)}
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "Enter" && text !== "" && !disabled) {
                  onChange(tokenLabels.length + 1);
                  setTokenLabels([...tokenLabels, text]);
                  setTokenFields([...tokenFields, ""]);
                  setTokenOps([...tokenOps, ""]);
                  setTokenValues([...tokenValues, text]);
                  setText("");
                }
              }}
            />
            {tokenLabels.length > 0 && !disabled && (
              <View
                role="button"
                tabIndex={0}
                aria-label={clearLabel}
                className="tps-clear"
                onClick={() => {
                  onChange(0);
                  setTokenLabels([]);
                  setTokenFields([]);
                  setTokenOps([]);
                  setTokenValues([]);
                  setEditIndex(-1);
                }}
              >
                <Text>{clearLabel}</Text>
              </View>
            )}
          </View>
          {editIndex !== -1 && !disabled && (
            <View role="group" aria-label={label + " filter editor"} className="tps-editor">
              <View className="tps-editor-row">
                <Text className="tps-editor-label">Field</Text>
                <View className="tps-editor-options">
                  {fields.map((field) => (
                    <View
                      key={field}
                      role="button"
                      tabIndex={0}
                      aria-label={"Field " + field}
                      aria-pressed={editField === field}
                      aria-disabled={disabled}
                      className={`tps-editor-opt ${editField === field ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
                      onClick={() => !disabled && setEditField(field)}
                    >
                      <Text>{field}</Text>
                    </View>
                  ))}
                </View>
              </View>
              <View className="tps-editor-row">
                <Text className="tps-editor-label">Operator</Text>
                <View className="tps-editor-options">
                  {operators.map((op) => (
                    <View
                      key={op}
                      role="button"
                      tabIndex={0}
                      aria-label={"Operator " + op}
                      aria-pressed={editOp === op}
                      aria-disabled={disabled}
                      className={`tps-editor-opt ${editOp === op ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
                      onClick={() => !disabled && setEditOp(op)}
                    >
                      <Text>{op}</Text>
                    </View>
                  ))}
                </View>
              </View>
              <View className="tps-editor-row">
                <Text className="tps-editor-label">Value</Text>
                <TextInput
                  className="tps-editor-input"
                  aria-label={label + " filter value"}
                  value={editValue}
                  placeholder="Value"
                  disabled={disabled}
                  aria-disabled={disabled}
                  onChange={(e: TextChangeEvent) => setEditValue(e.value)}
                />
                <View className="tps-editor-options">
                  {values.map((value) => (
                    <View
                      key={value}
                      role="button"
                      tabIndex={0}
                      aria-label={"Value " + value}
                      aria-pressed={editValue === value}
                      aria-disabled={disabled}
                      className={`tps-editor-opt ${editValue === value ? "tps-editor-opt-on" : "tps-editor-opt-off"}`}
                      onClick={() => !disabled && setEditValue(value)}
                    >
                      <Text>{value}</Text>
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
                  onClick={cancelEdit}
                >
                  <Text>{cancelLabel}</Text>
                </View>
                <View
                  role="button"
                  tabIndex={0}
                  aria-label={saveLabel}
                  aria-disabled={disabled}
                  className="tps-editor-save"
                  onClick={saveEdit}
                >
                  <Text>{saveLabel}</Text>
                </View>
              </View>
            </View>
          )}
          {fields.length > 0 && (
            <View className="tps-fields">
              {fields.map((field, i) => (
                <View
                  key={i}
                  role="button"
                  tabIndex={0}
                  aria-label={"Filter by " + field}
                  aria-disabled={disabled}
                  className="tps-field-btn"
                  onClick={() => {
                    if (!disabled) {
                      setEditIndex(-2);
                      setEditField(field);
                      setEditOp(operators.length > 0 ? operators[0] : "");
                      setEditValue("");
                    }
                  }}
                >
                  <Text>{field}</Text>
                </View>
              ))}
            </View>
          )}
          <Text aria-live="polite" className="tps-status">{`${tokenLabels.length} filters`}</Text>
        </View>
      </Overlay>
    </View>
  );
}
