// SPDX-License-Identifier: MIT

// A modal dialog on the native <dialog>: showModal() gives the focus trap, Escape, the top layer and
// inert background (the FocusScope + DismissableLayer contract); closing returns focus to the opener.
// Drawn as a small device face: chassis gradient, corner screws, an engraved head with an index badge,
// and the actions in a recessed tray. Parts: `tdialog` (root/backdrop host), `tdialog-header`,
// `tdialog-index`, `tdialog-title`, `tdialog-close`, `tdialog-body`, `tdialog-actions`.
// Port note: `useRef.current`/`showModal`/`close` is browser DOM (ADR-110: the ref is the node, no
// `.current`); the imperative show flow is not in the subset (the lowercase `<dialog>` tag lowers
// onto the library `Dialog` with the controlled `open` prop, #1052). The port renders the same device
// face as a `role="dialog"` View while `open` is true; the close button calls `onClose`. The top
// layer, Escape, backdrop click and focus trap/restore are a conservative substitution (use a Tessera
// `Overlay` or the library `Dialog` in a real port); the title is the dialog's `aria-label`.
import type { ReactNode } from "react";
import "./dialog.css";

export type DialogProps = {
  open: boolean;
  title: string;
  index?: string;
  onClose: () => void;
  actions: ReactNode;
  children?: ReactNode;
};

export function Dialog({ open, title, index = "00", onClose, actions, children }: DialogProps) {
  return (
    <>
      {open ? (
        <div className="tdialog" role="dialog" aria-modal="true" aria-label={title}>
          <div className="tdialog-surface">
            <span className="m-screw m-screw-tl" aria-hidden="true" />
            <span className="m-screw m-screw-tr" aria-hidden="true" />
            <span className="m-screw m-screw-bl" aria-hidden="true" />
            <span className="m-screw m-screw-br" aria-hidden="true" />
            <div className="tdialog-header">
              <span className="tdialog-index m-index">{index}</span>
              <h2 className="tdialog-title m-display">{title}</h2>
              <span className="m-engrave" aria-hidden="true" />
              <button
                type="button"
                className="tdialog-close m-raised"
                aria-label="Close"
                onClick={() => onClose()}
              >
                <span className="tdialog-close-glyph" aria-hidden="true" />
              </button>
            </div>
            <div className="tdialog-body">{children}</div>
            <div className="tdialog-actions m-recess">{actions}</div>
          </div>
        </div>
      ) : null}
    </>
  );
}
