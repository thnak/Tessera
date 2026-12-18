// SPDX-License-Identifier: MIT

// Issue #1793: the declared media source list of a `Video`/`AudioPlayer` node. Only those two
// kinds carry `media_sources`; the list is bounded and each entry names a non-empty `src`.

#include "validate_internal.hpp"

#include <cstddef>
#include <string>

namespace tessera::compiler::ir {
namespace {

constexpr std::size_t kMaxMediaSources = 16;

} // namespace

void validate_media_sources(ValidationContext& context, const Node& node) {
    if (node.media_sources.empty()) {
        return;
    }
    if (node.kind != NodeKind::Video && node.kind != NodeKind::AudioPlayer) {
        context.report("TESSERA_IR_MALFORMED",
                       "only a Video or AudioPlayer has a media `sources` list", node.source);
        return;
    }
    if (node.media_sources.size() > kMaxMediaSources) {
        context.report("TESSERA_IR_UNSUPPORTED",
                       "a media component has " + std::to_string(node.media_sources.size()) +
                           " sources; at most " + std::to_string(kMaxMediaSources) +
                           " are supported",
                       node.source);
    }
    for (const MediaSourceDecl& source : node.media_sources) {
        if (source.src.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a media source has an empty `src`",
                           node.source);
        }
    }
}

} // namespace tessera::compiler::ir
