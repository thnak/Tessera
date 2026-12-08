// SPDX-License-Identifier: MIT

// `AgendaItem`, one row of the agenda list of an `AgendaCalendar` (AgendaCalendar.tsx,
// docs/specs/components/AgendaCalendar.md). `AgendaCalendar` writes one per entry of `agendaLabels`;
// `at` is the entry's index, `days` the parallel `agendaDays` list and `sel` the selected day: the row
// is present only when `days` at `at` equals `sel` (a `slice` then `filter`, no indexing in the subset).
// `kinds` is the optional parallel kind list (1 to 4 colour the marker `tag-dot-1` to `tag-dot-4`, else
// neutral). The marker is decorative; the label is the row's text. Parts: `tag-item`, `tag-item-text`.

export type AgendaItemProps = { text: string; at: int; days: int[]; kinds: int[]; sel: int };

export function AgendaItem({ text, at, days, kinds, sel }: AgendaItemProps) {
  const show = length(days.slice(at, at + 1).filter((d) => d === sel)) > 0;
  return (
    <View role="listitem" className="tag-item" style={{ display: show ? "flex" : "none" }}>
      {show && (
        <View aria-hidden={true} className="tag-item-mark">
          {kinds.slice(at, at + 1).map((k) => (
            <View key={k} className={`tag-dot tag-dot-${k > 0 && k < 5 ? k : 0}`} />
          ))}
        </View>
      )}
      {show && <Text className="tag-item-text">{text}</Text>}
    </View>
  );
}
