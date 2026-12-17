// SPDX-License-Identifier: MIT

// `ToastCard`, the box of a toast of the Instrument library (docs/specs/components/Toast.md): a
// variant glyph, the `title` (the accessible name) with an optional `description`, an optional inline
// action and an optional close `Button`. It is plain content: `Toast` (Toast.tsx), `ToastRegion`
// (ToastRegion.tsx) and `ToastRegionBottom` put it in the toast layer of the overlay host, which
// owns placement, the polite live region and the no-focus rule. Parts: `ttst`, `ttst-<variant>`,
// `ttst-icon`, `ttst-body`, `ttst-title`, `ttst-description`, `ttst-action`, `ttst-close`, from `toast.css`.
//
// The auto-dismiss timer is a stylesheet animation on the card itself (`ttst-timed`, keyframes
// `ttst-life`, duration from the `duration` prop through an inline `animation-duration`): when it
// ends the card reports `onDismiss(1)` through `onAnimationEnd`. It runs on the animation
// runtime's clock, so it is deterministic, needs no thread and costs nothing while idle. `:hover` and
// `:focus-within` set `animation-play-state: paused`, which is the pause-on-hover rule and keeps a
// keyboard user's time too. `duration` 0 or less is sticky (`ttst-sticky`, no animation). With reduced
// motion the animation is off, so the toast stays until it is closed: the runtime would otherwise
// clamp the timer to a few milliseconds and the message would vanish unread.
//
// `onDismiss(reason)` gets an `int` code, 1 timeout or 2 close (a callback prop carries only an int, float
// or bool, so the reason is not a string); the caller owns whether the toast renders (it
// sets its flag to false there). The action calls `onAction` and leaves the toast open.

import { Button } from "./Button";

export type ToastCardProps = {
  title: string;
  description?: string;
  variant?: string;
  duration?: double;
  actionLabel?: string;
  onAction?: () => void;
  closable?: boolean;
  closeLabel?: string;
  onDismiss: (reason: int) => void;
};

export function ToastCard({
  title,
  description = "",
  variant = "info",
  duration = 5.0,
  actionLabel = "",
  onAction,
  closable = true,
  closeLabel = "Dismiss",
  onDismiss,
}: ToastCardProps) {
  return (
    <View
      role="group"
      aria-label={title}
      className={`ttst ttst-${variant} ${duration > 0.0 ? "ttst-timed" : "ttst-sticky"}`}
      style={{ animationDuration: `${toInt(duration * 1000.0)}ms` }}
      onAnimationEnd={() => onDismiss(1)}
    >
      <Text aria-hidden={true} className="ttst-icon">
        {variant === "success" ? "✓" : variant === "warning" ? "!" : variant === "danger" ? "✕" : "i"}
      </Text>
      <View className="ttst-body">
        <Text className="ttst-title">{title}</Text>
        {length(description) > 0 && <Text className="ttst-description">{description}</Text>}
      </View>
      {length(actionLabel) > 0 && (
        <View className="ttst-action">
          <Button label={actionLabel} variant="ghost" size="sm" onPress={onAction}>
            <Text>{actionLabel}</Text>
          </Button>
        </View>
      )}
      {closable && (
        <View className="ttst-close">
          <Button label={closeLabel} variant="ghost" size="sm" onPress={() => onDismiss(2)}>
            <Text aria-hidden={true}>✕</Text>
          </Button>
        </View>
      )}
    </View>
  );
}
