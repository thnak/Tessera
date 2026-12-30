// Components that mount after the first layout and measure themselves: `onSizeChange`,
// `useElementSize` and `useIntersection` each have to report their first observation without
// another layout being caused by something else. Used by `tests/unit/testing/late_observer_tests.cpp`.

function Measured() {
  const [width, setWidth] = useState<float>(0.0);
  const box = useRef<View>(null);
  const size = useElementSize(box);
  const seen = useIntersection(box, { threshold: 0.5 });

  return (
    <View
      ref={box}
      style={{ width: 120, height: 40 }}
      onSizeChange={(e: SizeChangeEvent) => setWidth(e.width)}
    >
      <Text automationId="3002">{width}</Text>
      <Text automationId="3003">{size.width}</Text>
      <Text automationId="3004">{seen.ratio}</Text>
    </View>
  );
}

export function LatePanel() {
  const [open, setOpen] = useState<bool>(false);

  return (
    <View automationId="3000">
      <Button automationId="3001" onClick={() => setOpen(true)}>Open</Button>
      {open && <Measured />}
    </View>
  );
}
