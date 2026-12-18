// SPDX-License-Identifier: MIT

// The bottom band: a dark tab rising from the device's bottom edge (the app bar mirrored), short mono
// facts with LEDs, separated by engraved seams. Items marked `secondary` drop below the sm breakpoint.
// Parts: `tstatusbar`, `tstatusbar-item` (`tstatusbar-secondary`), `tstatusbar-spacer`.
// Port note: the `render` function reference in `.map(render)` becomes an inline arrow (Tessera
// `.map` takes one arrow), the `dots` map becomes an inline ternary, and each item is a View `div`
// because it holds an LED span next to dynamic text.
import "./shell.css";

export type StatusItem = { text: string; dot?: "ok" | "warn" | "error"; secondary?: boolean; end?: boolean };

export function StatusBar({ items }: { items: StatusItem[] }) {
  const start = items.filter((i) => !i.end);
  const end = items.filter((i) => i.end);
  return (
    <footer className="tstatusbar m-inverse m-micro" role="status" aria-live="polite">
      {start.map((i, idx) => (
        <div
          key={i.text}
          className={`tstatusbar-item ${i.secondary ? "tstatusbar-secondary" : ""} ${idx > 0 ? "tstatusbar-item-seam" : ""}`}
        >
          {i.dot ? (
            <span
              className={`m-led ${i.dot === "ok" ? "m-led-ok" : i.dot === "warn" ? "m-led-warn" : i.dot === "error" ? "m-led-warn" : ""}`}
              aria-hidden="true"
            />
          ) : null}
          <span>{i.text}</span>
        </div>
      ))}
      <span className="tstatusbar-spacer" />
      {end.map((i, idx) => (
        <div
          key={i.text}
          className={`tstatusbar-item ${i.secondary ? "tstatusbar-secondary" : ""} ${idx > 0 ? "tstatusbar-item-seam" : ""}`}
        >
          {i.dot ? (
            <span
              className={`m-led ${i.dot === "ok" ? "m-led-ok" : i.dot === "warn" ? "m-led-warn" : i.dot === "error" ? "m-led-warn" : ""}`}
              aria-hidden="true"
            />
          ) : null}
          <span>{i.text}</span>
        </div>
      ))}
    </footer>
  );
}
