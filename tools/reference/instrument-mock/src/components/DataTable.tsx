// SPDX-License-Identifier: MIT

// A dense read-only table with sortable columns. Real <table> semantics; sort state is
// aria-sort on the header cell and the header is a button. Numeric columns are mono, tabular and
// end-aligned. Parts: `ttable-scroll` (horizontal overflow host), `ttable`, `ttable-head`,
// `ttable-th`, `ttable-sort`, `ttable-row`, `ttable-cell` (`ttable-num` for numbers).
// Port note: the generic `<Row>` component, per-column `render` callbacks and `rowKey` callback are
// replaced by a concrete capture-row table with fixed columns (a component whose props mention its
// own type parameter does not lower yet; callback props returning ReactNode/string have no IR form).
// The sort toggle and `formatInt` comma grouping are dropped; numeric cells print the value.
import { Badge } from "./Badge";
import "./table.css";

export type CaptureRow = {
  id: string;
  channel: string;
  status: string;
  samples: int;
  rate: int;
  dropped: int;
  duration: string;
};

export type DataTableProps = {
  caption: string;
  rows: CaptureRow[];
};

export function DataTable({ caption, rows }: DataTableProps) {
  return (
    <div className="ttable-scroll">
      <table className="ttable">
        <caption className="visually-hidden">{caption}</caption>
        <thead className="ttable-head">
          <tr>
            <th scope="col" className="ttable-th">Capture</th>
            <th scope="col" className="ttable-th">Channel</th>
            <th scope="col" className="ttable-th">Status</th>
            <th scope="col" className="ttable-th ttable-num">Samples</th>
            <th scope="col" className="ttable-th ttable-num ttable-wide">Rate Hz</th>
            <th scope="col" className="ttable-th ttable-num">Dropped</th>
            <th scope="col" className="ttable-th ttable-num ttable-wide">Duration</th>
          </tr>
        </thead>
        <tbody>
          {rows.map((row, i) => (
            <tr key={row.id} className={`ttable-row ${i === rows.length - 1 ? "ttable-row-last" : ""}`}>
              <td className="ttable-cell"><span className="mono">{row.id}</span></td>
              <td className="ttable-cell">{row.channel}</td>
              <td className="ttable-cell">
                <Badge
                  tone={
                    row.status === "running"
                      ? "accent"
                      : row.status === "done"
                        ? "success"
                        : row.status === "stalled"
                          ? "warning"
                          : "danger"
                  }
                >
                  {row.status}
                </Badge>
              </td>
              <td className="ttable-cell ttable-num mono">{row.samples}</td>
              <td className="ttable-cell ttable-num mono ttable-wide">{row.rate}</td>
              <td className="ttable-cell ttable-num mono">{row.dropped}</td>
              <td className="ttable-cell ttable-num mono ttable-wide">{row.duration}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}
