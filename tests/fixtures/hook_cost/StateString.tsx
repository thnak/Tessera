export function StateString() {
  const [s, setS] = useState<string>("");
  return <View><Text>{s}</Text></View>;
}
