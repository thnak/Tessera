// SPDX-License-Identifier: MIT
//
// The one record the app shares between the C++ NotesService and the UI. ui/services.json names it
// (`list<Note>`), and the generated header declares it once for both sides. `marker` is the
// selection cursor ("›" on the selected row, empty elsewhere): a virtual item template cannot take a
// dynamic class, so the row prints the marker instead.

export type Note = { id: int; title: string; body: string; updated: string; marker: string };
