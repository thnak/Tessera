// SPDX-License-Identifier: MIT
//
// Live media values in a built app (codegen_media_query_runtime): `useMediaQuery`, `useBreakpoint`
// and `useReducedMotion` with no wiring, one of them in a child mounted by a condition, and the
// values listed as effect dependencies.

import { useEffect, useState, useBreakpoint, useMediaQuery, useReducedMotion } from "tessera";

export function Child() {
  const big = useMediaQuery("(min-width: 900px)");
  return <Text>{big ? "child-big" : "child-small"}</Text>;
}

export function Media() {
  const wide = useMediaQuery("(min-width: 600px)");
  const dark = useMediaQuery("(prefers-color-scheme: dark)");
  const bp = useBreakpoint();
  const still = useReducedMotion();
  const [seen, setSeen] = useState<string>("none");
  const [size, setSize] = useState<string>("none");

  useEffect(() => {
    setSeen(wide ? "wide" : "narrow");
  }, [wide]);
  useEffect(() => {
    setSize(still ? bp + "-still" : bp);
  }, [bp, still]);

  return (
    <View>
      <Text>{wide ? "wide" : "narrow"}</Text>
      <Text>{dark ? "dark" : "light"}</Text>
      <Text>{`bp=${bp}`}</Text>
      <Text>{still ? "still" : "moving"}</Text>
      <Text>{`seen=${seen}`}</Text>
      <Text>{`size=${size}`}</Text>
      {wide && <Child />}
    </View>
  );
}
