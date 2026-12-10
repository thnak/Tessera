export function StateBool() {
  const [on, setOn] = useState<bool>(false);
  return <View>{on && <Text>x</Text>}</View>;
}
