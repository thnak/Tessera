// SPDX-License-Identifier: MIT

// ADR-092 (#1299): the structured responsive source list a node may carry. Only an `Image` has one;
// the group count and the total candidate count are capped, every group has at least one file, and
// each file names a `src` and at most one descriptor. The runtime's `ResponseSources`
// (include/tessera/ui/paint/image_source.hpp) is the target; `tessera_ir` links no UI, so its caps
// are mirrored here exactly as `emit_image.cpp` mirrors them.

#include "validate_internal.hpp"

#include <cstddef>
#include <string>

namespace tessera::compiler::ir {
namespace {

// Mirrors `paint::kMaxImageSourceGroups` / `paint::kMaxImageSources`. The candidate cap is on the
// **whole list**, not one group: the runtime holds one fixed 8-slot array for every group, and
// `emit_image.cpp` sums the groups before it emits, so 8 groups of 8 would pass a per-group check
// and then fail late in codegen. Checked here so the IR reports it at the right stage.
constexpr std::size_t kMaxGroups = 8;
constexpr std::size_t kMaxFilesPerGroup = 8;
constexpr std::size_t kMaxFiles = 8;

} // namespace

void validate_image_sources(ValidationContext& context, const Node& node) {
    if (node.image_sources.empty()) {
        return;
    }
    if (node.kind != NodeKind::Image) {
        context.report("TESSERA_IR_MALFORMED", "only an Image has a `sources` list", node.source);
        return;
    }
    if (node.image_sources.size() > kMaxGroups) {
        context.report("TESSERA_IR_UNSUPPORTED",
                       "an Image has " + std::to_string(node.image_sources.size()) +
                           " source groups; at most " + std::to_string(kMaxGroups) +
                           " are supported",
                       node.source);
    }
    std::size_t total = 0;
    for (const ImageSourceGroup& group : node.image_sources) {
        total += group.candidates.size();
        if (group.candidates.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a source group has no candidates", node.source);
            continue;
        }
        if (group.candidates.size() > kMaxFilesPerGroup) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "a source group has " + std::to_string(group.candidates.size()) +
                               " candidates; at most " + std::to_string(kMaxFilesPerGroup) +
                               " are supported",
                           node.source);
        }
        for (const ImageSourceFile& file : group.candidates) {
            if (file.src.empty()) {
                context.report("TESSERA_IR_MALFORMED", "a source candidate has an empty `src`",
                               node.source);
            }
            if (file.x > 0.0f && file.w != 0) {
                context.report("TESSERA_IR_MALFORMED",
                               "a source candidate has both an `x` and a `w` descriptor",
                               node.source);
            }
        }
    }
    if (total > kMaxFiles) {
        context.report("TESSERA_IR_UNSUPPORTED",
                       "an Image has " + std::to_string(total) +
                           " source candidates in all; at most " + std::to_string(kMaxFiles) +
                           " are supported",
                       node.source);
    }
}

} // namespace tessera::compiler::ir
