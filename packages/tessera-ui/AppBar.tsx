// SPDX-License-Identifier: MIT

// `AppBar`, the framework app shell's action row (ADR-044, docs/specs/window-chrome-v1.md section
// 8.2, docs/specs/components/AppBar.md): an optional back affordance, the page `title` and the
// actions as children (`IconButton`, `Button`, ...). The app mounts it at P4 as the first row of its
// content; the framework never adds it. Window controls are NOT here: with `window.titleBar:
// "custom"` they live in the framework `WindowChrome` above this row, which this row sits directly
// under without consuming an inset. Parts and look: `app-bar.css` (`tappbar`).
//
// Safe area: the row keeps its title and actions out of the status bar, display cutouts and side
// insets by carrying the `SafeArea` class tokens itself (like BottomNavigation), so its surface
// still reaches the window edge. On desktop the insets are zero, so nothing is added.
//
// Accessibility: `role="toolbar"` named by the required `label` (one Tab stop, Left and Right
// rove); the title is a level 1 `heading`. The back control is an `IconButton` named `backLabel`
// and is absent unless `showBack` is set: a desktop shell has no back, Android uses the platform
// back gesture, so `showBack` is the app's choice for a navigated page.

import { Children } from "tessera";
import { IconButton } from "./IconButton";

export type AppBarProps = {
  label: string;
  title: string;
  showBack?: boolean;
  backLabel?: string;
  onBack: () => void;
  children: Children;
};

export function AppBar({
  label,
  title,
  showBack = false,
  backLabel = "Back",
  onBack,
  children,
}: AppBarProps) {
  return (
    <View
      role="toolbar"
      aria-label={label}
      focusGroup="horizontal"
      className="tappbar tsafe safe-edges-top+left+right safe-sources-system-bars+cutout safe-min-0 safe-mode-padding"
    >
      {showBack && <IconButton label={backLabel} icon="lucide:arrow-left" onPress={onBack} />}
      <View role="heading" aria-level={1} className="tappbar-title">
        <Text>{title}</Text>
      </View>
      <View className="tappbar-actions">{children}</View>
    </View>
  );
}
