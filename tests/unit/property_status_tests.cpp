// SPDX-License-Identifier: MIT
//
// The per-property status table covers the registry (issue #213). `docs/specs/stylesheet-property-
// status-v1.md` is the normative record of what each registered longhand does; this test keeps it
// honest in three ways:
//
//   1. Every longhand `PropertyRegistry::longhand_names()` reports has exactly one row.
//   2. Every row names a registered longhand (no stale row for a removed property).
//   3. Every `applied` row names a test in its evidence column, so a consumer cannot be claimed
//      without evidence.
//
//   4. Every longhand has one row in the animatable table (issue #1317): `interpolated`, `discrete`
//      or `no`. An `interpolated` row names an existing animation unit test and a Kind, and that
//      Kind really interpolates in `sample_keyframes`; a `discrete` row flips at 50%.
//
// A property added to the registry without a recorded status therefore fails the test run, which is
// the enforcement behind "every registered property has a real effect". The doc is read from
// TESSERA_DOCS_DIR, so the check runs against the real file rather than a copy.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"

#include <cstddef>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::PropertyRegistry;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "property_status: " << message << "\n";
    }
    return condition;
}

constexpr const char* kStatusDoc = TESSERA_DOCS_DIR "/specs/stylesheet-property-status-v1.md";

// One row of the status table: the property name and its status word.
struct StatusRow {
    std::string property;
    std::string status;
};

// Splits a markdown table line into its cells (the text between the pipes).
std::vector<std::string> split_cells(const std::string& line) {
    std::vector<std::string> cells;
    std::string cell;
    for (std::size_t i = 1; i < line.size(); ++i) {
        if (line[i] == '|') {
            cells.push_back(cell);
            cell.clear();
        } else {
            cell.push_back(line[i]);
        }
    }
    return cells;
}

// The status word of a cell, or empty when the cell is not a status.
std::string status_of(const std::string& cell) {
    for (const char* word : {"applied", "parsed only", "removed"}) {
        if (cell.find(word) != std::string::npos) {
            return word;
        }
    }
    return {};
}

// Parses the `| `property` | status | ... |` rows. The legend table in section 1 has a status word
// in its first cell, so a row only counts when the *second* cell is a status and the first cell is
// a single backticked property name.
std::vector<StatusRow> read_status_rows(bool& ok) {
    std::vector<StatusRow> rows;
    std::ifstream input(kStatusDoc);
    if (!input) {
        ok = false;
        return rows;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (line.size() < 4 || line.front() != '|') {
            continue;
        }
        const std::vector<std::string> cells = split_cells(line);
        if (cells.size() < 2) {
            continue;
        }
        const std::string status = status_of(cells[1]);
        if (status.empty()) {
            continue;
        }
        const std::string& first = cells[0];
        const std::size_t open = first.find('`');
        if (open == std::string::npos) {
            continue;
        }
        const std::size_t close = first.find('`', open + 1);
        if (close == std::string::npos) {
            continue;
        }
        const std::string property = first.substr(open + 1, close - open - 1);
        if (property.empty() || property.find(' ') != std::string::npos ||
            property.find('*') != std::string::npos) {
            continue;
        }
        rows.push_back(StatusRow{property, status});
    }
    ok = true;
    return rows;
}

bool status_table_covers_the_registry() {
    const PropertyRegistry registry;
    const std::vector<std::string_view> registered = registry.longhand_names();
    if (!expect(!registered.empty(), "the registry has longhands")) {
        return false;
    }

    bool read_ok = false;
    const std::vector<StatusRow> rows = read_status_rows(read_ok);
    if (!expect(read_ok, "the status doc is readable") || !expect(!rows.empty(), "it has rows")) {
        return false;
    }

    std::set<std::string> documented;
    for (const StatusRow& row : rows) {
        if (!expect(documented.insert(row.property).second,
                    "no duplicate row for " + row.property)) {
            return false;
        }
    }

    bool ok = true;
    for (const std::string_view name : registered) {
        const std::string property(name);
        if (!expect(documented.count(property) == 1,
                    "registered property has a status row: " + property)) {
            ok = false;
        }
    }
    for (const StatusRow& row : rows) {
        bool is_registered = false;
        for (const std::string_view name : registered) {
            if (name == row.property) {
                is_registered = true;
                break;
            }
        }
        if (!expect(is_registered, "row is a registered property: " + row.property)) {
            ok = false;
        }
    }
    return ok;
}

