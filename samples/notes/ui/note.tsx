// SPDX-License-Identifier: MIT
//
// The records the app shares between the C++ NotesService and the UI. ui/services.json names them
// (`list<Row>`, `Info`, ...), and the generated notes_types.hpp declares each once for both sides.
// A virtual item template cannot take a dynamic class, so a row carries ready-made text instead:
// `mark` is the cursor ("›" on the cursor row), `check` the multi-select box, `pin` the pin star,
// and `tpre`/`thit`/`tpost` and `pre`/`hit`/`post` the pieces of a search match (the hit is
// printed in its own accent-colored Text).

// The note being edited (or, in the trash, the note under the cursor): the draft.
export type Note = {
  id: int;
  title: string;
  body: string;
  notebook: int;
  tags: string;
  pinned: bool;
  created: string;
  updated: string;
  words: int;
  chars: int;
  place: string;
};

// One row of the list: a notebook view, the trash or the search results.
export type Row = {
  id: int;
  mark: string;
  check: string;
  pin: string;
  title: string;
  snippet: string;
  tags: string;
  updated: string;
  tpre: string;
  thit: string;
  tpost: string;
  pre: string;
  hit: string;
  post: string;
};

// A notebook of the sidebar, in tree order (depth 0 is top level). `count` is the number of notes as
// text, ready for `SidebarItem`: a prop template cannot read a record field yet.
export type Folder = { id: int; name: string; count: string; depth: int; active: bool };

export type TagItem = { name: string; count: string; active: bool };

// A run of the markdown-lite preview: kind 0 plain, 1-3 heading, 4 bullet, 5 bold, 6 line break.
export type Block = { kind: int; text: string };

// Everything the chrome shows that is not a list: the view, counters, filters, the save state, the
// pending confirmation and the last status message (a code the TSX maps to a translated text).
export type Info = {
  view: string;
  heading: string;
  shown: int;
  more: int;
  total: int;
  trash: int;
  checked: int;
  notebook: int;
  default_notebook: int;
  sort: string;
  pinned_only: bool;
  tag: string;
  tag_count: int;
  query: string;
  new_name: string;
  editing: bool;
  dirty: bool;
  can_undo: bool;
  can_redo: bool;
  can_untrash: bool;
  can_delete_notebook: bool;
  first_run: bool;
  confirm: string;
  status: string;
  status_n: int;
  save: string;
  menu: bool;
  cursor: int;
};
