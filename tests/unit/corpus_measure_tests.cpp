// SPDX-License-Identifier: MIT

// Corpus measurement golden (spike #660, ADR-066 "Evidence required before Accepted").
//
// The measurement is the evidence the ADR is accepted on, so it is pinned like any other golden:
// the committed report is compared byte for byte, and a change to what the front end accepts shows
// up as a diff in review rather than as a number someone remembers. The corpus is the fixtures
// under tests/fixtures/corpus/react, which are written in this repository (MIT) rather than
// downloaded, so the measurement is reproducible from a clean checkout with no network.
//
// Two invariants:
//   1. The report over the corpus equals tests/golden/corpus/react-front-end.txt.
//   2. The corpus holds at least 30 files, so a fixture deleted without a golden update fails
//      rather than quietly shrinking the evidence.

#include "measure.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CORPUS_DIR
#error "TESSERA_CORPUS_DIR must be defined by the build"
#endif

#ifndef TESSERA_CORPUS_GOLDEN
#error "TESSERA_CORPUS_GOLDEN must be defined by the build"
#endif

namespace {

namespace corpus = tessera::compiler::corpus;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    tessera::testing::TextBuilder text;
    text << file.rdbuf();
    out = text.str();
    return true;
}

} // namespace

int main(int argc, char** argv) {
    // `--write` regenerates the golden from the measurement, the same convention the codegen
    // goldens use. Without it the report is compared byte for byte, which is what makes a change to
    // what the front end accepts show up as a diff in review.
    bool write = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--write") {
            write = true;
        }
    }
    // The label is the corpus's own name, not the absolute path, so the golden is the same bytes on
    // every machine and in every checkout.
    std::string error;
    std::vector<corpus::FileMeasurement> measurements =
        corpus::measure_directory(TESSERA_CORPUS_DIR, "react", error);
    check(error.empty(), "the corpus directory is readable");
    if (!error.empty()) {
        tessera::testing::err() << error << "\n";
        return 1;
    }

    const corpus::Report report = corpus::summarize(std::move(measurements));
    // The corpus is the evidence, so a corpus that shrank is a failure, not a smaller number.
    check(report.total() >= 30, "the corpus holds at least 30 files");

    const std::string actual = corpus::format_report(report);
    if (write) {
        std::ofstream out(TESSERA_CORPUS_GOLDEN, std::ios::binary | std::ios::trunc);
        out << actual;
        out.close();
        tessera::testing::out() << "corpus golden written to " << TESSERA_CORPUS_GOLDEN << "\n";
        return 0;
    }
    std::string golden;
    check(read_file(TESSERA_CORPUS_GOLDEN, golden), "the golden is readable");
    if (actual != golden) {
        tessera::testing::err() << "FAIL: the corpus report differs from " << TESSERA_CORPUS_GOLDEN
                                << "\n"
                                << "--- expected ---\n"
                                << golden << "--- actual ---\n"
                                << actual;
        ++failures;
    }

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "corpus_measure passed (" << report.total() << " files, "
                            << report.accepted << " accepted by the front end)\n";
    return 0;
}