// Every `applied` row must name a test, so a consumer cannot be claimed without evidence. The
// evidence column is the last cell; a row that says `applied` and names no test is a doc bug.
bool applied_rows_name_a_test() {
    std::ifstream input(kStatusDoc);
    if (!expect(static_cast<bool>(input), "the status doc is readable")) {
        return false;
    }

    std::string line;
    bool ok = true;
    std::size_t applied_rows = 0;
    while (std::getline(input, line)) {
        if (line.size() < 4 || line.front() != '|') {
            continue;
        }
        const std::vector<std::string> cells = split_cells(line);
        if (cells.size() < 3 || status_of(cells[1]) != "applied") {
            continue;
        }
        ++applied_rows;
        if (!expect(cells.back().find('`') != std::string::npos,
                    "an applied row names a test: " + line)) {
            ok = false;
        }
    }
    return expect(applied_rows > 0, "the doc has applied rows") && ok;
}

// One row of the animatable table: | property | animatable | kind | rule | test |.
struct AnimatableRow {
    std::string property;
    std::string animatable;
    std::string kind;
    std::string test;
};

std::string trim_ws(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(' ');
    if (begin == std::string::npos) {
        return {};
    }
    return text.substr(begin, text.find_last_not_of(' ') - begin + 1);
}

// The text between the first pair of backticks, or empty.
std::string backticked(const std::string& cell) {
    const std::size_t open = cell.find('`');
    const std::size_t close = open == std::string::npos ? open : cell.find('`', open + 1);
    return close == std::string::npos ? std::string() : cell.substr(open + 1, close - open - 1);
}

std::vector<AnimatableRow> read_animatable_rows() {
    std::vector<AnimatableRow> rows;
    std::ifstream input(kStatusDoc);
    std::string line;
    while (std::getline(input, line)) {
        if (line.size() < 4 || line.front() != '|') {
            continue;
        }
        const std::vector<std::string> cells = split_cells(line);
        if (cells.size() < 5) {
            continue;
        }
        const std::string word = trim_ws(cells[1]);
        const std::string property = backticked(cells[0]);
        if (property.empty() || (word != "interpolated" && word != "discrete" && word != "no")) {
            continue;
        }
        rows.push_back(AnimatableRow{property, word, backticked(cells[2]), backticked(cells[4])});
    }
    return rows;
}

// The animation suites an `interpolated` row may cite (issue #1317).
bool is_animation_test_name(const std::string& name) {
    return name.ends_with("_interpolation_tests") || name == "animation_tests" ||
           name == "animation_style_tests" || name == "transition_runtime_tests" ||
           name == "keyframes_tests" || name == "svg_animation_tests" ||
           name == "animation_overlay_tests";
}

// The value sampled half way through a two-step keyframe block of `property`; `early`/`late`
// pick the progress (0.25/0.75 for the flip check).
std::string sample_value(const std::string& property, const std::string& from,
                         const std::string& to, double progress) {
    tessera::ui::style::KeyframeBlock block;
    block.name = "status";
    block.steps.push_back(tessera::ui::style::KeyframeStep{
        0.0, {tessera::ui::style::Declaration{property, from, false, 0}}});
    block.steps.push_back(tessera::ui::style::KeyframeStep{
        100.0, {tessera::ui::style::Declaration{property, to, false, 0}}});
    tessera::ui::animation::KeyframeTiming timing;
    timing.duration = 1.0;
    timing.fill = tessera::ui::animation::FillMode::Forwards;
    timing.easing = tessera::ui::animation::Easing{};
    for (const auto& declaration :
         tessera::ui::animation::sample_keyframes(block, timing, progress)) {
        if (declaration.property == property) {
            return declaration.value;
        }
    }
    return {};
}

