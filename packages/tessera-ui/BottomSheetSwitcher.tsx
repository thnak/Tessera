// SPDX-License-Identifier: MIT

// `BottomSheetSwitcher`, several sheet panels over one shared scrim (ADR-064 tier 6,
// docs/specs/components/BottomSheetSwitcher.md, ADR-131): one `<Overlay layer="modal"
// side="bottom">` for every panel (FR1), so a swap between steps keeps the scrim and the layer
// instead of closing one sheet and opening the next. `panels` is an indexed slot (a `ReactNode[]`
// the caller writes as an array of JSX elements); only the `active` one (1-based) is in the layout
// and the accessibility tree (FR2), and the others stay built with their state. An `active` outside
// 1..`panels.length` shows the first panel (ORD1); `panels.length` is the caller's entry count
// (issue #1610). Dismissal is as BottomSheet: Escape, Back, a scrim press and the handle call
// `onClose`; a swap never does (FR3). Parts: the `tbsh-*` parts of `bottomsheet.css` plus
// `tbsw` and `tbsw-panel` from `bottomsheet-switcher.css`.
//
// Accessibility: the entry is one region named `label`; the active panel is a sub-region named
// `panelLabel` and announced politely when it changes (AR1, AR2). A swap while open moves focus
// into the new panel (`focus="first"`, `focusScope` on the panel host, plus the
// `[active, open, wasActive]` effect's `focusFirst()`): the effect reads `wasActive` before it
// writes it (Button's edge shape), so the generated handler tests the old panel, requests the
// descent, and only then records the new one; the request stays pending on the host entry and
// resolves at the per-frame `apply_focus`, after `apply_state` has attached the swapped panel,
// landing on its first focusable. The sheet opens through the modal trap, which takes focus on
// open and restores the opener on close (FR3). Announcing the swap itself is the host's live
// region naming it (`panelLabel`) — the caller changes that name per step.

import type { ReactNode } from "react";
import { useEffect, useRef, useState } from "tessera";

export type BottomSheetSwitcherProps = {
  open: boolean;
  label: string;
  active?: int;
  panelLabel?: string;
  size?: string;
  dismissOnEscape?: boolean;
  dismissOnOutside?: boolean;
  handleLabel?: string;
  onClose?: () => void;
  panels: ReactNode[];
};

export function BottomSheetSwitcher({
  open,
  label,
  active = 1,
  panelLabel = "",
  size = "auto",
  dismissOnEscape = true,
  dismissOnOutside = true,
  handleLabel = "Close sheet",
  onClose,
  panels,
}: BottomSheetSwitcherProps) {
  const panelRef = useRef<View>(null);
  const [wasActive, setWasActive] = useState<int>(active);
  useEffect(() => {
    if (open && active !== wasActive) {
      focusFirst();
    }
    setWasActive(active);
  }, [active, open, wasActive]);
  return (
    <View className="tbsh-root tbsw">
      <Overlay
        open={open}
        layer="modal"
        side="bottom"
        align="center"
        focus="first"
        focusScope={panelRef}
        dismissOnEscape={dismissOnEscape}
        dismissOnOutside={dismissOnOutside}
        id="bottomsheetswitcher"
        onDismiss={() => {
          onClose && onClose();
        }}
      >
        <View role="region" aria-label={label} className={`tbsh tbsh-${size}`}>
          {handleLabel !== "" && (
            <View
              role="button"
              tabIndex={0}
              aria-label={handleLabel}
              className="tbsh-handle"
              onClick={() => {
                onClose && onClose();
              }}
            >
              <View className="tbsh-handle-bar" />
            </View>
          )}
          <View
            ref={panelRef}
            role="region"
            aria-label={panelLabel}
            aria-live="polite"
            className="tbsh-content tbsw-panel"
          >
            {panels[active < 1 || active > panels.length ? 0 : active - 1]}
          </View>
        </View>
      </Overlay>
    </View>
  );
}
