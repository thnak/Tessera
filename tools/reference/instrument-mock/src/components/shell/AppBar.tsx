// SPDX-License-Identifier: MIT

// The device's top band: a dark hatched tab hanging from the top edge (asymmetric radius), with a
// chamfered brand mark, the title and a micro subtitle, skewed accent lines, status LEDs and the
// actions. Parts: `tappbar`, `tappbar-brand`, `tappbar-mark`, `tappbar-title`, `tappbar-sub`,
// `tappbar-trace` (decorative lines), `tappbar-leds`, `tappbar-actions`.
// Port note: the top-level `ledClass` map becomes inline ternaries (top-level constants do not
// resolve in values yet), and `tappbar-names` is a View `div` so its title/subtitle spans can carry
// dynamic text (a Text with span children requires static text in V1).
import type { ReactNode } from "react";
import "./shell.css";

export type AppBarLed = { label: string; state: "ok" | "on" | "warn" | "off" };

export type AppBarProps = {
  title: string;
  subtitle: string;
  leds: AppBarLed[];
  actions: ReactNode;
};

export function AppBar({ title, subtitle, leds, actions }: AppBarProps) {
  return (
    <header className="tappbar m-inverse m-hatch">
      <span className="tappbar-trace tappbar-trace-a" aria-hidden="true" />
      <span className="tappbar-trace tappbar-trace-b" aria-hidden="true" />
      <span className="tappbar-trace tappbar-trace-c" aria-hidden="true" />
      <div className="tappbar-brand">
        <span className="tappbar-mark m-chamfer" aria-hidden="true">
          <span className="tappbar-mark-ring" />
        </span>
        <div className="tappbar-names">
          <span className="tappbar-title m-display">{title}</span>
          <span className="tappbar-sub m-micro">{subtitle}</span>
        </div>
      </div>
      <div className="tappbar-actions">
        <ul className="tappbar-leds m-micro" aria-label="Device status">
          {leds.map((l) => (
            <li key={l.label} className="tappbar-led">
              <span
                className={`m-led ${l.state === "ok" ? "m-led-ok" : l.state === "on" ? "m-led-on" : l.state === "warn" ? "m-led-warn" : ""}`}
                aria-hidden="true"
              />
              <span>{l.label}</span>
              <span className="visually-hidden">{l.state === "off" ? " off" : " on"}</span>
            </li>
          ))}
        </ul>
        {actions}
      </div>
    </header>
  );
}
