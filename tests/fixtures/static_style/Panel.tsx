// The fixture of the build-time names test (ADR-120): literal and closed dynamic class lists, and a
// literal id, plus two literal DOM queries. The compiler turns each literal into a constant handle and the ternary into a choice
// between two of them, so flipping `on` allocates nothing and interns nothing.

export function Panel() {
  const [on, setOn] = useState<bool>(false);
  // Literal queries are resolved by the compiler against this component's own JSX (ADR-120
  // decision 5): each becomes an ordinary ref, so neither costs anything at run time.
  const hero = document.getElementById("hero");
  const toggle = document.querySelector("view > button");

  return (
    <View id="hero" className="panel primary" automationId="2001">
      <View className={on ? "inner on" : "inner"} automationId="2002" />
      <Button automationId="2003" onClick={() => { setOn(!on); }}>
        Toggle
      </Button>
    </View>
  );
}
