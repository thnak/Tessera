// SPDX-License-Identifier: MIT

#include "parity_baseline.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <cstddef>
#include <iterator>
#include <map>
#include <sstream>

namespace tessera::layout_parity {

namespace perf = tessera::ui::perf;

namespace {

constexpr perf::Counter kCounters[] = {
    perf::Counter::LayoutYogaLaid,         perf::Counter::LayoutYogaMeasured,
    perf::Counter::LayoutYogaCachedLayout, perf::Counter::LayoutYogaCachedMeasure,
    perf::Counter::LayoutNodesDirtied,
};

constexpr const char* kHeader =
    "# SPDX-License-Identifier: MIT\n"
    "#\n"
    "# Layout parity baselines (ADR-143 section 5, docs/design/layout-parity-corpus.md): the work "
    "the\n"
    "# current Yoga-backed engine does for each corpus case and list scenario. Integer counters "
    "only;\n"
    "# no wall clock. The harness fails when a run does MORE laid or measured work than recorded "
    "(the\n"
    "# cache-hit and dirtied columns are informational) or a ledger value is larger; doing less is "
    "fine\n"
    "# and is a reason to regenerate with `layout_parity_tests --update` in the PR that improves "
    "it.\n"
    "#\n"
    "# visits: <name> <laid> <measured> <cached_layout> <cached_measure> <dirtied>\n"
    "# ledger: <name> <value>\n"
    "\n";

} // namespace

VisitProbe::VisitProbe() {
    const perf::CounterSnapshot now = perf::snapshot();
    for (const perf::Counter counter : kCounters) {
        before_.push_back(now[static_cast<std::size_t>(counter)]);
    }
}

Visits VisitProbe::take() const {
    const perf::CounterSnapshot now = perf::snapshot();
    std::uint64_t moved[std::size(kCounters)] = {};
    for (std::size_t i = 0; i < std::size(kCounters); ++i) {
        moved[i] = now[static_cast<std::size_t>(kCounters[i])] - before_[i];
    }
    return Visits{moved[0], moved[1], moved[2], moved[3], moved[4]};
}

void Baseline::record(std::string name, const Visits& visits) {
    visits_.emplace_back(std::move(name), visits);
}

void Baseline::record_ledger(std::string name, std::uint64_t value) {
    ledger_.emplace_back(std::move(name), value);
}

std::string Baseline::to_text() const {
    std::string out = kHeader;
    for (const auto& [name, v] : visits_) {
        out += "visits " + name + " " + std::to_string(v.laid) + " " + std::to_string(v.measured) +
               " " + std::to_string(v.cached_layout) + " " + std::to_string(v.cached_measure) +
               " " + std::to_string(v.dirtied) + "\n";
    }
    out += "\n";
    for (const auto& [name, value] : ledger_) {
        out += "ledger " + name + " " + std::to_string(value) + "\n";
    }
    return out;
}

bool Baseline::compare(const std::string& committed, std::vector<std::string>& problems) const {
    std::map<std::string, Visits> want_visits;
    std::map<std::string, std::uint64_t> want_ledger;
    std::istringstream in(committed);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        std::istringstream fields(line);
        std::string kind;
        std::string name;
        fields >> kind >> name;
        if (kind == "visits") {
            Visits v;
            fields >> v.laid >> v.measured >> v.cached_layout >> v.cached_measure >> v.dirtied;
            want_visits[name] = v;
        } else if (kind == "ledger") {
            std::uint64_t value = 0;
            fields >> value;
            want_ledger[name] = value;
        }
    }
    const std::size_t before = problems.size();
    for (const auto& [name, got] : visits_) {
        const auto found = want_visits.find(name);
        if (found == want_visits.end()) {
            problems.push_back("baseline: no recorded entry for visits " + name);
            continue;
        }
        if (got.laid > found->second.laid || got.measured > found->second.measured) {
            problems.push_back("baseline: " + name + " did more work than recorded (laid " +
                               std::to_string(got.laid) + " > " +
                               std::to_string(found->second.laid) + " or measured " +
                               std::to_string(got.measured) + " > " +
                               std::to_string(found->second.measured) + ")");
        }
        want_visits.erase(found);
    }
    for (const auto& [name, value] : ledger_) {
        const auto found = want_ledger.find(name);
        if (found == want_ledger.end()) {
            problems.push_back("baseline: no recorded entry for ledger " + name);
            continue;
        }
        if (value > found->second) {
            problems.push_back("baseline: ledger " + name + " is " + std::to_string(value) +
                               ", recorded at most " + std::to_string(found->second));
        }
        want_ledger.erase(found);
    }
    for (const auto& entry : want_visits) {
        problems.push_back("baseline: recorded visits " + entry.first + " is no longer produced");
    }
    for (const auto& entry : want_ledger) {
        problems.push_back("baseline: recorded ledger " + entry.first + " is no longer produced");
    }
    return problems.size() == before;
}

} // namespace tessera::layout_parity
