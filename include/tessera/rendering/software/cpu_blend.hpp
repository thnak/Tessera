// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"

namespace tessera::rendering::software {

// `mix-blend-mode` for the CPU layer twin (offscreen-layers.md section 5.2g): composites a layer
// pair (`black`/`white`, the premultiplied colour and alpha recovered from the two opaque
// canvases) into `destination` with the mode's blend function, the twin of the GPU blend
// composite. The destination is opaque, so the backdrop alpha is 1 and the isolated result
// reduces to `co = (1 - as') * Cb + B(Cb, Cs') * as'` with `as' = A * opacity` — the exact
// Compositing 1 form gpu::composite_blend evaluates for an opaque backdrop.
//
// Only pixels whose centre lies in `region` (the same rule as cpu_layer.hpp's composite_layer)
// are touched. All three canvases must have the same size, otherwise nothing happens. A `Normal`
// mode is source-over, identical to composite_layer.
void composite_blend_layer(CpuCanvas& destination, const CpuCanvas& black, const CpuCanvas& white,
                           const rhi::Rect& region, float opacity, gpu::LayerBlendMode mode);

} // namespace tessera::rendering::software
