// SPDX-License-Identifier: MIT
//
// Layout parity corpus (ADR-143 slice 1, docs/design/layout-parity-corpus.md). Lays the corpus out
// through the current engine and compares byte for byte with the committed snapshots, plays the
// randomized edit scripts, and checks the work baselines. Test-only: it changes no engine code.
//
//   layout_parity_tests --snapshots <dir> --baseline <file> --font <ttf> [--skip <case,...>]
//
// --update rewrites the snapshots and the baseline instead of comparing. Run it only when the
// engine's output is meant to change, and review the diff. --skip removes named corpus cases from
// the snapshot comparison (not from the baseline, which keeps their work recorded); the ADR's
// intended behavior deltas use it, the case itself stays in the corpus untouched.

#include "edit_script.hpp"
#include "parity_baseline.hpp"
#include "parity_corpus.hpp"
#include "parity_driver.hpp"
#include "parity_format.hpp"
#include "parity_run.hpp"
#include "parity_scenarios.hpp"
#include "parity_snapshot.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::layout_parity;

std::vector<std::string> split_cases(std::string_view text) {
    std::vector<std::string> out;
    std::string item;
    for (const char ch : text) {
        if (ch == ',') {
            if (!item.empty()) {
                out.push_back(std::move(item));
                item.clear();
            }
        } else {
            item.push_back(ch);
        }
    }
    if (!item.empty()) {
        out.push_back(std::move(item));
    }
    return out;
}

// The committed snapshot pins this many sequences of this many steps per family; the 60 by 120 of
// the Yoga differential (ADR-143 slice 3) replay the same generator against the oracle and need no
// snapshot. Kept small so the test stays quick under sanitizers.
constexpr unsigned kSequencesPerFamily = 30;
constexpr std::size_t kStepsPerSequence = 60;

// Plays one script through a retained engine and a from-scratch one, step by step.
void play(const EditScript& script, Family family, const DriverFactory& factory, Baseline& baseline,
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
    Visits worked;
    for (std::size_t step = 0; step < script.steps.size(); ++step) {
        for (const Op& op : script.steps[step]) {
            apply(model, op);
        }
        const auto input = build_input(model);
        const VisitProbe probe;
        retained->update(result, input, viewport);
        const Visits moved = probe.take();
        worked.laid += moved.laid;
        worked.measured += moved.measured;
        worked.cached_layout += moved.cached_layout;
        worked.cached_measure += moved.cached_measure;
        worked.dirtied += moved.dirtied;
        const std::string fresh = format_boxes(scratch->layout(input, viewport), "");
        if (format_boxes(result, "") != fresh) {
            problems.push_back(label + ": step " + std::to_string(step) +
                               " through layout_update differs from a from-scratch layout");
            break;
        }
        digest.add(fresh);
        boxes = result.boxes.size();
    }
    baseline.record("sequence." + label, worked);
    out += "seq " + label + " script=" + digest_hex(describe(script)) +
           " steps=" + std::to_string(script.steps.size()) +
           " final_boxes=" + std::to_string(boxes) + " boxes=" + digest.hex() + "\n";
}

} // namespace

int main(int argc, char** argv) {
    SnapshotOptions snapshots;
    std::string baseline_path;
    std::string font_path;
    std::string skipped_text;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--update") {
            snapshots.update = true;
        } else if (i + 1 < argc && arg == "--snapshots") {
            snapshots.directory = argv[++i];
        } else if (i + 1 < argc && arg == "--baseline") {
            baseline_path = argv[++i];
        } else if (i + 1 < argc && arg == "--font") {
            font_path = argv[++i];
        } else if (i + 1 < argc && arg == "--skip") {
            skipped_text = argv[++i];
        } else {
            tessera::testing::err() << "layout_parity: unknown argument " << arg << "\n";
            return 2;
        }
    }
    if (snapshots.directory.empty() || baseline_path.empty() || font_path.empty()) {
        tessera::testing::err()
            << "layout_parity: --snapshots, --baseline and --font are required\n";
        return 2;
    }

    const DriverFactory factory = current_engine_factory(font_path);
    const std::vector<std::string> skipped = split_cases(skipped_text);
    Baseline baseline;
    std::vector<std::string> problems;

    // Wall time is printed for the person running the test and never asserted on.
    const auto started = std::chrono::steady_clock::now();
    const auto lap =
        [&](const char* phase) {
            const auto now = std::chrono::steady_clock::now();
            tessera::testing::out()
                << "layout_parity: " << phase << " took "
                << std::chrono::duration_cast<std::chrono::milliseconds>(now - started).count()
                << " ms since start\n";
        };
    std::size_t cases = 0;
    for (const CorpusGroup& group : all_groups()) {
        bool has_skipped = false;
        for (const CorpusCase& item : group.cases) {
            has_skipped = has_skipped ||
                          std::find(skipped.begin(), skipped.end(), item.name) != skipped.end();
        }
        // --update never drops a case from a committed snapshot: a skipped delta is still recorded
        // by a regeneration and excluded only from a comparison.
        if (!has_skipped || snapshots.update) {
            cases += group.cases.size();
            check_snapshot(snapshots, group.file, render_group(group, factory, baseline, problems),
                           problems);
            continue;
        }
        // The skipped cases stay in the baseline (their work is still recorded), so render the
        // whole group for it and a filtered group for the snapshot comparison.
        (void)render_group(group, factory, baseline, problems);
        CorpusGroup filtered = group;
        filtered.cases.erase(std::remove_if(filtered.cases.begin(), filtered.cases.end(),
                                            [&skipped](const CorpusCase& item) {
                                                return std::find(skipped.begin(), skipped.end(),
                                                                 item.name) != skipped.end();
                                            }),
                             filtered.cases.end());
        cases += filtered.cases.size();
        Baseline ignored;
        const std::string text = render_group(filtered, factory, ignored, problems);
        check_snapshot_without_cases(snapshots, group.file, text, skipped, problems);
    }

    lap("corpus");
    std::string sequences =
        "# Randomized edit sequences (docs/design/layout-parity-corpus.md): per sequence the "
        "digest of\n"
        "# the script text and of every step's from-scratch boxes. 'column' is the clean-children "
        "column\n"
        "# fuzz, 'row' the row fuzz; both as engine-neutral scripts (edit_script.hpp).\n";
    for (const Family family : {Family::Column, Family::Row}) {
        for (unsigned index = 0; index < kSequencesPerFamily; ++index) {
            const unsigned seed = (family == Family::Column ? 1000U : 5000U) + index;
            play(generate_script(seed, family, kStepsPerSequence), family, factory, baseline,
                 sequences, problems);
        }
    }
    check_snapshot(snapshots, "sequences", sequences, problems);
    lap("edit sequences");

    run_list_scenarios(factory, baseline, problems);
    lap("list scenarios");

    if (snapshots.update) {
        check_text_file(baseline_path, true, baseline.to_text(), problems);
    } else if (std::string committed; read_text_file(baseline_path, committed)) {
        baseline.compare(committed, problems);
    } else {
        problems.push_back(baseline_path + ": missing; run layout_parity_tests --update");
    }

    for (const std::string& problem : problems) {
        tessera::testing::err() << "layout_parity: " << problem << "\n";
    }
    tessera::testing::out() << "layout_parity: " << cases << " corpus cases, "
                            << (2 * kSequencesPerFamily) << " edit sequences, "
                            << (snapshots.update ? "snapshots rewritten" : "compared") << ", "
                            << problems.size() << " problem(s)\n";
    return problems.empty() ? 0 : 1;
}
