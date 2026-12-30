// SPDX-License-Identifier: MIT
//
// A mock of NotesService for the dev tool (docs/guides/dev-tool.md, "Mock services"): saving the
// open note always fails. `tessera_dev samples/notes` shows the sample rows below;
// `notes_dev --mock tessera.sample.notes` keeps the real service (`ctx.real`) and changes only the
// save state and `commit`.

const ROWS = [
  { id: 1, mark: "", check: "", pin: "", title: "Shopping list", snippet: "Tea, rice, lemons", tags: "",
    updated: "09:40", tpre: "", thit: "", tpost: "", pre: "", hit: "", post: "" },
  { id: 2, mark: "", check: "", pin: "", title: "Meeting notes", snippet: "Ship the mock services", tags: "",
    updated: "Yesterday", tpre: "", thit: "", tpost: "", pre: "", hit: "", post: "" },
];

const INFO = {
  view: "notebook", heading: "", shown: 2, more: 0, total: 2, trash: 0, checked: 0, notebook: 0,
  default_notebook: 0, sort: "updated", pinned_only: false, tag: "", tag_count: 0, query: "",
  new_name: "", editing: false, dirty: false, can_undo: false, can_redo: false,
  can_untrash: false, can_delete_notebook: false, first_run: false, confirm: "", status: "",
  status_n: 0, save: "saved", menu: false, cursor: 0,
};

export default defineMock({
  interface: "tessera.sample.notes",
  methods: {
    // The write never happens, so the status bar says so until the session is reset.
    commit: (args, ctx) => {
      ctx.session.failed = true;
      return { value: null };
    },
  },
  observables: {
    info: (args, ctx) => {
      const info = ctx.real ?? INFO;
      return { value: ctx.session.failed ? { ...info, save: "error" } : info };
    },
    rows: (args, ctx) => ({ value: ctx.real ?? ROWS }),
    shown: (args, ctx) => ({ value: ctx.real ?? ROWS.length }),
    total: (args, ctx) => ({ value: ctx.real ?? ROWS.length }),
  },
});
