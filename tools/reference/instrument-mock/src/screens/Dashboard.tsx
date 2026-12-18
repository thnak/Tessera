// SPDX-License-Identifier: MIT

// Dashboard: key figures, a throughput chart per time range (tabs), and the capture table.
// Port notes: the `data.ts` module (a `.ts` file with `Array.from`/`Math.sin`/`Math.cos` and top-level
// record constants) has no Tessera port shape; its deterministic values are inlined as literal
// arrays, the time range is an index state, and the stat tiles are explicit rather than a top-level
// `stats` object spread. `formatInt`'s comma grouping is dropped (numbers print as values).
import { useState } from "react";
import { BarChart } from "../components/BarChart";
import { Button } from "../components/Button";
import { DataTable } from "../components/DataTable";
import { Panel } from "../components/Panel";
import { StatTile } from "../components/StatTile";
import { Tabs } from "../components/Tabs";
import { Console } from "./Console";
import "./page.css";

export function Dashboard({ onNewCapture }: { onNewCapture: () => void }) {
  const [range, setRange] = useState(0);
  const values1h: float[] = [
    59.0, 60.0, 62.0, 76.0, 80.0, 66.0, 58.0, 60.0, 48.0, 30.0, 29.0, 37.0, 33.0, 32.0, 49.0, 64.0,
    62.0, 66.0, 79.0, 77.0, 60.0, 55.0, 56.0, 41.0, 26.0, 31.0, 38.0, 33.0, 37.0, 57.0,
  ];
  const values24h: float[] = [
    78.0, 69.0, 57.0, 60.0, 54.0, 30.0, 20.0, 27.0, 22.0, 13.0, 26.0, 48.0, 50.0, 52.0, 69.0, 78.0,
    64.0, 54.0, 57.0, 46.0, 23.0, 18.0, 26.0, 21.0,
  ];
  const values7d: float[] = [
    66.0, 51.0, 40.0, 43.0, 45.0, 39.0, 43.0, 59.0, 65.0, 64.0, 72.0, 82.0, 75.0, 64.0, 65.0, 61.0,
    45.0, 38.0, 44.0, 45.0, 40.0, 49.0, 64.0, 67.0, 66.0, 76.0, 81.0, 70.0,
  ];
  const labels1h: string[] = ["-60m", "-45m", "-30m", "-15m", "now"];
  const labels24h: string[] = ["00:00", "06:00", "12:00", "18:00", "24:00"];
  const labels7d: string[] = ["Mon", "Wed", "Fri", "Sun"];
  return (
    <div className="page">
      <div className="page-header">
        <div className="page-heading">
          <span className="m-micro">Monitor / Bench 3</span>
          <h1 className="page-title m-display">Overview</h1>
          <p className="page-subtitle">4 channels · last sync 12:04:31 UTC</p>
        </div>
        <div className="page-actions">
          <Button variant="secondary">Export CSV</Button>
          <Button variant="dark" onClick={onNewCapture}>
            <span className="m-led m-led-warn" aria-hidden="true" />
            New capture
          </Button>
        </div>
      </div>

      <Console />

      <div className="tiles">
        <StatTile
          label="Throughput"
          value="48.2"
          unit="MB/s"
          delta="+6.1% vs prev."
          trend="up"
          upIsGood
        />
        <StatTile
          label="P99 latency"
          value="3.84"
          unit="ms"
          delta="+0.42 ms"
          trend="up"
          upIsGood={false}
        />
        <StatTile
          label="Dropped frames"
          value="1,356"
          delta="-12 vs prev."
          trend="down"
          upIsGood={false}
        />
        <StatTile
          label="Buffer use"
          value="72"
          unit="%"
          delta="steady"
          trend="flat"
          upIsGood
          meter={0.72}
        />
      </div>

      <Tabs
        label="Time range"
        selected={range === 0 ? "1h" : range === 1 ? "24h" : "7d"}
        onSelect={(i: int) => setRange(i)}
        tabs={[
          { id: "1h", label: "Last hour" },
          { id: "24h", label: "24 hours" },
          { id: "7d", label: "7 days" },
        ]}
      >
        <Panel
          index="04"
          title="Throughput"
          meta={`${range === 0 ? "30" : range === 1 ? "24" : "28"} samples · MB/s`}
        >
          {range === 0 ? (
            <BarChart
              label="Throughput"
              values={values1h}
              xLabels={labels1h}
              max={100}
              limit={70}
              unit="MB/s"
            />
          ) : null}
          {range === 1 ? (
            <BarChart
              label="Throughput"
              values={values24h}
              xLabels={labels24h}
              max={100}
              limit={70}
              unit="MB/s"
            />
          ) : null}
          {range === 2 ? (
            <BarChart
              label="Throughput"
              values={values7d}
              xLabels={labels7d}
              max={100}
              limit={70}
              unit="MB/s"
            />
          ) : null}
        </Panel>
      </Tabs>

      <Panel index="05" title="Recent captures" meta="7 rows" flush>
        <DataTable
          caption="Recent captures"
          rows={[
            {
              id: "CAP-0142",
              channel: "bus-a/pressure",
              status: "running",
              samples: 1284500,
              rate: 48000,
              dropped: 0,
              duration: "00:26:45",
            },
            {
              id: "CAP-0141",
              channel: "bus-a/temp",
              status: "running",
              samples: 96320,
              rate: 1000,
              dropped: 2,
              duration: "01:36:20",
            },
            {
              id: "CAP-0140",
              channel: "bus-b/strain-04",
              status: "stalled",
              samples: 410112,
              rate: 12000,
              dropped: 318,
              duration: "00:34:10",
            },
            {
              id: "CAP-0139",
              channel: "bus-b/strain-03",
              status: "done",
              samples: 2880000,
              rate: 12000,
              dropped: 0,
              duration: "04:00:00",
            },
            {
              id: "CAP-0138",
              channel: "bus-c/accel-x",
              status: "failed",
              samples: 1024,
              rate: 96000,
              dropped: 1024,
              duration: "00:00:01",
            },
            {
              id: "CAP-0137",
              channel: "bus-c/accel-y",
              status: "done",
              samples: 5760000,
              rate: 96000,
              dropped: 12,
              duration: "00:01:00",
            },
            {
              id: "CAP-0136",
              channel: "bus-a/pressure",
              status: "done",
              samples: 172800000,
              rate: 48000,
              dropped: 0,
              duration: "01:00:00",
            },
          ]}
        />
      </Panel>
    </div>
  );
}
