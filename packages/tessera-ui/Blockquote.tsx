// SPDX-License-Identifier: MIT

// `Blockquote`, a quoted passage of the Instrument library (docs/specs/components/Blockquote.md): a
// leading rule, the quotation in the Children slot and an optional attribution line ("Ada Lovelace").
// Parts: `tbq`, `tbq-rule`, `tbq-body`, `tbq-quote` and `tbq-attribution`, from `blockquote.css`.
//
// Accessibility: a `group` named by `label` (default "Quotation"); the quotation then the attribution
// are read in document order. The rule is decorative (`aria-hidden`). Not focusable. The attribution is
// text, never only styling, so "who said it" survives forced colors.

import { Children } from "tessera";

export type BlockquoteProps = { label?: string; attribution?: string; children: Children };

export function Blockquote({ label = "Quotation", attribution = "", children }: BlockquoteProps) {
  return (
    <View role="group" aria-label={label} className="tbq">
      <View aria-hidden={true} className="tbq-rule" />
      <View className="tbq-body">
        <View className="tbq-quote">{children}</View>
        {attribution !== "" && <Text className="tbq-attribution">{`— ${attribution}`}</Text>}
      </View>
    </View>
  );
}
