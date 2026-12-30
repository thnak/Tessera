// ADR-154: records, lists and nullable values under `useStorageJson`. `PrefsOld.tsx` is the earlier
// shape of the same app on the same keys.
import { useStorageJson } from "tessera";

type Window = { width: int; height: int; scale: float };
type Todo = { id: int; title: string; done: boolean; due: string | null };
type Prefs = {
  theme: string;
  window: Window;
  tags: string[];
  nickname: string | null;
  note?: string;
};

export function Prefs() {
  const [prefs, setPrefs] = useStorageJson<Prefs>("p.prefs", {
    theme: "light",
    window: { width: 800, height: 600, scale: 1.5 },
    tags: [],
    nickname: null,
  });
  const [todos, setTodos] = useStorageJson<Todo[]>("p.todos", []);
  const [last, setLast] = useStorageJson<Window | null>("p.last", null);

  return (
    <View automationId="2200">
      <Text automationId="2201">{prefs.theme}</Text>
      <Text automationId="2202">{prefs.window.width}</Text>
      <Text automationId="2203">{prefs.tags.length}</Text>
      <Text automationId="2204">{prefs.nickname === null ? "unnamed" : "named"}</Text>
      <Text automationId="2205">{todos.length}</Text>
      <Text automationId="2206">{last === null ? "none" : "kept"}</Text>
      <Button automationId="2210" onClick={() => setPrefs({ ...prefs, theme: "dark", nickname: "Ada \"A\"" })}>
        Theme
      </Button>
      <Button
        automationId="2211"
        onClick={() => setTodos([...todos, { id: todos.length + 1, title: "tea", done: false, due: null }])}
      >
        Add
      </Button>
      <Button automationId="2212" onClick={() => setLast({ width: 3, height: 4, scale: 0.25 })}>
        Keep
      </Button>
    </View>
  );
}
