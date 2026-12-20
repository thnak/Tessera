// SPDX-License-Identifier: MIT
//
// Born-parked rows (ADR-087, docs/design/born-parked-rows.md): a scene built in one go parks every
// `content-visibility: auto` row before it is styled, laid out or retained, so the first layout
// builds a layout node for the row shells and for the rows near the viewport only. The tests run
// the real host (style tree, retained layout, dormancy rounds) over a scrolling list and read the
// layout arena's peak, the rows' boxes, and where a row sits on screen while the rows above it
// wake.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::Node;

constexpr double kStep = 1.0 / 60.0;
constexpr int kRows = 200;
constexpr int kCells = 3;
constexpr float kPlaceholder =
    50.0f;                     // contain-intrinsic-size: what a row that never laid out takes
constexpr float kReal = 60.0f; // three cells of 20 px: what a row measures

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "born_parked: " << message << "\n";
    }
    return condition;
}

class NullSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
};

void run_frame(tessera::app::AppHost& host) {
    (void)host.begin_frame(kStep);
    NullSink sink;
    (void)host.paint(sink);
    host.end_frame();
}

struct Scene {
    Node root{1};
    Node* scroller = nullptr;
    std::vector<Node*> rows;
    explicit Scene(int row_count = kRows) {
        root.set_element_kind("View");
        root.set_inline_style_text("width", "100%");
        root.set_inline_style_text("height", "100%");
        auto scroll = std::make_unique<Node>(2);
        scroll->set_element_kind("Scroll");
        scroll->set_class_name("list");
        scroller = &root.add_child(std::move(scroll));
        scroller->set_scrollable_y(true);
        std::uint64_t id = 100;
        for (int r = 0; r < row_count; ++r) {
            auto row = std::make_unique<Node>(id++);
            row->set_element_kind("View");
            row->set_class_name("row");
            for (int c = 0; c < kCells; ++c) {
                auto cell = std::make_unique<Node>(id++);
                cell->set_element_kind("View");
                cell->set_class_name("cell");
                row->add_child(std::move(cell));
            }
            rows.push_back(&scroller->add_child(std::move(row)));
        }
    }
};

const char* kSheetWith = R"(
.list { width: 300px; height: 240px; display: flex; flex-direction: column; overflow-y: auto; }
.row { content-visibility: auto; contain-intrinsic-size: auto 50px; display: flex;
       flex-direction: column; flex-shrink: 0; }
.cell { height: 20px; flex-shrink: 0; }
)";
const char* kSheetWithout = R"(
.list { width: 300px; height: 240px; display: flex; flex-direction: column; overflow-y: auto; }
.row { display: flex; flex-direction: column; flex-shrink: 0; }
.cell { height: 20px; flex-shrink: 0; }
)";

struct Run {
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;
    std::unique_ptr<tessera::app::AppHost> host;
    Run(Scene& scene, const char* css) {
        config.width = 320.0f;
        config.height = 240.0f;
        host = std::make_unique<tessera::app::AppHost>(
            scene.root, tessera::ui::style::compile_stylesheet(css), loop, config);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            run_frame(*host);
        }
    }
};

std::size_t first_layout_peak(Scene& scene, const char* css, Run*& out) {
    out = new Run(scene, css);
    out->frames(3);
    // The formatting-context store's ledger (ADR-143 section 5 item 6): the most layout nodes the
    // host's engine ever held. A parked row has no live children, so its subtree costs the shell
    // only; the peak is the shells plus the rows near the viewport.
    return out->host->layout_engine().node_stats().peak_live_nodes;
}

std::size_t parked_rows(const Scene& scene) {
    std::size_t count = 0;
    for (const Node* row : scene.rows) {
        count += row->parked() ? 1 : 0;
    }
    return count;
}

// The first layout of a list builds the shells and the rows near the viewport, not every row.
bool first_layout_peak_is_the_shells() {
    Scene born;
    Run* run = nullptr;
    const std::size_t peak = first_layout_peak(born, kSheetWith, run);
    std::unique_ptr<Run> owner(run);
    Scene eager;
    Run* eager_run = nullptr;
    const std::size_t eager_peak = first_layout_peak(eager, kSheetWithout, eager_run);
    std::unique_ptr<Run> eager_owner(eager_run);
    tessera::testing::err() << "born_parked: peak " << peak << " born parked, " << eager_peak
                            << " eager\n";
    const std::size_t all_nodes = static_cast<std::size_t>(kRows) * (kCells + 1);
    bool ok =
        expect(eager_peak >= all_nodes, "without content-visibility every node is laid out") &&
        expect(peak < all_nodes / 2, "born parked, the peak is far below every node") &&
        expect(peak >= static_cast<std::size_t>(kRows), "every row shell has a layout node");
    ok = expect(!born.rows[0]->parked() && !born.rows[3]->parked(),
                "rows inside the window woke after the first layout") &&
         ok;
    ok = expect(born.rows[kRows - 1]->parked() && born.rows[kRows - 1]->live_children().empty() &&
                    born.rows[kRows - 1]->children().size() == kCells,
                "a far row is parked and keeps its children") &&
         ok;
    ok = expect(std::fabs(born.rows[kRows - 1]->bounds().height - kPlaceholder) < 0.5f,
                "and keeps the declared intrinsic size") &&
         ok;
    ok = expect(std::fabs(born.rows[0]->bounds().height - kReal) < 0.5f,
                "an awake row has its real height") &&
         ok;
    return ok && expect(parked_rows(born) > static_cast<std::size_t>(kRows) / 2,
                        "most rows stay parked at rest");
}

