// SPDX-License-Identifier: MIT

// The map chart gallery page (docs/design/chart-map-family.md): six `Chart` surface boxes, each
// written as `<Chart type options series />` with the map records: a choropleth with a sequential
// scale, a bubble map, a hex tile map, a pixel map with range colours, arcs and a route with flow
// beads, and a choropleth of the drilled child map. Developer C++ turns the records into a
// `MapSpec` (`map_spec_from_records`) and fills each box with `ChartSurface::make_map` plus
// `ChartSurfaceHost::attach_by_id`. The geometry is the sample archipelago of the built-in pack
// (invented, original). Pixels are covered by the `chart_map_golden` lavapipe goldens
// (tests/golden/baseline/chart_map/).

import { Chart } from "./Chart";

export function ChartMapsPage() {
  return (
    <View className="g-page">
      <Text className="g-title">
        Chart: choropleth, bubble, hex and pixel maps, arcs, drilldown
      </Text>
      <Chart
        label="Visits by region"
        id="map-choropleth"
        type="choropleth"
        series={[
          {
            name: "Visits",
            regions: [
              { key: "ALD", value: 18 },
              { key: "BRN", value: 42 },
              { key: "COR", value: 27 },
              { key: "DUN", value: 6 },
              { key: "EMB", value: 64 },
              { key: "FAL", value: 35 },
              { key: "GLE", value: 12 },
              { key: "HAR", value: 51 },
              { key: "IVY", value: 22 },
            ],
          },
        ]}
        options={{
          title: { text: "Visits by region" },
          dataLabels: { enabled: true },
          animations: { enabled: true, speed: 600 },
          geo: { label: "Isles", low: "#E1ECFC", high: "#0C4A9E" },
        }}
      />
      <Chart
        label="Orders by region and harbour"
        id="map-bubble"
        type="bubbleMap"
        series={[
          {
            name: "Orders",
            regions: [
              { key: "ALD", value: 120 },
              { key: "BRN", value: 300 },
              { key: "HAR", value: 450 },
              { key: "port-emb", value: 650 },
              { key: "port-gle", value: 90 },
            ],
          },
        ]}
        options={{ title: { text: "Orders" }, geo: { maxRadius: 22 } }}
      />
      <Chart
        label="Visits as a hex tile map"
        id="map-hex"
        type="choropleth"
        series={[
          {
            name: "Visits",
            regions: [
              { key: "ALD", value: 18 },
              { key: "BRN", value: 42 },
              { key: "COR", value: 27 },
              { key: "DUN", value: 6 },
              { key: "EMB", value: 64 },
              { key: "FAL", value: 35 },
              { key: "GLE", value: 12 },
              { key: "HAR", value: 51 },
              { key: "IVY", value: 22 },
            ],
          },
        ]}
        options={{
          title: { text: "Hex tile map" },
          dataLabels: { enabled: true },
          geo: { layout: "hex" },
        }}
      />
      <Chart
        label="Visits as a pixel map with ranges"
        id="map-pixel"
        type="choropleth"
        series={[
          {
            name: "Visits",
            regions: [
              { key: "ALD", value: 18 },
              { key: "BRN", value: 42 },
              { key: "COR", value: 27 },
              { key: "DUN", value: 6 },
              { key: "EMB", value: 64 },
              { key: "FAL", value: 35 },
              { key: "GLE", value: 12 },
              { key: "HAR", value: 51 },
              { key: "IVY", value: 22 },
            ],
          },
        ]}
        options={{
          title: { text: "Pixel map, ranges" },
          geo: {
            layout: "pixel",
            ranges: [
              { from: 0, to: 19, color: "#C6DBEF", name: "low" },
              { from: 20, to: 44, color: "#6BAED6", name: "mid" },
              { from: 45, to: 100, color: "#08519C", name: "high" },
            ],
          },
        }}
      />
      <Chart
        label="Shipping routes"
        id="map-arcs"
        type="arcs"
        series={[
          {
            name: "Shipping",
            flows: [
              { from: "port-ald", to: "port-ivy", value: 100 },
              { from: "port-brn", to: "port-gle", value: 40 },
              { from: "port-cor", to: "port-ald", value: 65, straight: true },
              {
                from: "port-emb",
                to: "port-cor",
                value: 30,
                name: "Ferry",
                via: [{ lon: 8, lat: 9 }],
              },
            ],
          },
        ]}
        options={{
          title: { text: "Shipping routes" },
          dataLabels: { enabled: true },
          animations: { enabled: true },
          geo: { beads: 3 },
        }}
      />
      <Chart
        label="Aldmoor districts"
        id="map-drill"
        type="choropleth"
        series={[
          {
            name: "Visits",
            regions: [
              { key: "ALD-1", value: 4 },
              { key: "ALD-2", value: 9 },
              { key: "ALD-3", value: 6 },
              { key: "ALD-4", value: 1 },
            ],
          },
        ]}
        options={{
          title: { text: "Aldmoor districts" },
          geo: { geometry: "isles-ald", drilldown: false },
        }}
      />
      <Chart
        label="Harbour orders, clustered"
        id="map-cluster"
        type="bubbleMap"
        series={[
          {
            name: "Orders",
            regions: [
              { key: "port-ald", value: 12 },
              { key: "port-brn", value: 30 },
              { key: "port-cor", value: 8 },
              { key: "port-emb", value: 21 },
              { key: "port-gle", value: 5 },
              { key: "port-ivy", value: 17 },
            ],
          },
        ]}
        options={{
          title: { text: "Harbour orders, clustered" },
          geo: { cluster: true, clusterSize: 90, clusterShape: "hex", clusterMin: 2 },
        }}
      />
    </View>
  );
}
