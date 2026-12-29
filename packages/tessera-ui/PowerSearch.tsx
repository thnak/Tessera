// SPDX-License-Identifier: MIT

// `PowerSearch`, the token-based filter bar (docs/specs/components/PowerSearch.md, ADR-064 tier 5):
// committed filters show as removable tokens in a row, followed by the search input where the next
// one is typed. Pressing Enter commits the input text as an untyped token; a field quick button
// opens the filter editor for a new typed filter, and a token's main button opens the same editor
// prefilled with that token's field, operator and value. The editor picks a field, an operator and
// a value, and either replaces the edited token or appends a new one. A token's trailing button
// removes it, and "Clear all" empties the row. `onChange(count)` and the position callbacks run
// before a state write so the count reads the pre-change list under the eager runtime.
//
// Tokens are a `PowerSearchTokenRec[]` record list (`label`, `field`, `op`, `value`). Uncontrolled
// by default (`defaultValue` seeds the records with empty field and `op`, and the value equal to
// the label); with `controlled` the caller owns the list through `value`, the component does not
// mutate its own records, and `onAdd(position)`, `onReplace(position)`, `onRemove(position)` and
// `onClear()` report the action. The texts come in their own callbacks, one per value:
// `onSubmitText(text)` for a raw Enter; for the editor `onOpenEditor(position)` (0 for a new filter),
// `onDraftField`, `onDraftOperator` and `onDraftValue` as the draft is filled, and
// `onSaveText(label)` at Save. Each draft callback comes from an earlier event than Save, so a caller
// that stores them has the whole record when `onSaveText` arrives. `endContent` is a named slot
// drawn at the end of the inline field row.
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
// section 9): automatic sheet selection, and `endContent` in the sheet (a named slot is placed
// once, ADR-131).

