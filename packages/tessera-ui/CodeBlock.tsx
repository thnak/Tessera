// SPDX-License-Identifier: MIT

// `CodeBlock`, the multi-line code listing of the Instrument library (docs/specs/components/CodeBlock.md;
// the inline sibling is `Code`). A header bar with an optional `title` (a file name) and `language`
// tag and a built-in `CopyButton`, then one row per entry of `lines` in the mono face, with an optional
// line-number gutter and an inclusive highlighted range (`highlightFrom` to `highlightTo`, 1-based, 0 =
// none). Syntax colouring is out of scope (no highlighter in v1; the lines are plain text). The caller
// splits the source into `lines` (the subset has no string split), and passes the same string to
// `useClipboard` for the copy: `onCopy`, `copied` and `failed` are the `CopyButton` contract (the
// component never writes the clipboard itself). Parts: `tcbk`, `tcbk-header`, `tcbk-title`,
// `tcbk-language`, `tcbk-actions`, `tcbk-body`, `tcbk-row`, `tcbk-num`, `tcbk-line`, `tcbk-hl`,
// `tcbk-nums`/`tcbk-nonums`, from `codeblock.css`.
//
// Accessibility: a `region` named by `title` (else `label`); the body is a `group` named by the same
// text whose rows read as the code in order. The gutter numbers are `aria-hidden` (a reader hears the
// code, not the counting); a highlighted line is marked by a leading glyph and a background, never
// colour alone. A long line scrolls horizontally; it never wraps.

import { CopyButton } from "./CopyButton";

export type CodeBlockProps = {
  label: string;
  lines: string[];
  onCopy: () => void;
  title?: string;
  language?: string;
  showLineNumbers?: boolean;
  highlightFrom?: int;
  highlightTo?: int;
  copyLabel?: string;
  copied?: boolean;
  failed?: boolean;
};

export function CodeBlock({
  label,
  lines,
  onCopy,
  title = "",
  language = "",
  showLineNumbers = true,
  highlightFrom = 0,
  highlightTo = 0,
  copyLabel = "Copy code",
  copied = false,
  failed = false,
}: CodeBlockProps) {
  return (
    <View role="region" aria-label={title !== "" ? title : label} className="tcbk">
      <View className="tcbk-header">
        <Text className="tcbk-title">{title}</Text>
        <Text className="tcbk-language">{language}</Text>
        <View className="tcbk-actions">
          <CopyButton
            label={copyLabel}
            onCopy={() => onCopy()}
            copied={copied}
            failed={failed}
            size="sm"
          />
        </View>
      </View>
      <View
        role="group"
        aria-label={title !== "" ? title : label}
        className={`tcbk-body ${showLineNumbers ? "tcbk-nums" : "tcbk-nonums"}`}
      >
        {lines.map((line, i) => (
          <View
            key={i}
            className={`tcbk-row ${highlightFrom > 0 && i + 1 >= highlightFrom && i + 1 <= highlightTo ? "tcbk-hl" : "tcbk-plain"}`}
          >
            <Text aria-hidden={true} className="tcbk-num">{i + 1}</Text>
            <Text className="tcbk-line">{line === "" ? " " : line}</Text>
          </View>
        ))}
      </View>
    </View>
  );
}
