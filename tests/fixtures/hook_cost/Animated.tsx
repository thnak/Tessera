export function Animated() {
  const fade = useAnimatedValue(1.0);
  return <View style={{ opacity: fade }}><Text>x</Text></View>;
}
