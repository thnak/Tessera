// SPDX-License-Identifier: MIT

// A status label: a small square marker plus text, so status is never colour-only. Parts: `tbadge`
// (`tbadge-neutral|accent|success|warning|danger`), `tbadge-dot`, `tbadge-text`.
// Port note: `children` uses the React spelling the Tessera slot rule accepts (`children?: ReactNode`);
// the root and text wrapper are View `div`s: a Text child cannot take a slot or dynamic children.
import type { ReactNode } from "react";
import "./badge.css";

export type BadgeTone = "neutral" | "accent" | "success" | "warning" | "danger";

export function Badge({ tone = "neutral", children }: { tone?: "neutral" | "accent" | "success" | "warning" | "danger"; children?: ReactNode }) {
  return (
    <div className={`tbadge tbadge-${tone}`}>
      <span className="tbadge-dot" aria-hidden="true" />
      <div className="tbadge-text">{children}</div>
    </div>
  );
}
