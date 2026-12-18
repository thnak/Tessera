// SPDX-License-Identifier: MIT

// Tabs with automatic activation: one Tab stop, Left/Right (wrapping) and Home/End move and select,
// the RovingFocus primitive's contract. Drawn as a segmented well: the list is a recessed tray and the
// selected tab a raised key with a lit LED. Parts: `ttabs-list`, `ttabs-tab` (selected adds
// `ttabs-tab-selected`), `ttabs-count` (optional mono badge), `ttabs-panel`.
// Port note: the browser `querySelectorAll(...).focus()` move is dropped; the keys still select the
// next tab. `onSelect` carries the tab index (string-valued callback props have no IR form yet, #1091).
import { useId, type ReactNode } from "react";
import "./tabs.css";

export type TabItem = { id: string; label: string; count?: int };

export type TabsProps = {
  label: string;
  tabs: TabItem[];
  selected: string;
  onSelect: (index: int) => void;
  children?: ReactNode;
};

export function Tabs({ label, tabs, selected, onSelect, children }: TabsProps) {
  const base = useId();
  return (
    <div className="ttabs">
      <div className="ttabs-list m-recess" role="tablist" aria-label={label}>
        {tabs.map((t, i) => (
          <button
            key={t.id}
            type="button"
            role="tab"
            id={`${base}-tab-${t.id}`}
            aria-selected={t.id === selected}
            aria-controls={`${base}-panel`}
            aria-label={t.label}
            className={`ttabs-tab ${t.id === selected ? "ttabs-tab-selected" : ""}`}
            onClick={() => onSelect(i)}
            onKeyDown={(e) => {
              const last = tabs.length - 1;
              const next =
                e.key === "ArrowRight"
                  ? (i === last ? 0 : i + 1)
                  : e.key === "ArrowLeft"
                    ? (i === 0 ? last : i - 1)
                    : e.key === "Home"
                      ? 0
                      : e.key === "End"
                        ? last
                        : -1;
              if (next >= 0) {
                e.preventDefault();
                onSelect(next);
              }
            }}
          >
            <span className={`m-led ${t.id === selected ? "m-led-on" : ""}`} aria-hidden="true" />
            {t.label}
            {t.count ? <span className="ttabs-count mono">{t.count}</span> : null}
          </button>
        ))}
      </div>
      <div
        className="ttabs-panel"
        role="tabpanel"
        id={`${base}-panel`}
        aria-labelledby={`${base}-tab-${selected}`}
      >
        {children}
      </div>
    </div>
  );
}
