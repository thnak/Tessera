// A page that only reads right once behaviors run: `useElementSize` drives a chain of meters (each
// half as wide as the one above, so several frames must settle) and the scroll offset draws a route
// through `strokeDashoffset`. Used by `tests/gpu/capture_behaviors_tests.cpp`.

export function ScrollRoute() {
  const stage = useRef<View>(null);
  const first = useRef<View>(null);
  const second = useRef<View>(null);
  const third = useRef<View>(null);
  const a = useElementSize(stage);
  const b = useElementSize(first);
  const c = useElementSize(second);
  const d = useElementSize(third);
  const [scroll, setScroll] = useState(0.0);

  return (
    <Scroll className="scroll" onScroll={(e: ScrollEvent) => setScroll(e.offsetY)}>
      <View className="page">
        <View ref={stage} className="stage">
          <svg viewBox="0 0 100 10" width={200} height={20}>
            <path
              d="M0 5 L100 5"
              pathLength={1}
              stroke="#ff0000"
              strokeWidth={6}
              fill="none"
              strokeDasharray={1}
              strokeDashoffset={1 - scroll / 80}
            />
          </svg>
        </View>
        <View ref={first} className="meter" style={{ width: a.width / 2 }} />
        <View ref={second} className="meter" style={{ width: b.width / 2 }} />
        <View ref={third} className="meter" style={{ width: c.width / 2 }} />
        <View className="last" style={{ width: d.width / 2 }} />
        <View className="tail" />
      </View>
    </Scroll>
  );
}
