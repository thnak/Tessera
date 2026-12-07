// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>

// Image load outcome reporting (issue #1358, the rest of #1299). The paint sink is where an image
// is decoded and uploaded, so it is the only place that knows which candidate of a source chain
// painted or that the whole chain failed. This header is the seam that carries that outcome back
// to the host without the sink knowing about events: a node's payload holds a borrowed
// `ImageLoadObserver`, the paint pass copies it into the `ImageDraw`, and the sink reports once
// per draw it resolves.
//
// `ImageLoadTracker` is the stock observer. It turns the per-draw reports (which repeat every
// repaint) into the DOM-like `onLoad` / `onError` contract: one call per *resolved selection*.
// A selection is the matching candidate chain plus the candidate the paint pass chose, so a media
// or DPR change that selects a different source restarts the chain and the old selection's outcome
// is never delivered afterwards. Reports run on the thread that paints (the UI thread), inside the
// paint call, so a handler must only record or schedule work.

namespace tessera::ui::paint {

enum class ImageLoadOutcome : std::uint8_t {
    loaded,    // a candidate decoded, uploaded and was drawn; `source_index` names it
    exhausted, // every matching candidate failed to load or decode
};

struct ImageLoadReport {
    ImageLoadOutcome outcome = ImageLoadOutcome::exhausted;
    // Index into the draw's candidate list of the winning source (0 for a single-source draw).
    // Meaningless for `exhausted`.
    std::size_t source_index = 0;
    // Identifies the resolved selection (hash of the chain and the chosen candidate).
    std::uint64_t selection = 0;
};

class ImageLoadObserver {
public:
    virtual ~ImageLoadObserver() = default;
    virtual void on_image_load(const ImageLoadReport& report) = 0;
};

// Stable key of a selection: the candidate sources in order plus the chosen asset.
[[nodiscard]] std::uint64_t image_selection_key(const void* sources, std::size_t count,
                                                std::string_view chosen);

class ImageLoadTracker final : public ImageLoadObserver {
public:
    using LoadHandler = std::function<void(std::size_t source_index)>;
    using ErrorHandler = std::function<void()>;

    void set_handlers(LoadHandler on_load, ErrorHandler on_error) {
        on_load_ = std::move(on_load);
        on_error_ = std::move(on_error);
    }

    // Delivers at most one handler call per distinct (selection, outcome). A report for a
    // selection other than the last one starts a new chain.
    void on_image_load(const ImageLoadReport& report) override;

    [[nodiscard]] std::size_t load_count() const {
        return load_count_;
    }
    [[nodiscard]] std::size_t error_count() const {
        return error_count_;
    }

private:
    LoadHandler on_load_;
    ErrorHandler on_error_;
    bool has_last_ = false;
    std::uint64_t last_selection_ = 0;
    ImageLoadOutcome last_outcome_ = ImageLoadOutcome::exhausted;
    std::size_t last_index_ = 0;
    std::size_t load_count_ = 0;
    std::size_t error_count_ = 0;
};

} // namespace tessera::ui::paint
