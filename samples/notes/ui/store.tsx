// SPDX-License-Identifier: MIT
//
// The UI-preference store, zustand-shaped (docs/specs/store-i18n-shims-v1.md). `create` lowers to the
// generated C++ class `tessera::store::NotesUiStore`; src/persistence.cpp saves its state through
// the appfw Storage service and loads it back at startup (zustand's `persist` middleware has no
// lowering: the Storage service is the replacement).

import { create } from "zustand";

type NotesUi = { query: string; dark: boolean; lang: string };

export const useNotesUi = create<NotesUi>()((set) => ({
  query: "",
  dark: false,
  lang: "en",
  setQuery: (q: string) => set({ query: q }),
  setDark: (d: boolean) => set({ dark: d }),
  setLang: (l: string) => set({ lang: l }),
}));
