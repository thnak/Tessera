// SPDX-License-Identifier: MIT
//
// Deterministic work baselines of the current engine (ADR-143 section 5, items 3, 4 and 6): how
// many nodes the engine laid out, measured and answered from cache for each corpus case and each
// list scenario, and the node ledger. They are integer counters, never wall clock. The committed
// file is tests/golden/perf/layout_parity_baseline.txt; a run may do at most the recorded work.

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tessera::layout_parity {

struct Visits {
    std::uint64_t laid = 0;
    std::uint64_t measured = 0;
    std::uint64_t cached_layout = 0;
    std::uint64_t cached_measure = 0;
    std::uint64_t dirtied = 0;
};

// Reads the process-wide layout counters: construct before the call under test, `take` after.
class VisitProbe {
public:
    VisitProbe();
    [[nodiscard]] Visits take() const;

private:
    std::vector<std::uint64_t> before_;
};

class Baseline {
public:
    void record(std::string name, const Visits& visits);
    void record_ledger(std::string name, std::uint64_t value);

    // The committed-file form, with its explanatory header.
    [[nodiscard]] std::string to_text() const;

    // Compares against the committed text: every recorded entry must exist and may do at most the
    // recorded laid and measured work (cache hits and dirtied counts are informational), every
    // ledger value must be at most the recorded one, and no committed entry may be left unrecorded.
    // Appends one line per violation to `problems`.
    bool compare(const std::string& committed, std::vector<std::string>& problems) const;

private:
    std::vector<std::pair<std::string, Visits>> visits_;
    std::vector<std::pair<std::string, std::uint64_t>> ledger_;
};

} // namespace tessera::layout_parity
