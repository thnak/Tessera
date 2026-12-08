// SPDX-License-Identifier: MIT

// `Section`, the titled region wrapper of the Instrument library (ADR-064 tier 6, the Layout family,
// docs/specs/components/Section.md): a `heading` (`level`, 2 by default), an optional `description`
// line, an optional action button, then the Children slot as the content. It owns no state.
//
// The action is a built-in ghost `Button` (`actionLabel` and `onAction`), not a slot: V1 components
// have one Children slot, and a component cannot forward children into another component's slot.
// The button is drawn only when `actionLabel` is not empty. `variant` is `plain` (default) or
// `divided` (a rule under the header). Parts: `tsec`, `tsec-<variant>`, `tsec-header`,
// `tsec-text`, `tsec-title`, `tsec-description`, `tsec-action` and `tsec-content`, from `section.css`.
//
// Accessibility: a `region` named by `title` that contains the `heading`; the description is plain
// text after it. A Section is layout: it is not focusable and takes no pointer handler.

import { Children } from "tessera";
import { Button } from "./Button";

export type SectionProps = {
  title: string;
  description?: string;
  level?: int;
  variant?: string;
  actionLabel?: string;
  onAction?: () => void;
  children: Children;
};

export function Section({
  title,
  description = "",
  level = 2,
  variant = "plain",
  actionLabel = "",
  onAction,
  children,
}: SectionProps) {
  return (
    <View role="region" aria-label={title} className={`tsec tsec-${variant}`}>
      <View className="tsec-header">
        <View className="tsec-text">
          <View role="heading" aria-level={level} className="tsec-title"><Text>{title}</Text></View>
          {description !== "" && <Text className="tsec-description">{description}</Text>}
        </View>
        {actionLabel !== "" && (
          <View className="tsec-action">
            <Button
              label={actionLabel}
              variant="ghost"
              size="sm"
              onPress={() => onAction && onAction()}
            >
              <Text>{actionLabel}</Text>
            </Button>
          </View>
        )}
      </View>
      <View className="tsec-content">{children}</View>
    </View>
  );
}
