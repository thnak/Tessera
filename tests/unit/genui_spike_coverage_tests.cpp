// SPDX-License-Identifier: MIT
//
// Which tessera-ui components evaluate to a scene inside the sandbox (ADR-122, issue #1566). Every
// component of packages/tessera-ui gets a generated minimal usage (genui_fixtures.cpp writes it
// from the component's props type) and is compiled and built through the in-process pipeline. The
// expected outcome of each is pinned in genui_coverage_expected.txt, so a component that stops
// evaluating, or starts to, is a test failure that names it. `genui_spike_bench coverage` prints
// the same table.

#include "genui_spike_support.hpp"
#include "tessera/testing/err_stream.hpp"

#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace {

using namespace genui_test;

std::map<std::string, std::string> expected() {
    std::map<std::string, std::string> out;
    std::ifstream in(std::string(TESSERA_GENUI_EXPECTED_DIR) + "/genui_coverage_expected.txt");
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        std::istringstream words(line);
        std::string name;
        std::string verdict;
        std::getline(words >> name >> std::ws, verdict);
        out[name] = verdict;
    }
    return out;
}

std::string outcome_of(const gs::ComponentCase& probe) {
    // The coverage question is "does the package source evaluate", so the trusted profile lowers
    // the package files; the untrusted profile intentionally refuses a component that is not in
    // the compiled registry (ADR-140 section 6).
    gs::CompileOptions options;
    options.profile = gs::TrustProfile::Trusted;
    auto unit = gs::compile(probe.source, gs::repository_package(), options);
    if (!unit) {
        return "FAIL " + unit.error().code;
    }
    gs::Instance instance(*unit, style(), {});
    if (auto failed = instance.build()) {
        return "FAIL " + failed->code;
    }
    return instance.node_count() > 1 ? "OK" : "FAIL EMPTY";
}

} // namespace

int main() {
    const auto pinned = expected();
    check(!pinned.empty(), "the expected table is readable");
    std::size_t ok = 0;
    std::size_t total = 0;
    for (const std::string& name : gs::component_names(gs::repository_package())) {
        const auto probe = gs::component_case(gs::repository_package(), name);
        if (!probe) {
            continue; // a component with no props type has no generated usage
        }
        ++total;
        const std::string got = outcome_of(*probe);
        ok += got == "OK" ? 1 : 0;
        const auto want = pinned.find(name);
        check(want != pinned.end(),
              name + " is missing from genui_coverage_expected.txt (it is: " + got + ")");
        check(want == pinned.end() || want->second == got,
              name + ": expected '" + (want == pinned.end() ? "" : want->second) + "', got '" +
                  got + "'");
    }
    check(total >= 150, "the package has at least 150 components with a props type, found " +
                            std::to_string(total));
    check(ok * 100 >= total * 95, "at least 95 percent of the components evaluate to a scene: " +
                                      std::to_string(ok) + " of " + std::to_string(total));
    tessera::testing::out() << "tessera-ui components that evaluate to a scene: " << ok << " of "
                            << total << '\n';
    return finish("genui_spike_coverage_tests");
}
