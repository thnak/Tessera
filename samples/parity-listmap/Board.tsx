// Value `.map`/`.reduce` parity sample (issue #1533): the Sum handler computes the derived
// ids with a value map and the total with reduce; the developer's C++ in Board.cpp does the
// same, and the parity test checks that the evaluator and the generated component agree.

import "./board.css";

export type Row = { id: int; label: string };

export function Board() {
  const [rows, setRows] = useState<Row[]>([
    { id: 3, label: "c" },
    { id: 1, label: "a" },
    { id: 2, label: "b" },
  ]);
  const [ids, setIds] = useState<int[]>([]);
  const [total, setTotal] = useState<int>(0);

  // Note: bind::sum
  const sum = (): void => {
    setIds(rows.map((r) => r.id));
    setTotal(rows.reduce((acc, r) => acc + r.id, 0));
  };

  return (
    <View className="board">
      <Text className="readout">Total: {total}</Text>
      <Button className="primary" onClick={sum}>Sum</Button>
    </View>
  );
}