import type { ReactNode } from "react";
import { KeyEvent, TextChangeEvent, useRef, useState } from "tessera";
import type { PowerSearchTokenRec } from "./PowerSearchToken";
import { PowerSearchEditor } from "./PowerSearchEditor";
import { PowerSearchTokens } from "./PowerSearchTokens";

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
  value?: PowerSearchTokenRec[];
  controlled?: boolean;
  endContent?: ReactNode;
  onAdd?: (position: int) => void;
  onReplace?: (position: int) => void;
  onRemove?: (position: int) => void;
  onClear?: () => void;
  onChange?: (count: int) => void;
  onSubmitText?: (text: string) => void;
  onOpenEditor?: (position: int) => void;
  onDraftField?: (field: string) => void;
  onDraftOperator?: (op: string) => void;
  onDraftValue?: (value: string) => void;
  onSaveText?: (label: string) => void;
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
  value = [],
  controlled = false,
  endContent,
  onAdd,
  onReplace,
  onRemove,
  onClear,
  onChange,
  onSubmitText,
  onOpenEditor,
  onDraftField,
  onDraftOperator,
  onDraftValue,
  onSaveText,
}: PowerSearchProps) {
  const [ownTokens, setOwnTokens] = useState<PowerSearchTokenRec[]>(
    defaultValue.map((v) => ({ label: v, field: "", op: "", value: v }))
  );
  const tokens = controlled ? value : ownTokens;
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
      const nextLabel = editField !== "" &&
        editOp !== "" ? `${editField} ${editOp} ${editValue}` : editField !== "" ? `${editField}:${editValue}` : editOp !== "" ? `${editOp} ${editValue}` : editValue;
      onSaveText(nextLabel);
      if (editIndex >= 0) {
        onChange(tokens.length);
        onReplace && onReplace(editIndex + 1);
        if (!controlled) {
          setOwnTokens([
            ...tokens.slice(0, editIndex),
            { label: nextLabel, field: editField, op: editOp, value: editValue },
            ...tokens.slice(editIndex + 1),
          ]);
        }
      } else {
        onChange(tokens.length + 1);
        onAdd && onAdd(tokens.length + 1);
        if (!controlled) {
          setOwnTokens([
            ...tokens,
            { label: nextLabel, field: editField, op: editOp, value: editValue },
          ]);
        }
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
            {tokens.length === 0 && <Text className="tps-placeholder">{placeholder}</Text>}
            {tokens.length > 0 && <Text>{`${tokens.length} filters`}</Text>}
          </View>
          <Text className="tps-chevron" aria-hidden={true}>v</Text>
        </View>
      ) : (
        <View className="tps-bar">
          <Text part="field-label" className="tps-label">{label}</Text>
          <View ref={fieldRef} className="tps-field">
            <PowerSearchTokens
              listLabel={label + " filters"}
              tokens={tokens}
              disabled={disabled}
              onEdit={(position: int) => {
                setEditIndex(position - 1);
                setEditField(
                  controlled ? value[position - 1].field : ownTokens[position - 1].field
                );
                setEditOp(controlled ? value[position - 1].op : ownTokens[position - 1].op);
                setEditValue(
                  controlled ? value[position - 1].value : ownTokens[position - 1].value
                );
                onOpenEditor(position);
                onDraftField(
                  controlled ? value[position - 1].field : ownTokens[position - 1].field
                );
                onDraftOperator(controlled ? value[position - 1].op : ownTokens[position - 1].op);
                onDraftValue(
                  controlled ? value[position - 1].value : ownTokens[position - 1].value
                );
              }}
              onRemove={(position: int) => {
                onChange(tokens.length - 1);
                onRemove && onRemove(position);
                if (!controlled) {
                  setOwnTokens([...tokens.slice(0, position - 1), ...tokens.slice(position)]);
                }
                setEditIndex(-1);
              }}
            />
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
                  onChange(tokens.length + 1);
                  onSubmitText(text);
                  onAdd && onAdd(tokens.length + 1);
                  if (!controlled) {
                    setOwnTokens([...tokens, { label: text, field: "", op: "", value: text }]);
                  }
                  setText("");
                }
              }}
            />
            {tokens.length > 0 && !disabled && (
              <View
                role="button"
                tabIndex={0}
                aria-label={clearLabel}
                className="tps-clear"
                onClick={() => {
                  onChange(0);
                  onClear && onClear();
                  if (!controlled) {
                    setOwnTokens([]);
                  }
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
                      onOpenEditor(0);
                      onDraftField(field);
                      onDraftOperator(operators.length > 0 ? operators[0] : "");
                      onDraftValue("");
                    }
                  }}
                >
                  <Text>{field}</Text>
                </View>
              ))}
            </View>
          )}
          <Text aria-live="polite" className="tps-status">{`${tokens.length} filters`}</Text>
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
        <PowerSearchEditor
          label={label}
          fields={fields}
          operators={operators}
          values={values}
          field={editField}
          op={editOp}
          value={editValue}
          disabled={disabled}
          saveLabel={saveLabel}
          cancelLabel={cancelLabel}
          onPickField={(index: int) => {
            setEditField(fields[index]);
            onDraftField(fields[index]);
          }}
          onPickOperator={(index: int) => {
            setEditOp(operators[index]);
            onDraftOperator(operators[index]);
          }}
          onPickValue={(index: int) => {
            setEditValue(values[index]);
            onDraftValue(values[index]);
          }}
          onValueChange={(e: TextChangeEvent) => {
            setEditValue(e.value);
            onDraftValue(e.value);
          }}
          onSave={saveEdit}
          onCancel={cancelEdit}
        />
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
            <PowerSearchTokens
              listLabel={label + " filters"}
              tokens={tokens}
              disabled={disabled}
              onEdit={(position: int) => {
                setEditIndex(position - 1);
                setEditField(
                  controlled ? value[position - 1].field : ownTokens[position - 1].field
                );
                setEditOp(controlled ? value[position - 1].op : ownTokens[position - 1].op);
                setEditValue(
                  controlled ? value[position - 1].value : ownTokens[position - 1].value
                );
                onOpenEditor(position);
                onDraftField(
                  controlled ? value[position - 1].field : ownTokens[position - 1].field
                );
                onDraftOperator(controlled ? value[position - 1].op : ownTokens[position - 1].op);
                onDraftValue(
                  controlled ? value[position - 1].value : ownTokens[position - 1].value
                );
              }}
              onRemove={(position: int) => {
                onChange(tokens.length - 1);
                onRemove && onRemove(position);
                if (!controlled) {
                  setOwnTokens([...tokens.slice(0, position - 1), ...tokens.slice(position)]);
                }
                setEditIndex(-1);
              }}
            />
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
                  onChange(tokens.length + 1);
                  onSubmitText(text);
                  onAdd && onAdd(tokens.length + 1);
                  if (!controlled) {
                    setOwnTokens([...tokens, { label: text, field: "", op: "", value: text }]);
                  }
                  setText("");
                }
              }}
            />
            {tokens.length > 0 && !disabled && (
              <View
                role="button"
                tabIndex={0}
                aria-label={clearLabel}
                className="tps-clear"
                onClick={() => {
                  onChange(0);
                  onClear && onClear();
                  if (!controlled) {
                    setOwnTokens([]);
                  }
                  setEditIndex(-1);
                }}
              >
                <Text>{clearLabel}</Text>
              </View>
            )}
          </View>
          {editIndex !== -1 && !disabled && (
            <PowerSearchEditor
              label={label}
              fields={fields}
              operators={operators}
              values={values}
              field={editField}
              op={editOp}
              value={editValue}
              disabled={disabled}
              saveLabel={saveLabel}
              cancelLabel={cancelLabel}
              onPickField={(index: int) => {
                setEditField(fields[index]);
                onDraftField(fields[index]);
              }}
              onPickOperator={(index: int) => {
                setEditOp(operators[index]);
                onDraftOperator(operators[index]);
              }}
              onPickValue={(index: int) => {
                setEditValue(values[index]);
                onDraftValue(values[index]);
              }}
              onValueChange={(e: TextChangeEvent) => {
                setEditValue(e.value);
                onDraftValue(e.value);
              }}
              onSave={saveEdit}
              onCancel={cancelEdit}
            />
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
                      onOpenEditor(0);
                      onDraftField(field);
                      onDraftOperator(operators.length > 0 ? operators[0] : "");
                      onDraftValue("");
                    }
                  }}
                >
                  <Text>{field}</Text>
                </View>
              ))}
            </View>
          )}
          <Text aria-live="polite" className="tps-status">{`${tokens.length} filters`}</Text>
        </View>
      </Overlay>
    </View>
  );
}
