// SPDX-License-Identifier: MIT
//
// The records the C++ DashboardService publishes and the UI reads (ui/services.json names them).
// Colors and shapes that depend on the data travel as ready-made class names or numbers: the
// stylesheet owns the palette, the service owns which entry is which.

// One nav item of the sidebar. `badge` is 0 when the item has none.
export type NavItem = { id: int; label: string; active: bool; badge: int };

// One metric card: `tone` is "up" or "down" (the class of the delta pill).
export type KpiItem = { id: int; label: string; value: string; delta: string; tone: string };

// A sparkline bar, `h` in px.
export type SparkBar = { id: int; h: double };

// One slot of the revenue chart: the shown series and the previous period, in px.
export type ChartBar = { id: int; h: double; p: double };

// A segment of the chart control and a status checkbox.
export type Segment = { id: int; label: string; active: bool };
export type StatusItem = { id: int; label: string; on: bool };

// One row of the orders table. `avatar` and `tone` are class names (av0..av7, st-paid ...);
// `fill` is the width in px of the progress fill inside its 120 px track.
export type OrderRow = {
  id: int;
  number: string;
  customer: string;
  initials: string;
  avatar: string;
  tone: string;
  status: string;
  fill: double;
  amount: string;
};

// One card of the messages feed.
export type MessageItem = {
  id: int;
  author: string;
  initials: string;
  avatar: string;
  time: string;
  body: string;
};

// Everything the chrome shows that is not a list. `page` is 0 overview, 1 messages, 2 empty.
export type Info = {
  page: int;
  title: string;
  search: string;
  compare: bool;
  live: bool;
  menu: bool;
  sorted: bool;
  shown: int;
};
