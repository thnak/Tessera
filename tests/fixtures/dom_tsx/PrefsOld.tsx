// The earlier shape of `Prefs.tsx` on the same key (ADR-154): no `height`, `tags` or `nickname`.
// Over the newer text it is the downgrade case, and over its own text the upgrade case.
import { useStorageJson } from "tessera";

type Window = { width: int };
type Prefs = { theme: string; window: Window };

export function PrefsOld() {
  const [prefs, setPrefs] = useStorageJson<Prefs>("p.prefs", { theme: "light", window: { width: 1 } });

  return (
    <View automationId="2300">
      <Text automationId="2301">{prefs.theme}</Text>
      <Text automationId="2302">{prefs.window.width}</Text>
      <Button automationId="2303" onClick={() => setPrefs({ ...prefs, theme: "old" })}>
        Change
      </Button>
    </View>
  );
}
