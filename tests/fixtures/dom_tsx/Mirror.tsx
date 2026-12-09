// A second component on the key `Profile` writes: a write in one is seen by the other, the way a
// `storage` event reaches another document.
import { useStorage } from "tessera";

export function Mirror() {
  const [name, setName] = useStorage("profile.name", "anon");

  return (
    <View automationId="2100">
      <Text automationId="2101">{name}</Text>
      <Button automationId="2102" onClick={() => setName("mirror")}>
        Rename
      </Button>
    </View>
  );
}
