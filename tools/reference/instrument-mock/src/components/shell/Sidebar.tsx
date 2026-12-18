// SPDX-License-Identifier: MIT

// Primary navigation as a column of keys on the chassis: each item has a numbered index badge and an
// LED; the current one is a raised key with the LED lit (aria-current="page"). A perforated grille tab
// sits under the keys. Below the md breakpoint it becomes a horizontal segmented strip.
// Parts: `tsidebar`, `tsidebar-heading`, `tsidebar-item` (`tsidebar-item-current`), `tsidebar-index`,
// `tsidebar-label`, `tsidebar-count`, `tsidebar-grille`.
// Port note: the mutable `let n = 0` counter is replaced by declared `target` (the screen index) and
// `ordinal` fields on each item; the callback carries that index (string-valued callback props have no
// IR form yet, #1091). The item is a `button` View so its styled child spans may carry dynamic text;
// the browser hash href is dropped. Groups are flattened into one `items` list with an optional
// `group` heading (a prop whose record contains a nested list has no list type in codegen yet, #1191).
import "./shell.css";

export type NavItem = {
  id: string;
  label: string;
  count?: int;
  target: int;
  ordinal: string;
  group?: string;
};

export type SidebarProps = {
  items: NavItem[];
  current: string;
  onNavigate: (target: int) => void;
};

export function Sidebar({ items, current, onNavigate }: SidebarProps) {
  return (
    <nav className="tsidebar" aria-label="Screens">
      {items.map((item) => (
        <div key={item.id} className="tsidebar-group">
          {item.group ? <span className="tsidebar-heading m-micro">{item.group}</span> : null}
          <button
            type="button"
            className={`tsidebar-item ${item.id === current ? "tsidebar-item-current" : ""}`}
            aria-current={item.id === current ? "page" : "false"}
            onClick={() => onNavigate(item.target)}
          >
            <span className="tsidebar-index m-index" aria-hidden="true">
              {item.ordinal}
            </span>
            <span className="tsidebar-label">{item.label}</span>
            {item.count ? <span className="tsidebar-count mono">{item.count}</span> : null}
            <span className={`m-led ${item.id === current ? "m-led-on" : ""}`} aria-hidden="true" />
          </button>
        </div>
      ))}
      <span className="tsidebar-grille m-grille" aria-hidden="true" />
    </nav>
  );
}
