// SPDX-License-Identifier: MIT

#include "Board.hpp"
#include "tessera/ui/scene/list_ops.hpp"

namespace parity_listmap {

void Board::sum(const tessera::ui::Event& event) {
    (void)event;
    // The C++ twin of the preview body in Board.tsx: map the row ids, then reduce them to the
    // total. `rows()`/`set_ids()`/`set_total()` are the generated accessors of the state cells.
    set_ids(tessera::ui::map_list(rows(), [](const gen::Row& r) { return r.id; }));
    set_total(
        tessera::ui::reduce_list(rows(), 0, [](int acc, const gen::Row& r) { return acc + r.id; }));
}

template struct gen::BoardBase<Board>;

} // namespace parity_listmap
