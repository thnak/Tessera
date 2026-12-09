// SPDX-License-Identifier: MIT

//
// Data grid inline cell editing state: begin, draft, commit, cancel, reject.

#include "tessera/ui/data_grid/cell_edit.hpp"

#include <cstdint>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

using namespace tessera::ui::data_grid;

void run() {
    EditSession session;
    const CellRef a{42, 1};
    const CellRef b{43, 1};
    expect(!session.editing() && session.commit().outcome == EditOutcome::None &&
               session.cancel().outcome == EditOutcome::None,
           "nothing open: commit and cancel do nothing");
    expect(session.begin(a, "Alice") && session.is_editing(a) && !session.is_editing(b),
           "begin opens the cell");
    expect(session.draft() == "Alice" && !session.dirty(), "the draft starts as the cell text");
    expect(!session.begin(b, "Bob") && session.is_editing(a), "another cell is refused while open");
    expect(session.begin(a, "ignored") && session.draft() == "Alice", "reopening is a no-op");
    session.set_draft("Alicia");
    expect(session.dirty() && session.draft() == "Alicia", "set_draft changes the draft");

    EditResult rejected = session.commit(false);
    expect(rejected.outcome == EditOutcome::Rejected && session.editing() &&
               rejected.value == "Alicia",
           "an invalid draft keeps the editor open");
    EditResult done = session.commit();
    expect(done.outcome == EditOutcome::Committed && done.cell == a && done.value == "Alicia" &&
               !session.editing(),
           "commit returns the cell and the value and closes");

    expect(session.begin(b, "Bob"), "the next cell opens");
    session.set_draft("x");
    EditResult dropped = session.cancel();
    expect(dropped.outcome == EditOutcome::Cancelled && dropped.cell == b &&
               dropped.value.empty() && !session.editing() && session.draft().empty(),
           "cancel drops the draft");
    session.set_draft("late");
    expect(session.draft().empty(), "set_draft with no open editor is ignored");

    // The cell is the stable row id, so an editor survives a re-sort of the rows underneath it.
    expect(session.begin({7, 2}, "7") && session.is_editing({7, 2}) && !session.is_editing({7, 1}),
           "the editor is named by row id and column");
    expect(session.commit().value == "7", "an unchanged draft still commits");
}

} // namespace

int main() {
    run();
    return g_failures == 0 ? 0 : 1;
}
