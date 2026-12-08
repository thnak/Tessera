// SPDX-License-Identifier: MIT

// `AgendaDot`, one event dot of an `AgendaDay` cell (AgendaDay.tsx, docs/specs/components/AgendaCalendar.md).
// `AgendaDay` writes one per event of the calendar and `show` says whether it belongs to that day and is
// within the dot cap; `at` is the event's index and `kinds` the parallel kind list (1 to 4 pick the
// `tag-dot-1` to `tag-dot-4` colour; 0 or any other is neutral). It exists because the code generator
// allows one list level per template and a kind is read by index with `slice` and `map`. Decorative
// (`aria-hidden`): the day button's name carries the event count. Parts: `tag-dot-slot`, `tag-dot`.

export type AgendaDotProps = { at: int; show: boolean; kinds: int[] };

export function AgendaDot({ at, show, kinds }: AgendaDotProps) {
  return (
    <View aria-hidden={true} className="tag-dot-slot" style={{ display: show ? "flex" : "none" }}>
      {kinds.slice(at, at + 1).map((k) => (
        <View key={k} className={`tag-dot tag-dot-${k > 0 && k < 5 ? k : 0}`} />
      ))}
    </View>
  );
}
