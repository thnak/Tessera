// Block-body `useMemo` parity sample (issue #1533 slice D): the score label is a branching
// block memo folded to one conditional expression; the developer's C++ in Score.cpp computes
// the same branching inline, and the parity test checks that the evaluator and the generated
// component agree on every click.

import "./score.css";

export function Score() {
  const [score, setScore] = useState<int>(0);
  const [label, setLabel] = useState<string>("idle");

  const verdict = useMemo(() => {
    const doubled = score * 2;
    if (doubled >= 20) {
      return "high";
    }
    if (doubled >= 10) {
      return "mid";
    }
    return "low";
  }, [score]);

  // Note: bind::bump
  const bump = (): void => {
    setScore(score + 4);
    setLabel(verdict);
  };

  return (
    <View className="board">
      <Text className="readout">Score: {score} {label}</Text>
      <Button className="primary" onClick={bump}>Bump</Button>
    </View>
  );
}
