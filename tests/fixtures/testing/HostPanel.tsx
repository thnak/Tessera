// A screen that uses the two DOM substitutes whose value comes from the window host
// (docs/specs/dom-substitutes-v1.md section 9): `useElementSize` reads the border box of a node from
// the host's layout read model, `useDocumentTitle` writes the window title through the host's
// title sink, and `useWindowEvent` runs a handler when the host reports a resize. Used by `tests/unit/testing/host_wiring_tests.cpp`, which mounts it on `TestApp`
// (the same services a `WindowHost` supplies) and checks both end to end.

export function HostPanel() {
  const [title, setTitle] = useState<string>("Inbox");
  const box = useRef<View>(null);
  const size = useElementSize(box);
  useDocumentTitle({ title: title });
  const [resizes, setResizes] = useState<int>(0);
  useWindowEvent("resize", () => setResizes(resizes + 1));

  return (
    <View automationId="2001">
      <View ref={box} automationId="2002" style={{ width: 120, height: 40 }} />
      <Text automationId="2003">{size.width}</Text>
      <Text automationId="2004">{size.height}</Text>
      <Text automationId="2006">{resizes}</Text>
      <Button automationId="2005" onClick={() => setTitle("Sent")}>
        Send
      </Button>
    </View>
  );
}
