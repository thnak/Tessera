// SPDX-License-Identifier: MIT

// The pipeline half of position (FLIP) layout animation (element-transitions-v1.md section 3.7).
// The observer itself is `layout_motion.cpp`; this is the one place that also paints the slide's
// first sample, which needs the pipeline's retained paint samples.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/frame_pipeline.hpp"

namespace tessera::ui::frame {

std::size_t FramePipeline::observe_layout_motion(Node& root, paint::StyleProvider& styles,
                                                 bool animate) {
    const LayoutMotion::Result result = layout_motion_.observe(root, styles, *animations_, animate);
    if (result.started == 0) {
        return 0;
    }
    // The slide starts after this frame's tick, so the loop must run again for its first sample,
    // and this frame must already show it at the old position.
    loop_->request_frame();
    if (interpolate_) {
        sample_zero_time(root);
    }
    return result.started;
}

} // namespace tessera::ui::frame
