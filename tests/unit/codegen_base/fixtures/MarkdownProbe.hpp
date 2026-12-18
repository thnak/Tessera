// SPDX-License-Identifier: MIT
// Developer class of the `MarkdownProbe` fixture (ADR-040, issue #1615): the Markdown codegen TSX
// test (`codegen_markdown_runtime_tests`) compiles the generated base produced at build time by
// `codegen_markdown_tsx_emit` and drives the generated Markdown bindings.
#pragma once

#include "MarkdownProbe.g.hpp"

namespace demo {

class MarkdownProbe final : public gen::MarkdownProbeBase<MarkdownProbe> {
private:
    friend struct gen::MarkdownProbeBase<MarkdownProbe>;
};

} // namespace demo
