// SPDX-License-Identifier: MIT

// `CopyButton`, the copy-to-clipboard action of the Instrument library (ADR-064 tier 2,
// docs/specs/components/CopyButton.md), the `IconButton` contract (IconButton.tsx) with a visible text
// and a feedback state. `label` is the idle text and the accessible name ("Copy code"); `copied` and
// `failed` are the caller's flags (from `useClipboard`, docs/specs/use-clipboard-v1.md, whose outputs
// `copied`/`failed` expire after 2 s) and swap the text for `copiedLabel` ("Copied", with a check
// glyph) or `failedLabel`. Variants `ghost` (default) and `secondary`, sizes `md` and `sm`. Parts:
// `tcb`, `tcb-label` and `tcb-status`, from `copybutton.css`.
//
// The component does not call `useClipboard` itself: that hook writes the clipboard when it attaches
// (spec rule 1), so a hook inside the button would overwrite the user's clipboard at mount. The button
// reports the press in `onCopy` and the caller performs the copy.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-disabled`; a click, Space and
// Enter press it (the runtime's keyboard click) and a disabled CopyButton never calls `onCopy`. The
// feedback is also a polite `status` live region named by the state text, present only while `copied`
// or `failed`, so a screen-reader user hears the result (use-clipboard-v1.md section 5).

import { Icon } from "./Icon";

export type CopyButtonProps = {
  label: string;
  onCopy: () => void;
  copied?: boolean;
  failed?: boolean;
  copiedLabel?: string;
  failedLabel?: string;
  variant?: string;
  size?: string;
  disabled?: boolean;
};

export function CopyButton({
  label,
  onCopy,
  copied = false,
  failed = false,
  copiedLabel = "Copied",
  failedLabel = "Copy failed",
  variant = "ghost",
  size = "md",
  disabled = false,
}: CopyButtonProps) {
  return (
    <View className="tcb-root">
      <View
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-disabled={disabled}
        className={`tcb tcb-${variant} tcb-${size} ${disabled ? "tcb-disabled" : "tcb-enabled"} ${copied ? "tcb-copied" : "tcb-idle"} ${failed ? "tcb-failed" : "tcb-ok"}`}
        onClick={() => !disabled && onCopy()}
      >
        {copied && <Icon name="tabler:check" size="sm" />}
        <Text className="tcb-label">{failed ? failedLabel : copied ? copiedLabel : label}</Text>
      </View>
      {(copied || failed) && (
        <View
          role="status"
          aria-live="polite"
          aria-label={failed ? failedLabel : copiedLabel}
          className="tcb-status"
        />
      )}
    </View>
  );
}