// A representative from/to pair per Kind. The special Kinds are keyed on the property their
// interpolator handles, so the pair is sampled under that property name.
struct KindSample {
    const char* property; // empty: use the row's own property
    const char* from;
    const char* to;
};

const std::map<std::string, KindSample>& kind_samples() {
    static const std::map<std::string, KindSample> samples = {
        {"length", {"", "10px", "20px"}},
        {"length-list", {"", "10px 20px", "30px 40px"}},
        {"number", {"", "0", "1"}},
        {"integer", {"z-index", "0", "10"}},
        {"color", {"", "red", "blue"}},
        {"shadow", {"box-shadow", "0px 0px 0px 0px black", "10px 10px 10px 0px black"}},
        {"transform", {"transform", "translateX(0px)", "translateX(10px)"}},
        {"translate", {"translate", "0px 0px", "10px 20px"}},
        {"rotate", {"rotate", "0deg", "90deg"}},
        {"scale", {"scale", "1 1", "3 2"}},
        {"clip-path", {"clip-path", "inset(0px)", "inset(10px)"}},
        {"gradient",
         {"background-image", "linear-gradient(red, blue)", "linear-gradient(blue, red)"}},
        // SVG path data (issue #1322): an equal-command pair morphs point by point.
        {"path", {"d", "M0 0 L10 0", "M0 0 L0 10"}},
    };
    return samples;
}

bool animatable_table_covers_the_registry() {
    const PropertyRegistry registry;
    const std::vector<AnimatableRow> rows = read_animatable_rows();
    if (!expect(!rows.empty(), "the doc has animatable rows")) {
        return false;
    }

    bool ok = true;
    std::set<std::string> documented;
    for (const AnimatableRow& row : rows) {
        if (!expect(documented.insert(row.property).second,
                    "no duplicate animatable row for " + row.property)) {
            ok = false;
        }
    }
    for (const std::string_view name : registry.longhand_names()) {
        if (!expect(documented.count(std::string(name)) == 1,
                    "registered property has an animatable row: " + std::string(name))) {
            ok = false;
        }
    }

    for (const AnimatableRow& row : rows) {
        if (row.animatable == "discrete") {
            // Keywords are not numbers or colours, so only the flip remains.
            if (!expect(sample_value(row.property, "start", "end", 0.25) == "start" &&
                            sample_value(row.property, "start", "end", 0.75) == "end",
                        "a discrete property flips at 50%: " + row.property)) {
                ok = false;
            }
            continue;
        }
        if (row.animatable != "interpolated") {
            continue;
        }
        if (!expect(is_animation_test_name(row.test),
                    "an interpolated row names an animation test: " + row.property)) {
            ok = false;
            continue;
        }
        std::ifstream test_source(std::string(TESSERA_TESTS_DIR) + "/" + row.test + ".cpp");
        if (!expect(static_cast<bool>(test_source),
                    "the named test exists: " + row.test + " for " + row.property)) {
            ok = false;
        }
        const auto sample = kind_samples().find(row.kind);
        if (!expect(sample != kind_samples().end(),
                    "an interpolated row has a known kind: " + row.property)) {
            ok = false;
            continue;
        }
        const std::string property =
            sample->second.property[0] == '\0' ? row.property : sample->second.property;
        const std::string mid = sample_value(property, sample->second.from, sample->second.to, 0.5);
        if (!expect(!mid.empty() && mid != sample->second.from && mid != sample->second.to,
                    "kind " + row.kind + " interpolates (" + row.property + "): '" + mid + "'")) {
            ok = false;
        }
    }
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = status_table_covers_the_registry() && ok;
    ok = applied_rows_name_a_test() && ok;
    ok = animatable_table_covers_the_registry() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "property_status: ok\n";
    return 0;
}
