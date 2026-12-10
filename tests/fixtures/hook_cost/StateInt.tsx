export function StateInt() {
  const [n, setN] = useState<int>(0);
  return <View><Text>{n}</Text></View>;
}
