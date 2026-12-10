export function Ref() {
  const box = useRef<View>(null);
  return <View ref={box}><Text>x</Text></View>;
}
