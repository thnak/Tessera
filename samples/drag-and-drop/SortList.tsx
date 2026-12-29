// A sortable list (ADR-091, docs/specs/drag-and-drop-v1.md): drag a row by mouse or touch, or focus
// it and press Space, move with the arrows and press Space again. The rows are keyed, so a move
// keeps each row's node, focus and behaviors.
import { useRef, useState, useDraggable, useDropTarget } from "tessera";

function SortRow({ id, onMove }: { id: string; onMove: (source: string) => void }) {
  const row = useRef<View>(null);
  const drag = useDraggable(row, { id: id, group: "rows" });
  const drop = useDropTarget(row, { group: "rows", onDrop: (source) => onMove(source) });

  return (
    <View ref={row} className={drop.over ? "row over" : drag.dragging ? "row dragging" : "row"}>
      <Text className="label">{id}</Text>
    </View>
  );
}

// `onMove` puts the dragged row in the dropped-on row's place, and the others close up around it.
export function SortList() {
  const [items, setItems] = useState<string[]>(["alpha", "bravo", "charlie", "delta"]);

  return (
    <View className="list">
      {items.map((item) => (
        <SortRow
          key={item}
          id={item}
          onMove={(source: string) =>
            setItems([
              ...items.filter((other) => other !== source).slice(
                0,
                items.findIndex((other) => other === item)
              ),
              source,
              ...items.filter((other) => other !== source).slice(
                items.findIndex((other) => other === item)
              ),
            ])}
        />
      ))}
      <Text automationId="1">{items.reduce((all, item) => all + item + " ", "")}</Text>
    </View>
  );
}
