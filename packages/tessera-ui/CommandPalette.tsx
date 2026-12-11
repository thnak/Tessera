// SPDX-License-Identifier: MIT

// `CommandPalette`, the keyboard-first command launcher of the Instrument library (ADR-064 tier 6,
// ADR-081, docs/specs/components/CommandPalette.md): a modal box with a search field and a filtered
// list of commands. It is one declarative `<Overlay layer="modal" side="center">`, so the host adds
// the scrim, the inert background, the focus trap and the restore; the input is the first focusable
// node, so typing starts at once.
//
// Controlled: `open` is the only input that opens or closes; Escape, Back and a press on the scrim
// (`dismissOnOutside`, default true) call `onClose`. Commands are data, as in Select: `items` are the
// labels, `disabledItems` 1-based positions, and two optional lists run parallel to `items` and are
// read by position (list indexing, ADR-134; a missing entry reads ""): `shortcuts[i]` is row i's key
// hint and `groups[i]` its group name.
// Choosing a command reports its 1-based position through `onSelect(index: int)` (a string is not a
// callback payload in V1, #1091) and the caller closes the palette. ArrowDown in the input moves
// focus into the list: the handler focuses the listbox (`focusGroup="vertical"`, `tabIndex={-1}` so
// the container itself stays out of the Tab order — the rows are the group's one stop) and the
// router's group move then lands on the first row, as on Tab entry; arrows rove, Home and End jump
// there. The overlay stays `focus="content"`: the modal trap puts initial focus in the input, and
// `focus="first"` cannot name the listbox (its scope is the whole content, whose first focusable is
// the input itself).
//
// Filtering (ADR-100, as ComboBox): a row whose label does not contain the query, compared
// case-insensitively with `includes`, gets `tcmd-item-hidden`; rows are hidden rather than removed
// so reported positions stay those of `items`. When no row matches, `emptyLabel` is shown.
//
// Groups (cmdk's `Command.Group` in source order): the rows of one group are adjacent, and a heading
// with the group name is drawn above the first row of each run (`groups[i] !== groups[i - 1]`; the
// read before the first row is "" outside the list). A heading hides while no row of its run matches
// the query; the run is the rows from i that share the name, which adjacency makes a slice.
// `loading` shows a spinner-like marker beside the input for the caller's async source.
// Parts: `tcmd-root`, `tcmd`, `tcmd-search`, `tcmd-glyph`, `tcmd-input`, `tcmd-loading`,
// `tcmd-list`, `tcmd-entry`, `tcmd-group`, `tcmd-empty` and `tcmd-footer`, plus the rows of
// CommandItem.tsx, from `commandpalette.css`.

import { KeyEvent, length, TextChangeEvent, useRef, useState } from "tessera";
import { CommandItem } from "./CommandItem";

export type CommandPaletteProps = {
  open: boolean;
  label: string;
  items?: string[];
  shortcuts?: string[];
  groups?: string[];
  disabledItems?: int[];
  placeholder?: string;
  emptyLabel?: string;
  footer?: string;
  loading?: boolean;
  dismissOnEscape?: boolean;
  dismissOnOutside?: boolean;
  onClose?: () => void;
  onSelect?: (index: int) => void;
};

export function CommandPalette({
  open,
  label,
  items = [],
  shortcuts = [],
  groups = [],
  disabledItems = [],
  placeholder = "Type a command",
  emptyLabel = "No results",
  footer = "",
  loading = false,
  dismissOnEscape = true,
  dismissOnOutside = true,
  onClose,
  onSelect,
}: CommandPaletteProps) {
  const [query, setQuery] = useState<string>("");
  const listRef = useRef<View>(null);
  return (
    <View className="tcmd-root">
      <Overlay
        open={open}
        layer="modal"
        side="center"
        align="center"
        focus="content"
        dismissOnEscape={dismissOnEscape}
        dismissOnOutside={dismissOnOutside}
        id="commandpalette"
        onDismiss={() => {
          setQuery("");
          onClose && onClose();
        }}
      >
        <View role="region" aria-label={label} className="tcmd">
          <View className="tcmd-search">
            <Text aria-hidden={true} className="tcmd-glyph">/</Text>
            <TextInput
              className="tcmd-input"
              aria-label={label}
              value={query}
              placeholder={placeholder}
              onChange={(e: TextChangeEvent) => setQuery(e.value)}
              onKeyDown={(e: KeyEvent) => e.key === "ArrowDown" && listRef.focus()}
            />
            {loading && <Text aria-hidden={true} className="tcmd-loading">...</Text>}
          </View>
          <View
            ref={listRef}
            role="listbox"
            aria-label={label}
            tabIndex={-1}
            focusGroup="vertical"
            typeahead
            className="tcmd-list"
          >
            {items.map((item, i) => (
              <View key={i} className="tcmd-entry">
                {groups[i] !== "" && groups[i - 1] !== groups[i] && length(
                  items.slice(i, i + length(groups.filter((g) => g === groups[i]))).filter((x) =>
                    x.toLowerCase().includes(query.toLowerCase()))
                ) > 0 && <Text aria-hidden={true} className="tcmd-group">{groups[i]}</Text>}
                <CommandItem
                  label={item}
                  shortcut={shortcuts[i]}
                  hidden={!item.toLowerCase().includes(query.toLowerCase())}
                  disabled={length(disabledItems.filter((d) => d === i + 1)) > 0}
                  onSelect={() => {
                    setQuery("");
                    onSelect && onSelect(i + 1);
                  }}
                />
              </View>
            ))}
          </View>
          {length(items.filter((x) => x.toLowerCase().includes(query.toLowerCase()))) === 0 && (
            <View role="status" aria-live="polite" className="tcmd-empty">
              <Text>{emptyLabel}</Text>
            </View>
          )}
          {footer !== "" && <Text className="tcmd-footer">{footer}</Text>}
        </View>
      </Overlay>
    </View>
  );
}
