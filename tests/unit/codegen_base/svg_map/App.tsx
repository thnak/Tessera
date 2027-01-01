import { useState } from "tessera";

type Leg = { id: int; d: string; done: float; x: float };

export function App() {
  const [legs, setLegs] = useState<Leg[]>([
    { id: 1, d: "M0 10 L20 10", done: 0.25, x: 30 },
    { id: 2, d: "M40 10 L90 10", done: 0.5, x: 60 },
  ]);
  const [arrived, setArrived] = useState(false);
  return (
    <View className="page">
      <svg className="map" viewBox="0 0 100 100" width={100} height={100} fill="none"
        stroke="#ff0000">
        <path d="M0 0 L100 0" />
        {legs.map((leg) => (
          <path key={leg.id} className="leg" d={leg.d} pathLength={1} strokeDasharray={1}
            strokeDashoffset={1 - leg.done} />
        ))}
        <g stroke="#00ff00">
          {legs.map((leg) => (
            <circle key={leg.id} cx={leg.x} cy={50} r={5} />
          ))}
        </g>
        {arrived && <path className="flag" d="M0 90 L100 90" />}
        <path d="M0 99 L100 99" stroke="#0000ff" />
      </svg>
    </View>
  );
}
