// SPDX-License-Identifier: MIT

// The Assets panel (#581, `view.assets`): a dock panel in the side bar group. The project's images and fonts,
// the references to the selected one (a click opens the span in the editor), a dry run of a rename and a check of
// a file picked from disk (format, size, dimensions, font family and license). The work runs in the `assets`
// worker (`page-assets.ts`); this file only draws the handle it is given.
//
// Keyboard: Tab through the list, the fields and the buttons; Enter in the rename field previews; Arrow keys move
// between assets. Outcomes are announced through one polite live region.

import { useState, type KeyboardEvent, type ReactNode } from "react";
import type { AssetInfo } from "../lib/asset-client";
import type { AssetsHandle } from "../page-assets";

const kib = (bytes: number): string => (bytes / 1024).toFixed(1) + " KiB";

/** One line per fact the file carries, in the order the person looks for them. */
export function infoLines(info: AssetInfo): string[] {
  const lines: string[] = [];
  lines.push((info.format ?? info.class).toUpperCase() + ", " + kib(info.bytes));
  if (info.width !== undefined && info.height !== undefined) {
    lines.push(info.width + " x " + info.height + " px");
  }
  if (info.family !== undefined) {
    lines.push(info.family + (info.style !== undefined ? " " + info.style : ""));
  }
  if (info.license !== undefined) {
    lines.push("License: " + info.license);
  }
  if (info.licenseUrl !== undefined) {
    lines.push("License URL: " + info.licenseUrl);
  }
  if (info.copyright !== undefined) {
    lines.push(info.copyright);
  }
  if (info.symbols !== undefined) {
    lines.push(info.symbols.length + " icons: " + info.symbols.slice(0, 12).join(", ") + (info.symbols.length > 12 ? ", ..." : ""));
  }
  if (info.note !== undefined) {
    lines.push(info.note);
  }
  return lines;
}

function moveFocus(event: KeyboardEvent<HTMLElement>): void {
  const key = event.key;
  if (key !== "ArrowDown" && key !== "ArrowUp") {
    return;
  }
  const rows = Array.from(event.currentTarget.querySelectorAll<HTMLElement>("[data-asset-row]"));
  const index = rows.indexOf(document.activeElement as HTMLElement);
  if (rows.length === 0) {
    return;
  }
  event.preventDefault();
  rows[Math.min(Math.max(index + (key === "ArrowDown" ? 1 : -1), 0), rows.length - 1)].focus();
}

export function AssetsPanel({ assets, visible }: { assets: AssetsHandle; visible: boolean }): ReactNode {
  const [to, setTo] = useState("");
  if (!visible) {
    return <section className="assets" id="assets-panel" hidden />;
  }
  const { plan, checked } = assets;
  return (
    <section className="assets" id="assets-panel" aria-label="Assets">
      <ul className="assets-list" role="listbox" aria-label="Project assets" onKeyDown={moveFocus}>
        {assets.rows.length === 0 && <li className="assets-none">No images or fonts in this project.</li>}
        {assets.rows.map((row) => (
          <li
            key={row.path}
            role="option"
            aria-selected={row.path === assets.selected}
            tabIndex={0}
            data-asset-row=""
            className={row.path === assets.selected ? "assets-row assets-row-on" : "assets-row"}
            onClick={() => assets.select(row.path)}
            onKeyDown={(event) => {
              if (event.key === "Enter" || event.key === " ") {
                event.preventDefault();
                assets.select(row.path);
              }
            }}
          >
            <span className="assets-class">{row.class}</span> {row.path}
          </li>
        ))}
      </ul>
      {assets.selected !== "" && (
        <div className="assets-detail">
          <h3 className="assets-title">References to {assets.selected}</h3>
          {assets.references === null ? (
            <p className="assets-note">Looking...</p>
          ) : assets.references.length === 0 ? (
            <p className="assets-note">Nothing in source or CSS refers to this file.</p>
          ) : (
            <ul className="assets-refs">
              {assets.references.map((reference) => (
                <li key={reference.path + ":" + reference.offset}>
                  <button type="button" className="assets-ref" onClick={() => assets.open(reference)}>
                    {reference.path}:{reference.line}:{reference.column} <span className="assets-kind">{reference.kind}</span>
                  </button>
                </li>
              ))}
            </ul>
          )}
          <form
            className="assets-rename"
            onSubmit={(event) => {
              event.preventDefault();
              assets.previewRename(to);
            }}
          >
            <input
              className="assets-input"
              type="text"
              spellCheck={false}
              aria-label="New path for the asset"
              placeholder="new/path.png"
              value={to}
              onChange={(event) => setTo(event.target.value)}
            />
            <button type="submit" className="assets-button">Preview rename</button>
          </form>
          {plan !== null && (
            <div className="assets-plan">
              <p>
                {plan.ok ? "Renaming to " + plan.to + " would update " + plan.references + (plan.references === 1 ? " reference." : " references.") : plan.reason}
              </p>
              {plan.ok && plan.warnings.map((warning) => <p key={warning} className="assets-warn">{warning}</p>)}
              {plan.ok && <p className="assets-note">Moving the file itself needs the byte plane of the project folder; nothing was changed.</p>}
            </div>
          )}
        </div>
      )}
      <div className="assets-check">
        <label className="assets-pick">
          Check a file
          <input
            type="file"
            accept="image/*,.ttf,.otf,.woff,.woff2,.ttc"
            className="assets-file"
            onChange={(event) => {
              const file = event.target.files?.[0];
              if (file !== undefined) {
                assets.check(file);
              }
              event.target.value = "";
            }}
          />
        </label>
        {checked !== null && (
          <div className="assets-info">
            <h3 className="assets-title">{checked.name}</h3>
            <ul>
              {infoLines(checked.info).map((line) => <li key={line}>{line}</li>)}
            </ul>
            {checked.info.warnings.map((warning) => <p key={warning} className="assets-warn">{warning}</p>)}
          </div>
        )}
      </div>
      <p className="assets-status" role="status" aria-live="polite">{assets.message}</p>
    </section>
  );
}
