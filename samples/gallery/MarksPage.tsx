// SPDX-License-Identifier: MIT

// The marks gallery page: the small data marks a caller lays out itself (ChartSwatch, ChartErrorBar,
// ChartCandlestick), the LiveCapsule slot content (CapsuleStatus), the SankeyChart surface box (filled by
// ChartsHost on the native build) and the Map frame. No Tessera build ships map tiles or a surface host for
// `MapView` yet (docs/specs/components/Map.md section 9), so the map shows its frame, zoom buttons and credit
// line only.

import { useState } from "tessera";
import { CapsuleStatus } from "./CapsuleStatus";
import { ChartCandlestick } from "./ChartCandlestick";
import { ChartErrorBar } from "./ChartErrorBar";
import { ChartSwatch } from "./ChartSwatch";
import { Map } from "./Map";
import { SankeyChart } from "./SankeyChart";

export function MarksPage() {
  const [zoom, setZoom] = useState<int>(3);
  return (
    <View className="g-page">
      <Text className="g-title">ChartSwatch, CapsuleStatus</Text>
      <View className="g-row">
        <ChartSwatch series={1} />
        <Text>EU</Text>
        <ChartSwatch series={2} />
        <Text>US</Text>
        <ChartSwatch series={3} />
        <Text>APAC</Text>
        <ChartSwatch series={4} />
        <Text>LATAM</Text>
      </View>
      <View className="g-row">
        <CapsuleStatus label="Recording" tone="danger" />
        <CapsuleStatus label="Synced" tone="success" />
        <CapsuleStatus label="Low battery" tone="warning" />
        <CapsuleStatus label="Timer" />
        <CapsuleStatus label="No dot" dot={false} />
      </View>
      <Text className="g-title">ChartErrorBar, ChartCandlestick</Text>
      <View className="g-columns">
        <View role="group" aria-label="Latency by region" className="g-plot">
          <ChartErrorBar label="EU" value={42} lower={30} upper={55} series={1} />
          <ChartErrorBar label="US" value={60} lower={52} upper={70} series={2} />
          <ChartErrorBar label="APAC" value={75} lower={48} upper={96} series={3} />
        </View>
        <View role="group" aria-label="Daily price" className="g-plot">
          <ChartCandlestick label="Mon" open={30} high={62} low={22} close={54} />
          <ChartCandlestick label="Tue" open={54} high={70} low={40} close={44} />
          <ChartCandlestick label="Wed" open={44} high={90} low={44} close={82} />
          <ChartCandlestick label="Thu" open={82} high={88} low={70} close={82} />
        </View>
      </View>
      <Text className="g-title">SankeyChart (surface, filled by ChartSurfaceHost)</Text>
      <SankeyChart label="Household budget" id="budget-sankey" />
      <Text className="g-title">Map (frame; the app supplies MapView and tiles)</Text>
      <Map
        label="Office map"
        id="office-map"
        attribution="No tile source"
        onZoomIn={() => setZoom(clamp(zoom + 1, 0, 19))}
        onZoomOut={() => setZoom(clamp(zoom - 1, 0, 19))}
      />
      <Text className="g-note">Requested zoom {zoom}</Text>
    </View>
  );
}
