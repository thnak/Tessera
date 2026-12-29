// Behaviour-test fixture: AnimatedIcon. The buttons mount one icon at a time.
import { useState } from "tessera";
import { AnimatedIcon } from "./AnimatedIcon";

export function AnimatedIconFixturePage() {
  const [name, setName] = useState<string>("");
  return (
    <View>
      <AnimatedIcon name={name} label="Status" />
      <AnimatedIcon name="line-md:missing" />
      <View role="button" tabIndex={0} aria-label="Draw" onClick={() => setName("line-md:arrow-up")}>
        <Text>Draw</Text>
      </View>
      <View role="button" tabIndex={0} aria-label="Ring" onClick={() => setName("line-md:bell-loop")}>
        <Text>Ring</Text>
      </View>
      <View role="button" tabIndex={0} aria-label="Clear" onClick={() => setName("")}>
        <Text>Clear</Text>
      </View>
    </View>
  );
}
