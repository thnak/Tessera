// SPDX-License-Identifier: MIT

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <utility>

namespace tessera::layout_parity {

CorpusCase single(std::string name, float width, float height, ui::layout::LayoutInput root,
                  Measurer measurer) {
    CorpusCase result;
    result.name = std::move(name);
    result.measurer = measurer;
    result.viewport = ui::layout::LayoutViewport{width, height};
    result.frames.push_back(finish_ids(std::move(root)));
    return result;
}

std::vector<CorpusGroup> all_groups() {
    std::vector<CorpusGroup> groups;
    groups.push_back(flex_group());
    groups.push_back(flex_more_group());
    groups.push_back(block_text_group());
    groups.push_back(grid_group());
    groups.push_back(grid_lanes_group());
    groups.push_back(table_group());
    groups.push_back(contents_absolute_group());
    groups.push_back(retained_group());
    return groups;
}

} // namespace tessera::layout_parity
