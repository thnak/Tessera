// SPDX-License-Identifier: MIT
//
// ADR-143 slices 3-6: run the parity corpus through the formatting-context engine and compare the
// snapshots. The factory below wraps `layout_with_contexts`; the committed snapshots must match
// byte for byte. A `--groups` argument selects the groups this slice implements.
//
//   layout_context_parity_tests --snapshots <dir> --font <ttf> [--groups flex,flex_more]

#include "../../src/ui/layout/context/context_engine.hpp"
#include "edit_script.hpp"
#include "parity_baseline.hpp"
#include "parity_corpus.hpp"
#include "parity_driver.hpp"
#include "parity_format.hpp"
#include "parity_run.hpp"
#include "parity_snapshot.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace tessera::layout_parity;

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

DriverFactory context_engine_factory(std::string font_path) {
    DriverFactory factory;
    factory.name = "formatting contexts";
    factory.make = [font_path =
                        std::move(font_path)](Measurer kind) -> std::expected<Driver, std::string> {
        auto measurer = make_measurer(kind, font_path);
        if (!measurer) {
            return std::unexpected(measurer.error());
        }
        auto cache = std::make_shared<tessera::ui::text::TextMeasureCache>(*measurer, 16384);
        auto engine = std::make_shared<tessera::ui::layout::ctx::ContextEngine>(*cache);
        Driver driver;
        driver.layout = [cache, engine](const tessera::ui::layout::LayoutInput& root,
                                        const tessera::ui::layout::LayoutViewport& viewport) {
            return engine->layout(root, viewport);
        };
        driver.update = [cache, engine](tessera::ui::layout::LayoutResult& result,
                                        const tessera::ui::layout::LayoutInput& root,
                                        const tessera::ui::layout::LayoutViewport& viewport) {
            engine->layout_update(result, root, viewport);
        };
        driver.subtree = [cache, engine](const tessera::ui::layout::LayoutInput& root,
                                         std::uint64_t id,
                                         const tessera::ui::layout::LayoutViewport& viewport) {
            return engine->layout_subtree(root, id, viewport);
        };
        return driver;
    };
    return factory;
}

// Plays one edit script through the context driver, incremental and from scratch, and checks the
// committed sequence snapshot digest. The context driver currently rebuilds its tree per call;
// the digest is engine-neutral, so it must still match the Yoga-backed snapshot.
void play_sequence(const EditScript& script, Family family, const DriverFactory& factory,
                   std::string& out, std::vector<std::string>& problems) {
    const std::string label = std::string(family == Family::Column ? "column" : "row") + "." +
                              std::to_string(script.seed);
    auto retained = factory.make(Measurer::Stub);
    auto scratch = factory.make(Measurer::Stub);
    if (!retained || !scratch) {
        problems.push_back(label + ": " + (retained ? scratch.error() : retained.error()));
        return;
    }
    const auto viewport = viewport_for(family);
    Model model = script.initial;
    tessera::ui::layout::LayoutResult result;
    retained->update(result, build_input(model), viewport);
    Digest digest;
    std::size_t boxes = 0;
    for (std::size_t step = 0; step < script.steps.size(); ++step) {
        for (const Op& op : script.steps[step]) {
            apply(model, op);
        }
        const auto input = build_input(model);
        retained->update(result, input, viewport);
        const std::string fresh = format_boxes(scratch->layout(input, viewport), "");
        if (format_boxes(result, "") != fresh) {
            problems.push_back(label + ": step " + std::to_string(step) +
                               " through layout_update differs from a from-scratch layout");
            break;
        }
        digest.add(fresh);
        boxes = result.boxes.size();
    }
    out += "seq " + label + " script=" + digest_hex(describe(script)) +
           " steps=" + std::to_string(script.steps.size()) +
           " final_boxes=" + std::to_string(boxes) + " boxes=" + digest.hex() + "\n";
}

std::vector<std::string> split_groups(const std::string& text) {
    std::vector<std::string> out;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ',')) {
        if (!item.empty()) {
            out.push_back(item);
        }
    }
    return out;
}

} // namespace

int main(int argc, char** argv) {
    SnapshotOptions snapshots;
    std::string font_path;
    std::string groups = "flex";
    std::string skipped_text;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (i + 1 < argc && arg == "--snapshots") {
            snapshots.directory = argv[++i];
        } else if (i + 1 < argc && arg == "--font") {
            font_path = argv[++i];
        } else if (i + 1 < argc && arg == "--groups") {
            groups = argv[++i];
        } else if (i + 1 < argc && arg == "--skip") {
            skipped_text = argv[++i];
        } else if (arg == "--update") {
            snapshots.update = true;
        } else {
            tessera::testing::err() << "layout_context_parity: unknown argument " << arg << "\n";
            return 2;
        }
    }
    if (snapshots.directory.empty() || font_path.empty()) {
        tessera::testing::err() << "layout_context_parity: --snapshots and --font are required\n";
        return 2;
    }
    const DriverFactory factory = context_engine_factory(font_path);
    const std::vector<std::string> wanted = split_groups(groups);
    const std::vector<std::string> skipped = split_groups(skipped_text);
    Baseline baseline;
    std::vector<std::string> problems;
    std::size_t cases = 0;
    for (const CorpusGroup& group : all_groups()) {
        bool selected = false;
        for (const std::string& name : wanted) {
            if (name == group.file) {
                selected = true;
            }
        }
        if (!selected) {
            continue;
        }
        // Cases the ADR marks as an intended behavior delta (D1/D2) are deferred to the owner; the
        // committed oracle is compared with those blocks removed rather than re-baselined.
        CorpusGroup filtered = group;
        if (!skipped.empty()) {
            filtered.cases.erase(std::remove_if(filtered.cases.begin(), filtered.cases.end(),
                                                [&skipped](const CorpusCase& item) {
                                                    return std::find(skipped.begin(), skipped.end(),
                                                                     item.name) != skipped.end();
                                                }),
                                 filtered.cases.end());
        }
        cases += filtered.cases.size();
        const std::string text = render_group(filtered, factory, baseline, problems);
        if (skipped.empty()) {
            check_snapshot(snapshots, group.file, text, problems);
        } else {
            check_snapshot_without_cases(snapshots, group.file, text, skipped, problems);
        }
    }
    bool want_sequences = false;
    for (const std::string& name : wanted) {
        if (name == "sequences") {
            want_sequences = true;
        }
    }
    if (want_sequences) {
        std::string sequences =
            "# Randomized edit sequences (docs/design/layout-parity-corpus.md): per sequence the "
            "digest of\n"
            "# the script text and of every step's from-scratch boxes. 'column' is the "
            "clean-children "
            "column\n"
            "# fuzz, 'row' the row fuzz; both as engine-neutral scripts (edit_script.hpp).\n";
        for (const Family family : {Family::Column, Family::Row}) {
            for (unsigned index = 0; index < 30; ++index) {
                const unsigned seed = (family == Family::Column ? 1000U : 5000U) + index;
                play_sequence(generate_script(seed, family, 60), family, factory, sequences,
                              problems);
            }
        }
        check_snapshot(snapshots, "sequences", sequences, problems);
    }
    for (const std::string& problem : problems) {
        tessera::testing::err() << "layout_context_parity: " << problem << "\n";
    }
    tessera::testing::out() << "layout_context_parity: " << cases << " corpus cases, "
                            << problems.size() << " problem(s)\n";
    return problems.empty() ? 0 : 1;
}
