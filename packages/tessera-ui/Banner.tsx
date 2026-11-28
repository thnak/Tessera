// SPDX-License-Identifier: MIT

// `Banner`, the inline message strip of the Instrument library (issue #240, stage 1, ADR-047).
// Variants `info` (default), `success`, `warning` and `danger`; the message is the Children slot.
// Parts: `tbn`, `tbn-body` and `tbn-action`, from `banner.css`, theme tokens only.
//
// Accessibility: the message is a `status` live region (polite) named by `label`, for every variant:
// a component has one Slot and a `role` is a literal, so an assertive `alert` variant is not
// expressible yet (an interruption belongs in a dialog). A dismissible Banner (`dismissible`) shows
// a ghost `Button` named `dismissLabel`; the caller removes the Banner in `onDismiss` (it owns
// whether the Banner renders). A Banner that is not dismissible never shows the Button.

import { Children } from "tessera";
import { Button } from "./Button";

export type BannerProps = {
  label: string;
  variant?: string;
  dismissible?: boolean;
  dismissLabel?: string;
  onDismiss: () => void;
  children: Children;
};

export function Banner({
  label,
  variant = "info",
  dismissible = false,
  dismissLabel = "Dismiss",
  onDismiss,
  children,
}: BannerProps) {
  return (
    <View className={`tbn tbn-${variant}`}>
      <View role="status" aria-label={label} className="tbn-body">{children}</View>
      {dismissible && (
        <View className="tbn-action">
          <Button label={dismissLabel} variant="ghost" size="sm" onPress={onDismiss}>
            <Text>{dismissLabel}</Text>
          </Button>
        </View>
      )}
    </View>
  );
}
