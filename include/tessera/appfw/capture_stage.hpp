// SPDX-License-Identifier: MIT
//
// The compute stage seam (docs/design/compute-dataflow.md sections 4.1, 8, 10.2). A stage is an
// internal class wired in the pipeline's constructor - not a Service, not resolvable by TSX.
// The reference implementation is the CPU stage (the test oracle, non-negotiable 6: goldens come
// from lavapipe/CPU only); an RHI-compute stage and a user-library stage (the Windows TensorRT
// object-detection app's plug point) implement the same two functions.
//
// **The developer pattern this header exists for.** An app that wants CUDA/TensorRT detection
// writes its own `CaptureStage` subclass in its own service, owns its library context inside it,
// and hands a `unique_ptr<CaptureStage>` to the pipeline at the composition root. The core never
// names a vendor type, includes a vendor header or builds a vendor step (design section 8): the
// stage's `process` receives two pool-lease views - plain CPU spans - and the developer's code
// does whatever it likes between them (copy in, run inference, copy detections out). A stage that
// cannot interoperate zero-copy uses the CPU upload path (design 5.2); the pipeline counts it.
//
// Thread rule: `process` runs on the pipeline's compute thread, between frames, never on the UI
// thread. It must not touch the scene, services, observables or the rhi::Device (design 4.2
// rule 4). It returns an error value for a library failure; the pipeline maps that to
// `CaptureStateKind::StageFailed` and drains - it never retries in a loop.

#pragma once

#include "tessera/appfw/capture_pool.hpp"
#include "tessera/appfw/capture_types.hpp"

#include <expected>
#include <string_view>

namespace tessera::appfw {

class CaptureStage {
public:
    CaptureStage() = default;
    CaptureStage(const CaptureStage&) = delete;
    CaptureStage& operator=(const CaptureStage&) = delete;
    virtual ~CaptureStage() = default;

    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
    [[nodiscard]] virtual StageKind kind() const noexcept = 0;

    // Transform `in` into `out`. Both are views over pool slots; the stage writes its result
    // into `out.pixels` and may adjust `out.meta`. The pipeline owns both leases and returns
    // them to the pool after `process` returns. `gain` is the pipeline's current command value
    // (the `set_gain` command) - a stage that does not use it ignores it. No allocation on the
    // steady-state path: a stage's buffers are sized at construction/open, not per frame.
    [[nodiscard]] virtual std::expected<void, CaptureError> process(FrameLeaseView in, FrameLeaseView out,
                                                      float gain) = 0;
};

// The reference CPU stage: echoes the input into the output, scaled by `gain` (clamped to
// [0, 2]) and mirrored when `in.meta` carries the pipeline's mirror flag - the mirror rule of
// media-capture-v1 section 4 lives here so both preview (mirrored for a front camera) and
// capture (unmirrored) show it. Deterministic: the same input always produces the same output,
// which is what makes it a test oracle.
class CpuStage final : public CaptureStage {
public:
    [[nodiscard]] std::string_view name() const noexcept override {
        return "cpu";
    }
    [[nodiscard]] StageKind kind() const noexcept override {
        return StageKind::Cpu;
    }

    [[nodiscard]] std::expected<void, CaptureError> process(FrameLeaseView in, FrameLeaseView out,
                                              float gain) override;

private:
    static float clamp_gain(float gain) noexcept;
};

} // namespace tessera::appfw
