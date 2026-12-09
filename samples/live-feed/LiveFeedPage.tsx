// SPDX-License-Identifier: MIT

// The live connection and dynamic style from TSX (ADR-114, ADR-113). The page reads the built-in
// LiveHub: the connection status and the failure count are cells, the latest message of the "orders"
// topic is text, and a button publishes. The meter is the ADR-113 pattern: state reaches the
// stylesheet only through a custom property (`--fill`, read by `width: var(--fill)`) and the connection
// colour through `--tone`, so a status change repaints without a layout and a count change relayouts only
// the meter. Define a LiveHub in the composition root (LiveServiceHub over a LiveService) before mounting.

import { useState, useService, useObservable } from "tessera";

export function LiveFeedPage() {
  const live = useService<LiveHub>();
  const status = useObservable(live.status);
  const online = useObservable(live.connected);
  const tries = useObservable(live.failures);
  const latest = useObservable(live.topic("orders"));
  const seen = useObservable(live.count("orders"));
  const problem = useObservable(live.error);
  const [next, setNext] = useState<int>(1);
  return (
    <View className="lf-page" style={{ "--tone": online ? "var(--success)" : "var(--warning)" }}>
      <Text className="lf-title">Orders feed</Text>
      <Text className="lf-status">{`${status} (${tries} failed attempts)`}</Text>
      <View className="lf-meter"><View className="lf-fill" style={{ "--fill": seen * 20 }} /></View>
      <Text className="lf-latest">{latest}</Text>
      <Text className="lf-error">{problem}</Text>
      <View className="lf-actions">
        <View
          onClick={() => {
            live.connect();
            setNext(next + 1);
          }}
        >
          <Text>Connect</Text>
        </View>
        <View
          onClick={() => {
            live.publish("orders", `{"id":${next}}`);
            setNext(next + 1);
          }}
        >
          <Text>Publish</Text>
        </View>
      </View>
    </View>
  );
}
