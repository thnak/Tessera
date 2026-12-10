// SPDX-License-Identifier: MIT

// `TokenizerToken`, one removable token chip of a `Tokenizer` (Tokenizer.tsx, docs/specs/components/
// Tokenizer.md). Presentational: the owner passes the text and `onRemove`. It is a component of its
// own because the owner's `.map` over the tokens must hand each token its own index-bound callback,
// which the subset allows on a component's callback prop.
//
// Parts: `ttk-token`, `ttk-token-label`, `ttk-token-remove` from `tokenizer.css`. Accessibility: the
// token text is a plain `Text`; the remove control is a focusable `button` named `removeLabel` plus the
// token ("Remove Bug"), so two tokens never share a name. A disabled token never calls `onRemove`.

export type TokenizerTokenProps = {
  label: string;
  removeLabel?: string;
  disabled?: boolean;
  onRemove?: () => void;
};

export function TokenizerToken({
  label,
  removeLabel = "Remove",
  disabled = false,
  onRemove,
}: TokenizerTokenProps) {
  return (
    <View className={`ttk-token ${disabled ? "ttk-token-disabled" : "ttk-token-enabled"}`}>
      <Text className="ttk-token-label">{label}</Text>
      <View
        role="button"
        tabIndex={0}
        aria-label={`${removeLabel} ${label}`}
        aria-disabled={disabled}
        className="ttk-token-remove"
        onClick={() => !disabled && onRemove()}
      >
        <Text aria-hidden={true}>×</Text>
      </View>
    </View>
  );
}
