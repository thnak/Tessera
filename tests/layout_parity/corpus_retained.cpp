// SPDX-License-Identifier: MIT
//
// Retained edit corpus: each case is a sequence of frames over stable node ids. The harness feeds
// them through `layout_update` on one engine and requires each to equal a from-scratch layout, then
// snapshots the from-scratch boxes. Covers insert, remove, reorder, restyle, text edits, display
// changes and the grid and table seams.

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <algorithm>
#include <string>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

struct RowSpec {
    std::uint64_t key = 0;
    std::string label;
    const char* height = "24px";
    bool hidden = false;
    bool wrapped = false;
};

// A column list of rows like an app's keyed list: each row is a flex row of two text cells. Ids
// derive from the key so a row keeps its identity when it moves.
LayoutInput list_frame(const std::vector<RowSpec>& rows, const char* width = "300px") {
    std::vector<LayoutInput> children;
    for (const RowSpec& row : rows) {
        const std::uint64_t id = 1000 + row.key * 10;
        LayoutInput node = box({{"display", row.hidden ? "none" : "flex"},
                                {"height", row.height},
                                {"flex-shrink", "0"}},
                               {}, id);
        node.children.push_back(
            text({{"flex-grow", "1"}}, "row " + std::to_string(row.key), false, id + 1));
        node.children.push_back(text({{"width", "90px"}}, row.label, false, id + 2));
        if (row.wrapped) {
            children.push_back(box({{"display", "contents"}}, {std::move(node)}, id + 3));
        } else {
            children.push_back(std::move(node));
        }
    }
    return box({{"display", "flex"}, {"flex-direction", "column"}, {"width", width}},
               std::move(children), 1);
}

CorpusCase frames_case(std::string name, float width, float height, std::vector<LayoutInput> frames,
                       Measurer measurer = Measurer::Stub) {
    CorpusCase result;
    result.name = std::move(name);
    result.measurer = measurer;
    result.viewport = ui::layout::LayoutViewport{width, height};
    result.frames = std::move(frames);
    return result;
}

std::vector<RowSpec> rows_of(std::initializer_list<std::uint64_t> keys) {
    std::vector<RowSpec> rows;
    for (const std::uint64_t key : keys) {
        rows.push_back(RowSpec{key, "v" + std::to_string(key), "24px", false, false});
    }
    return rows;
}

} // namespace