// The scroll extent counts the placeholders, so the thumb range is the list's full height.
bool placeholder_extent_is_the_estimate() {
    Scene scene;
    Run run(scene, kSheetWith);
    run.frames(3);
    // Every parked row keeps a placeholder or the height it was measured at, never zero, so the
    // content is the sum of the rows and the thumb range is the list's.
    float sum = 0.0f;
    bool sane = true;
    for (const Node* row : scene.rows) {
        sum += row->bounds().height;
        sane = sane && (std::fabs(row->bounds().height - kPlaceholder) < 0.5f ||
                        std::fabs(row->bounds().height - kReal) < 0.5f);
    }
    return expect(sane, "every row is a placeholder or a measured row") &&
           expect(std::fabs(scene.scroller->content_height() - sum) < 1.0f,
                  "content height is the sum of the rows, placeholders included") &&
           expect(sum > 195.0f * kPlaceholder, "and counts the 190 parked rows");
}

// Scrolling up through parked rows that measure 10 px taller than their placeholder leaves a row
// that was in view where the scroll says it should be.
bool wake_above_the_viewport_does_not_jump() {
    Scene scene;
    Run run(scene, kSheetWith);
    run.frames(3);
    Node& scroller = *scene.scroller;
    // Jump far down, let the rows around settle, then walk back up.
    (void)scroller.set_scroll_offset(0.0f, 6000.0f);
    run.loop.mark_render_dirty();
    run.frames(4);
    // The anchor: the first row fully in view.
    const Node* anchor = nullptr;
    for (const Node* row : scene.rows) {
        if (row->bounds().y >= scroller.scroll_y() && !row->parked()) {
            anchor = row;
            break;
        }
    }
    if (!expect(anchor != nullptr, "a row is in view after the jump")) {
        return false;
    }
    const float screen_before = anchor->bounds().y - scroller.scroll_y();
    float scrolled = 0.0f;
    bool ok = true;
    for (int step = 0; step < 40; ++step) {
        (void)scroller.set_scroll_offset(0.0f, scroller.scroll_y() - 60.0f);
        scrolled += 60.0f;
        run.loop.mark_render_dirty();
        run.frames(2);
        const float screen_now = anchor->bounds().y - scroller.scroll_y();
        if (std::fabs(screen_now - (screen_before + scrolled)) > 1.0f) {
            tessera::testing::err() << "born_parked: step " << step << " anchor at " << screen_now
                                    << ", expected " << screen_before + scrolled << "\n";
            ok = false;
            break;
        }
    }
    return expect(ok, "the row in view stays where the scroll puts it while rows above wake");
}

// scrollIntoView on a node of a parked row reveals the row, and the row wakes.
bool scroll_into_view_wakes_a_born_parked_row() {
    Scene scene;
    Run run(scene, kSheetWith);
    run.frames(3);
    Node& row = *scene.rows[120];
    Node& cell = *row.children()[1];
    bool ok = expect(row.parked(), "row 120 starts parked");
    const bool moved = tessera::ui::scroll_into_view(cell);
    run.loop.mark_render_dirty();
    run.frames(3);
    ok = expect(moved, "scroll_into_view moved the scroller") && ok &&
         expect(!row.parked(), "the revealed row woke") &&
         expect(std::fabs(cell.bounds().height - 20.0f) < 0.5f, "its cell has a layout") && ok;
    const float top = row.bounds().y - scene.scroller->scroll_y();
    return ok && expect(top >= -1.0f && top + row.bounds().height <= 241.0f,
                        "and the row is inside the scrollport");
}

// Where nothing declares `content-visibility` the host behaves as before: no row parks.
bool a_sheet_without_content_visibility_parks_nothing() {
    Scene scene(40);
    Run run(scene, kSheetWithout);
    run.frames(3);
    return expect(parked_rows(scene) == 0, "no row parks") &&
           expect(std::fabs(scene.rows[39]->bounds().height - kReal) < 0.5f,
                  "every row is laid out");
}

} // namespace

int main() {
    bool ok = true;
    ok = first_layout_peak_is_the_shells() && ok;
    ok = placeholder_extent_is_the_estimate() && ok;
    ok = wake_above_the_viewport_does_not_jump() && ok;
    ok = scroll_into_view_wakes_a_born_parked_row() && ok;
    ok = a_sheet_without_content_visibility_parks_nothing() && ok;
    if (ok) {
        tessera::testing::out() << "born_parked: ok\n";
    }
    return ok ? 0 : 1;
}
