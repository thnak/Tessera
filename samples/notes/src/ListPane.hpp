// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is ListPane.g.hpp. ListPane declares no `bind::`
// member: the host realizes the rows of its VirtualList and each row is a ListRow component.
#pragma once

#include "ListPane.g.hpp"

namespace notes {

class ListPane final : public gen::ListPaneBase<ListPane> {
  private:
    friend struct gen::ListPaneBase<ListPane>;
};

// The base's member bodies are compiled once, in ListPane.cpp.
extern template struct gen::ListPaneBase<ListPane>;

} // namespace notes
