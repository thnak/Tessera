// SPDX-License-Identifier: MIT
//
// ADR-143 slice 6 parity: run the committed table corpus through the formatting-context engine and
// compare every box with `tests/golden/layout/table.txt` by node id. Id comparison (rather than the
// committed order) is deliberate: the snapshot records the yoga engine's emission order (all rows
// before all cells), while the context layer's box walk is pre-order. The table node's own box is
// skipped for the caption cases: the yoga engine emitted the table box shrunk by its captions and
// moved down by the top ones, while the context reports the wrapper size; its caption and row
// boxes match, and the wrapper-box emission is slice 7's (docs/design/layout-contexts.md 8.3).
//
//   layout_context_table_parity_tests --snapshots <dir> --font <ttf>

#include "context/context_engine.hpp"
#include "parity_corpus.hpp"
#include "parity_format.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cctype>
#include <cstdint>
#include <expected>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::layout_parity;
namespace rhi = tessera::rendering::rhi;

struct SnapshotBox {
    std::uint64_t id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

using SnapshotCase = std::map<std::string, std::vector<SnapshotBox>>;

std::string trim(std::string_view text) {
    std::size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first])) != 0) {
        ++first;
    }
    std::size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1])) != 0) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

// `case NAME viewport=... measurer=...` starts a case; every following indented line is a box.
bool parse_snapshot(const std::string& path, SnapshotCase& out) {
    std::ifstream file(path);
    if (!file) {
        return false;
    }
    std::string line;
    std::string current;
    while (std::getline(file, line)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const std::string text = trim(line);
        if (text.starts_with("case ")) {
            const std::string rest = text.substr(5);
            const std::size_t space = rest.find(' ');
            current = rest.substr(0, space);
            out[current];
            continue;
        }
        if (current.empty()) {
            continue;
        }
        std::istringstream stream(text);
        SnapshotBox box;
        if (!(stream >> box.id >> box.x >> box.y >> box.width >> box.height)) {
            continue;
        }
        out[current].push_back(box);
    }
    return true;
}

std::expected<std::shared_ptr<const tessera::ui::text::TextMeasurer>, std::string>
make_measurer(Measurer kind, const std::string& font_path) {
    if (kind == Measurer::Stub) {
        return std::make_shared<tessera::ui::text::StubTextMeasurer>();
    }
    auto face = tessera::ui::text::FontFace::load_from_file(font_path);
    if (!face) {
        return std::unexpected("cannot load the font fixture '" + font_path +
                               "': " + face.error().message);
    }
    return std::make_shared<tessera::ui::text::FontTextMeasurer>(std::move(*face));
}

std::map<std::uint64_t, rhi::Rect> by_id(const tessera::ui::layout::LayoutResult& result) {
    std::map<std::uint64_t, rhi::Rect> boxes;
    for (const tessera::ui::layout::LayoutBox& box : result.boxes) {
        boxes.emplace(box.id, box.bounds);
    }
    return boxes;
}

std::string rect_text(const rhi::Rect& rect) {
    return quantize(rect.x) + " " + quantize(rect.y) + " " + quantize(rect.width) + " " +
           quantize(rect.height);
}

bool same_boxes(const std::map<std::uint64_t, rhi::Rect>& lhs,
                const std::map<std::uint64_t, rhi::Rect>& rhs) {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (const auto& [id, rect] : lhs) {
        const auto found = rhs.find(id);
        if (found == rhs.end() || rect.x != found->second.x || rect.y != found->second.y ||
            rect.width != found->second.width || rect.height != found->second.height) {
            return false;
        }
    }
    return true;
}

bool is_caption_case(const std::string& name) {
    return name.starts_with("caption_");
}

} // namespace

int main(int argc, char** argv) {
    std::string snapshots;
    std::string font_path;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (i + 1 < argc && arg == "--snapshots") {
            snapshots = argv[++i];
        } else if (i + 1 < argc && arg == "--font") {
            font_path = argv[++i];
        } else {
            tessera::testing::err()
                << "layout_context_table_parity: unknown argument " << arg << "\n";
            return 2;
        }
    }
    if (snapshots.empty() || font_path.empty()) {
        tessera::testing::err()
            << "layout_context_table_parity: --snapshots and --font are required\n";
        return 2;
    }
    SnapshotCase expected;
    if (!parse_snapshot(snapshots + "/table.txt", expected)) {
        tessera::testing::err() << "layout_context_table_parity: cannot read the table snapshot\n";
        return 2;
    }

    std::vector<std::string> problems;
    std::size_t cases = 0;
    std::size_t boxes = 0;
    for (const CorpusCase& item : table_group().cases) {
        const auto measurer = make_measurer(item.measurer, font_path);
        if (!measurer) {
            problems.push_back(item.name + ": " + measurer.error());
            continue;
        }
        tessera::ui::text::TextMeasureCache cache{*measurer, 16384};
        tessera::ui::layout::ctx::ContextEngine engine{cache};
        const tessera::ui::layout::LayoutInput& input = item.frames.front();
        tessera::ui::layout::LayoutResult result = engine.layout(input, item.viewport);
        const auto found_case = expected.find(item.name);
        if (found_case == expected.end()) {
            problems.push_back(item.name + ": no snapshot case");
            continue;
        }
        ++cases;
        const auto actual = by_id(result);
        for (const SnapshotBox& wanted : found_case->second) {
            if (is_caption_case(item.name) && wanted.id == 2) {
                continue; // the wrapper box; captions and rows are compared below
            }
            const auto found = actual.find(wanted.id);
            if (found == actual.end()) {
                problems.push_back(item.name + ": no box for id " + std::to_string(wanted.id));
                continue;
            }
            ++boxes;
            const std::string want = quantize(wanted.x) + " " + quantize(wanted.y) + " " +
                                     quantize(wanted.width) + " " + quantize(wanted.height);
            const std::string got = rect_text(found->second);
            if (want != got) {
                problems.push_back(item.name + " id " + std::to_string(wanted.id) + ": expected " +
                                   want + " got " + got);
            }
        }
        // The incremental path must agree with the from-scratch one, box for box.
        tessera::ui::layout::LayoutResult updated;
        engine.layout_update(updated, input, item.viewport);
        if (!same_boxes(by_id(updated), actual)) {
            problems.push_back(item.name + ": layout_update differs from a from-scratch layout");
        }
    }
    for (const std::string& problem : problems) {
        tessera::testing::err() << "layout_context_table_parity: " << problem << "\n";
    }
    tessera::testing::out() << "layout_context_table_parity: " << cases << " cases, " << boxes
                            << " boxes, " << problems.size() << " problem(s)\n";
    return problems.empty() ? 0 : 1;
}
