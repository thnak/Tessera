// SPDX-License-Identifier: MIT

// ADR-097 section 4: what a pass reports about a decision. A remark is not a warning: the console
// stays quiet and `--remarks[=<pass>]` turns them on. A remark with `warning` set is the one an
// author should act on, and the stage that owns the diagnostics channel promotes it to a warning
// (`TESSERA_WINDOWING_INELIGIBLE` is the first).

#pragma once

#include "tessera/compiler/ir/source_span.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::ir::optimize {

enum class RemarkKind : std::uint8_t {
    Applied, // the pass rewrote this
    Missed,  // the pass could have and did not; `reason` says why
    Note,    // a fact about the run that is neither
};

[[nodiscard]] std::string_view remark_kind_name(RemarkKind kind);

struct Remark {
    std::string pass; // kebab-case name of the pass that reported it
    RemarkKind kind = RemarkKind::Note;
    // TESSERA_OPT_<NAME>, or the code of the warning it is promoted to. A string literal: the
    // warning that carries it is a `jsx::Diagnostic`, whose code is a view.
    std::string_view code;
    SourceSpan span; // empty `file` when the remark is about the whole module
    std::string message;
    std::string reason;     // why, for a missed remark; may be empty
    std::string suggestion; // what the author can do; empty when there is nothing to do
    bool warning = false;   // also reported as a warning under `code`
};

// One line: `file:line:column: remark[pass] kind: message: reason [code]`. Deterministic, so a
// test and a build log can compare it byte for byte.
[[nodiscard]] std::string format_remark(const Remark& remark);

// Collects remarks in the order passes report them. Nothing sorts or deduplicates: a pass walks
// the module in IR order, which already is the deterministic order.
class RemarkSink {
public:
    void add(Remark remark);
    [[nodiscard]] const std::vector<Remark>& remarks() const noexcept {
        return remarks_;
    }
    [[nodiscard]] std::vector<Remark> take() noexcept {
        return std::move(remarks_);
    }

private:
    std::vector<Remark> remarks_;
};

} // namespace tessera::compiler::ir::optimize
