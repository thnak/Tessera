// SPDX-License-Identifier: MIT
//
// The UI-preference store, zustand-shaped (docs/specs/store-i18n-shims-v1.md). `create` lowers to the
// generated C++ class `tessera::store::NotesUiStore`; src/persistence.cpp saves its state through
// the appfw Storage service and loads it back at startup (zustand's `persist` middleware has no
// lowering: the Storage service is the replacement). The data settings (default notebook, sort) live
// in the NotesService, which persists them in the same entry.

import { create } from "zustand";

type NotesUi = { dark: boolean; lang: string; scale: string };

export const useNotesUi = create<NotesUi>()((set) => ({
  dark: false,
  lang: "en",
  scale: "m",
  setDark: (d: bool) => set({ dark: d }),
  setLang: (l: string) => set({ lang: l }),
  setScale: (s: string) => set({ scale: s }),
}));
