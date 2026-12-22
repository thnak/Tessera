// Handler loop-control parity sample (issue #1533 slice C): the Run handler walks the numbers
// with `break`/`continue` and an early `return;`; the developer's C++ in Control.cpp does the
// same, and the parity test checks that the evaluator and the generated component agree.

import "./control.css";

export function Control() {
  const [items, setItems] = useState<int[]>([1, 2, 3, 4, 5]);
  const [total, setTotal] = useState<int>(0);
  const [seen, setSeen] = useState<int>(0);
  const [label, setLabel] = useState<string>("idle");

  // Note: bind::run
  const run = (): void => {
    setLabel("running");
    for (const x of items) {
      if (x === 2) {
        continue;
      }
      if (x === 4) {
        break;
      }
      setSeen((s) => s + 1);
      setTotal((t) => t + x);
    }
    if (total === 0) {
      return;
    }
    setLabel("done");
  };

  return (
    <View className="control">
      <Text className="readout">Total: {total}</Text>
      <Button className="primary" onClick={run}>Run</Button>
    </View>
  );
}