CorpusGroup retained_group() {
    CorpusGroup group{"retained", {}};
    auto& cases = group.cases;

    {
        std::vector<LayoutInput> frames;
        std::vector<RowSpec> rows = rows_of({0, 1, 2, 3, 4, 5});
        frames.push_back(list_frame(rows));
        rows.insert(rows.begin() + 2, RowSpec{9, "new", "24px", false, false});
        frames.push_back(list_frame(rows)); // insert in the middle
        rows.erase(rows.begin());
        rows.pop_back();
        frames.push_back(list_frame(rows)); // remove first and last
        std::reverse(rows.begin(), rows.end());
        frames.push_back(list_frame(rows)); // reorder: every row moves
        rows[1].label = "edited text that is longer";
        frames.push_back(list_frame(rows)); // text edit
        rows[2].height = "48px";
        frames.push_back(list_frame(rows));          // size change
        frames.push_back(list_frame(rows, "260px")); // container width
        cases.push_back(
            frames_case("list_insert_remove_reorder_edit", 400, 400, std::move(frames)));
    }
    {
        std::vector<LayoutInput> frames;
        std::vector<RowSpec> rows = rows_of({0, 1, 2, 3, 4});
        frames.push_back(list_frame(rows));
        rows[1].hidden = true;
        frames.push_back(list_frame(rows)); // display: none
        rows[1].hidden = false;
        rows[3].wrapped = true;
        frames.push_back(list_frame(rows)); // a row gains a display: contents host
        rows[3].wrapped = false;
        rows[3].height = "30px";
        frames.push_back(list_frame(rows)); // and loses it again with a new size
        rows[0].label = "x";
        frames.push_back(list_frame(rows));
        cases.push_back(frames_case("list_display_none_and_contents_toggle", 400, 400,
                                    std::move(frames), Measurer::Font));
    }
    {
        // A container changes its formatting context between frames.
        std::vector<LayoutInput> frames;
        for (const char* display : {"flex", "grid", "block", "flex", "table"}) {
            std::vector<LayoutInput> kids;
            kids.push_back(box({{"width", "60px"}, {"height", "30px"}}, {}, 11));
            kids.push_back(box({{"width", "40px"}, {"height", "20px"}}, {}, 12));
            kids.push_back(box({{"height", "10px"}}, {}, 13));
            frames.push_back(box({{"display", display},
                                  {"width", "300px"},
                                  {"grid-template-columns", "100px 100px"}},
                                 std::move(kids), 10));
        }
        cases.push_back(frames_case("container_display_changes", 400, 300, std::move(frames)));
    }
    {
        // Grid items come and go; a content track follows them.
        std::vector<LayoutInput> frames;
        for (int count : {2, 4, 5, 3}) {
            std::vector<LayoutInput> kids;
            for (int i = 0; i < count; ++i) {
                kids.push_back(box({{"height", (i % 2 == 0) ? "20px" : "35px"},
                                    {"width", (i % 3 == 0) ? "60px" : "45px"}},
                                   {}, 21 + static_cast<std::uint64_t>(i)));
            }
            frames.push_back(box({{"display", "grid"},
                                  {"grid-template-columns", "auto auto 1fr"},
                                  {"width", "300px"},
                                  {"column-gap", "6px"}},
                                 std::move(kids), 20));
        }
        cases.push_back(frames_case("grid_items_added_and_removed", 400, 300, std::move(frames)));
    }
    {
        // Table rows and a span change.
        std::vector<LayoutInput> frames;
        for (int step = 0; step < 4; ++step) {
            std::vector<LayoutInput> rows;
            const int row_count = step == 3 ? 2 : 2 + step;
            for (int r = 0; r < row_count; ++r) {
                const std::uint64_t base = 40 + static_cast<std::uint64_t>(r) * 10;
                std::vector<LayoutInput> row_cells;
                LayoutInput first =
                    box({{"display", "table-cell"}, {"width", "50px"}, {"height", "10px"}}, {},
                        base + 1);
                if (step >= 2 && r == 0) {
                    first.set_col_span(2);
                }
                row_cells.push_back(std::move(first));
                if (!(step >= 2 && r == 0)) {
                    row_cells.push_back(
                        box({{"display", "table-cell"}, {"width", "30px"}, {"height", "10px"}}, {},
                            base + 2));
                }
                rows.push_back(box({{"display", "table-row"}}, std::move(row_cells), base));
            }
            frames.push_back(box(
                {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
                {box({{"display", "table"}}, std::move(rows), 30)}, 29));
        }
        cases.push_back(frames_case("table_rows_and_spans", 400, 300, std::move(frames)));
    }
    {
        // Absolute and relative children edited in place.
        std::vector<LayoutInput> frames;
        for (int step = 0; step < 4; ++step) {
            const char* left = step % 2 == 0 ? "5px" : "40px";
            std::vector<LayoutInput> kids;
            kids.push_back(box({{"position", step < 2 ? "absolute" : "relative"},
                                {"left", left},
                                {"top", "9px"},
                                {"width", "30px"},
                                {"height", "30px"}},
                               {}, 52));
            kids.push_back(
                box({{"flex-grow", "1"}, {"height", step == 3 ? "70px" : "20px"}}, {}, 53));
            frames.push_back(box({{"display", "flex"},
                                  {"position", "relative"},
                                  {"width", "300px"},
                                  {"height", "150px"}},
                                 std::move(kids), 51));
        }
        cases.push_back(frames_case("absolute_toggled_and_moved", 400, 300, std::move(frames)));
    }
    return group;
}

} // namespace tessera::layout_parity
