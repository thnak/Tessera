// SPDX-License-Identifier: MIT

// `PowerSearchTokens`, the token list of a `PowerSearch` (PowerSearch.tsx, docs/specs/components/
// PowerSearch.md): a presentational `list` of `listitem`s, each holding one `PowerSearchToken`.
// It takes the record token list as an ordinary list prop, so the list is iterated as a plain
// reference in both the uncontrolled and the controlled owner. The edit and remove callbacks
// report the token's 1-based position; the owner reads the token's records for the editor fields.
// Parts: `tps-tokens`, `tps-item` from `powersearch.css`; tokens are `PowerSearchToken`'s.

import type { PowerSearchTokenRec } from "./PowerSearchToken";
import { PowerSearchToken } from "./PowerSearchToken";

export type PowerSearchTokensProps = {
  listLabel: string;
  tokens?: PowerSearchTokenRec[];
  disabled?: boolean;
  onEdit?: (position: int) => void;
  onRemove?: (position: int) => void;
};

export function PowerSearchTokens({
  listLabel,
  tokens = [],
  disabled = false,
  onEdit,
  onRemove,
}: PowerSearchTokensProps) {
  return (
    <View role="list" aria-label={listLabel} className="tps-tokens">
      {tokens.map((token, i) => (
        <View key={i} role="listitem" className="tps-item">
          <PowerSearchToken
            label={token.label}
            disabled={disabled}
            onEdit={() => onEdit && onEdit(i + 1)}
            onRemove={() => onRemove && onRemove(i + 1)}
          />
        </View>
      ))}
    </View>
  );
}
