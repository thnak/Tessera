// ADR-110 (issue #1527): `useIntersection` (the `IntersectionObserver` substitute),
// `ref.scrollIntoView()` and `useClipboardRead` (`navigator.clipboard.readText()`) in one screen.
import { useRef, useState, useIntersection, useClipboardRead } from "tessera";

export function Feed() {
  const first = useRef<Element>(null);
  const last = useRef<Element>(null);
  const seen = useIntersection(last, { threshold: 0.5 });
  const [paste, setPaste] = useState<bool>(false);
  const clip = useClipboardRead({ active: paste });

  return (
    <View>
      <Scroll axis="y" className="viewport" automationId="3000">
        <View className="row" ref={first} automationId="3001" />
        <View className="row" automationId="3002" />
        <View className="row" ref={last} automationId="3003" />
      </Scroll>
      <Text automationId="3010">{seen.visible ? "last visible" : "last hidden"}</Text>
      <Button automationId="3011" onClick={() => last.scrollIntoView()}>Reveal</Button>
      <Button automationId="3012" onClick={() => first.scrollIntoView()}>Top</Button>
      <Button automationId="3013" onClick={() => setPaste(!paste)}>Paste</Button>
      <Text automationId="3014">{clip.read ? clip.text : clip.failed ? "paste failed" : "paste idle"}</Text>
    </View>
  );
}
