// SPDX-License-Identifier: MIT

// `StatusBar`, the thin bar along the bottom of a window (docs/specs/components/StatusBar.md):
// `message` is the changing state text at the start, kept in a polite live region, and the children
// (`StatusBarItem`s, progress, short controls) sit at the trailing edge. Only the message is
// announced, so counters and indicators beside it can change without chatter.
//
// Accessibility: a `group` named by `label` (ARIA has no status bar role) holding one `status`
// region. Parts: `tstatusbar`, `tstatusbar-message`, `tstatusbar-end`, from `statusbar.css`.

import { Children } from "tessera";

export type StatusBarProps = { label: string; message?: string; children: Children };

export function StatusBar({ label, message = "", children }: StatusBarProps) {
  return (
    <View role="group" aria-label={label} className="tstatusbar">
      <View role="status" aria-label={message} className="tstatusbar-message">
        <Text className="tstatusbar-text">{message}</Text>
      </View>
      <View className="tstatusbar-end">{children}</View>
    </View>
  );
}
