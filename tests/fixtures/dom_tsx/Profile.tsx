// ADR-110 (issue #1527): persisted state. `useStorage` keeps a string under a key (what a port's
// `localStorage.getItem`/`setItem` did), `useStorageJson` a typed scalar as JSON text. Both are
// ordinary state cells to the component; the engine loads them after mount and saves every write.
import { useStorage, useStorageJson } from "tessera";

export function Profile() {
  const [name, setName] = useStorage("profile.name", "anon");
  const [visits, setVisits] = useStorageJson("profile.visits", 0);
  const [dark, setDark] = useStorageJson("profile.dark", false);
  const [ratio, setRatio] = useStorageJson("profile.ratio", 0.5);
  const [motto, setMotto] = useStorageJson("profile.motto", "none");

  return (
    <View automationId="2000">
      <Text automationId="2001">{name}</Text>
      <Text automationId="2002">{visits}</Text>
      <Text automationId="2003">{dark ? "dark" : "light"}</Text>
      <Text automationId="2004">{ratio}</Text>
      <Text automationId="2005">{motto}</Text>
      <TextInput automationId="2006" onChange={(e) => setName(e.value)} />
      <Button
        automationId="2007"
        onClick={() => { setVisits(visits + 1); setDark(!dark); setRatio(0.25); setMotto("say \"hi\""); }}
      >
        Visit
      </Button>
    </View>
  );
}
