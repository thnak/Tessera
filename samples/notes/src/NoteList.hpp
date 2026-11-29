// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is NoteList.g.hpp.
#pragma once

#include "NoteList.g.hpp"

namespace notes {

class NoteList final : public gen::NoteListBase<NoteList> {
  public:
    // Realizes the rows of the VirtualList that fit its viewport. Nothing in the window driver
    // calls the generated `scroll_virtual_<n>(scroll, viewport)` entry point (virtualization-v1.md:
    // "the host calls it"), so the app does: main.cpp after every input batch (a wheel turn
    // included) and whenever the rows change, the tests after a frame. `9` is the list's ordinal in
    // the generated base; a TSX edit that moves it is a compile error here, not a silent no-op.
    void sync_rows(const tessera::ui::Node& scene_root);

  private:
    friend struct gen::NoteListBase<NoteList>;

    // bind::search_changed (ui/NoteList.tsx)
    void search_changed(const tessera::ui::TextChangeEvent& e);
};

} // namespace notes
