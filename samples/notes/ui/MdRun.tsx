// SPDX-License-Identifier: MIT
//
// One run of the markdown-lite preview (src/markdown.cpp): the style is a class of the box
// (`md-k<kind>`), the text is inherited from it, and a line break is an empty full-width box in the
// wrapping row of the preview.

export type MdRunProps = { kind: int; text: string };

export function MdRun({ kind, text }: MdRunProps) {
  return (
    <View className={`md md-k${kind}`}>
      {kind === 4 && <Text className="md-text">{"\u2022"}</Text>}
      {kind !== 6 && kind !== 4 && <Text className="md-text">{text}</Text>}
    </View>
  );
}
