// SPDX-License-Identifier: MIT
//
// The application page of the add-on conformance fixture (ADR-082 slice 7,
// docs/specs/extension-api-v1.md). It uses the add-on's service through `useService`, and its
// classes are styled by the add-on's stylesheet and the application's own sheet in one cascade.

import "./app.css";
import { useState, useService } from "tessera";

export function App() {
  const service = useService<ConformanceService>();
  const [pulses, setPulses] = useState<int>(0);
  return (
    <View className="conformance-panel" automationId="4101">
      <Text automationId="4102">Pulses: {pulses}</Text>
      <Button
        className="conformance-action"
        automationId="4103"
        onClick={() => {
          service.pulse();
          setPulses(pulses + 1);
        }}
      >
        Pulse
      </Button>
      <View className="conformance-override" automationId="4104" />
    </View>
  );
}
