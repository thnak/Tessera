// SPDX-License-Identifier: MIT

// The activity bar (issue #561, layout spec 1.1): the icon column that chooses which view the side bar shows.
// The views are the panels of the side bar group (Project, Search, Assets, History, Theme); reserved ones
// (`source-control`) are never in the layout, so they are never drawn. Like VS Code, clicking the shown view
// hides the side bar and clicking another one shows it. It is a labelled group of toggle buttons (not role=toolbar, which the F6 region ring reserves for the page toolbar) with a roving tabindex:
// one tab stop; arrow keys, Home and End move focus and the tab stop together (the WAI-ARIA roving pattern).

import { useEffect, useRef, useState, type KeyboardEvent, type ReactNode } from "react";
import { findGroup, type Layout, type PanelDef } from "../workbench/layout";
import { sideBarGroup } from "../workbench/store";

/** 24x24 stroke paths per `panels.json` icon name; an unknown icon draws a plain square. */
const ICONS: Readonly<Record<string, string>> = {
  folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
  search: "M10.5 4a6.5 6.5 0 1 0 0 13 6.5 6.5 0 0 0 0-13zM15.5 15.5 21 21",
  image: "M4 5h16v14H4zM4 16l5-5 4 4 3-3 4 4M9 9.5h.01",
  history: "M4 12a8 8 0 1 0 3-6.2M4 4v4h4M12 8v4l3 2",
  palette: "M12 3a9 9 0 1 0 0 18c1.5 0 2-1 1.5-2s0-2.5 1.5-2.5H17a4 4 0 0 0 4-4C21 6.5 17 3 12 3zM7.5 11h.01M10 7.5h.01M14.5 7.5h.01",
};

export interface ActivityBarProps {
  layout: Layout;
  defs: readonly PanelDef[];
  /** Whether the side bar is open (its group exists and is not collapsed). */
  open: boolean;
  /** Shows `panelId` in the side bar, uncollapsing it. */
  onShow: (panelId: string) => void;
  /** Hides the side bar (the shown view was clicked again). */
  onHide: () => void;
}

/** The side bar views in tab order, or [] when there is no side bar group. */
export function activityViews(layout: Layout, defs: readonly PanelDef[]): PanelDef[] {
  const id = sideBarGroup(layout);
  const group = id === null ? null : findGroup(layout, id);
  if (group === null) {
    return [];
  }
  return group.panels.flatMap((panelId) => {
    const def = defs.find((candidate) => candidate.id === panelId);
    return def === undefined || def.reserved === true ? [] : [def];
  });
}

export function ActivityBar({ layout, defs, open, onShow, onHide }: ActivityBarProps): ReactNode {
  const column = useRef<HTMLDivElement>(null);
  const [roving, setRoving] = useState<string | null>(null);
  const views = activityViews(layout, defs);
  const groupId = sideBarGroup(layout);
  const active = groupId === null ? null : (findGroup(layout, groupId)?.active ?? null);
  // The tab stop follows keyboard focus; a view switch from a command, menu or tab click moves it to the shown
  // view (still that icon with the side bar hidden), falling back to the first view when it is no longer in the group.
  useEffect(() => {
    if (active !== null) {
      setRoving(active);
    }
  }, [active]);
  const stop = views.some((view) => view.id === roving)
    ? roving
    : views.some((view) => view.id === active)
      ? active
      : (views[0]?.id ?? null);

  const move = (event: KeyboardEvent<HTMLDivElement>): void => {
    const keys = ["ArrowDown", "ArrowUp", "Home", "End"];
    if (!keys.includes(event.key)) {
      return;
    }
    const buttons = [...(column.current?.querySelectorAll<HTMLButtonElement>("button[data-view]") ?? [])];
    if (buttons.length === 0) {
      return;
    }
    const at = buttons.indexOf(document.activeElement as HTMLButtonElement);
    const next =
      event.key === "Home" ? 0 : event.key === "End" ? buttons.length - 1 : (at + (event.key === "ArrowDown" ? 1 : -1) + buttons.length) % buttons.length;
    event.preventDefault();
    const target = buttons[next];
    if (target === undefined) {
      return;
    }
    setRoving(target.dataset.view ?? null);
    target.focus();
  };

  return (
    <div
      ref={column}
      className="activity-bar"
      id="activity-bar"
      role="group"
      aria-label="Activity bar"
      onKeyDown={move}
    >
      {views.map((view) => {
        const shown = open && view.id === active;
        return (
          <button
            key={view.id}
            type="button"
            className="activity-item"
            data-view={view.id}
            aria-pressed={shown}
            aria-label={view.title}
            title={view.title}
            tabIndex={view.id === stop ? 0 : -1}
            onFocus={() => setRoving(view.id)}
            onClick={() => (shown ? onHide() : onShow(view.id))}
          >
            <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
              <path d={ICONS[view.icon] ?? "M5 5h14v14H5z"} />
            </svg>
          </button>
        );
      })}
    </div>
  );
}
