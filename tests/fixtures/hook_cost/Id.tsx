export function Id() {
  const id = useId();
  return <View><Text>{id}</Text></View>;
}
