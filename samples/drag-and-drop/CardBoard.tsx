// A two-column board (ADR-091): a card dragged onto the other column moves there. The column is the
// drop target and the card only a source; `onDragEnd` tells the source whether a target took it.
import { useRef, useState, useDraggable, useDropTarget } from "tessera";

function Card({ id, onEnd }: { id: string; onEnd: (outcome: string) => void }) {
  const card = useRef<View>(null);
  const drag = useDraggable(card, {
    id: id,
    group: "cards",
    onDragEnd: (source, dropped) => onEnd(dropped ? "moved " + source : "kept " + source),
  });

  return (
    <View ref={card} className={drag.dragging ? "card dragging" : "card"}><Text>{id}</Text></View>
  );
}

export function CardBoard() {
  const [todo, setTodo] = useState<string[]>(["write", "review"]);
  const [done, setDone] = useState<string[]>(["plan"]);
  const [last, setLast] = useState<string>("none");
  const left = useRef<View>(null);
  const right = useRef<View>(null);
  const finish = (id: string) => {
    if (!done.includes(id)) {
      setTodo(todo.filter((card) => card !== id));
      setDone([...done, id]);
    }
  };
  const reopen = (id: string) => {
    if (!todo.includes(id)) {
      setDone(done.filter((card) => card !== id));
      setTodo([...todo, id]);
    }
  };
  const ended = (outcome: string) => {
    setLast(outcome);
  };
  const toTodo = useDropTarget(left, { group: "cards", onDrop: reopen });
  const toDone = useDropTarget(right, { group: "cards", onDrop: finish });

  return (
    <View className="board">
      <View ref={left} className={toTodo.over ? "column over" : "column"} windowing="off">
        {todo.map((item) => <Card key={item} id={item} onEnd={ended} />)}
      </View>
      <View ref={right} className={toDone.over ? "column over" : "column"} windowing="off">
        {done.map((item) => <Card key={item} id={item} onEnd={ended} />)}
      </View>
      <Text>
        {todo.reduce((all, item) => all + item + " ", "") + "| " + done.reduce(
          (all, item) => all + item + " ",
          ""
        ) + "| " + last}
      </Text>
    </View>
  );
}
