// SPDX-License-Identifier: MIT
//
// The undo/redo history of the note being edited. A typing run is one undo step: consecutive edits
// of one field coalesce until a word ends, the field changes, or the run gets long, so Ctrl+Z walks
// back a word at a time instead of a keystroke at a time. There is no clock; the rule only reads
// the edits, so the tests are deterministic.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace notes {

struct Snapshot {
    std::string title;
    std::string body;
    std::string tags;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

enum class Field { Title, Body, Tags };

class History {
  public:
    static constexpr std::size_t kLimit = 200;
    static constexpr std::size_t kRun = 24;

    void reset() {
        undo_.clear();
        redo_.clear();
        last_ = std::nullopt;
        run_ = 0;
        word_end_ = false;
    }

    // `before` is the state the edit started from; `after` the new text of `field`.
    void record(const Snapshot& before, Field field, std::string_view after) {
        const bool continues = last_ == field && !word_end_ && run_ < kRun;
        if (!continues) {
            undo_.push_back(before);
            if (undo_.size() > kLimit) {
                undo_.erase(undo_.begin());
            }
            run_ = 0;
        }
        ++run_;
        last_ = field;
        word_end_ = !after.empty() && std::isspace(static_cast<unsigned char>(after.back())) != 0;
        redo_.clear();
    }

    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }

    std::optional<Snapshot> undo(const Snapshot& now) {
        if (undo_.empty()) {
            return std::nullopt;
        }
        Snapshot back = std::move(undo_.back());
        undo_.pop_back();
        redo_.push_back(now);
        last_ = std::nullopt;
        return back;
    }

    std::optional<Snapshot> redo(const Snapshot& now) {
        if (redo_.empty()) {
            return std::nullopt;
        }
        Snapshot forward = std::move(redo_.back());
        redo_.pop_back();
        undo_.push_back(now);
        last_ = std::nullopt;
        return forward;
    }

  private:
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    std::optional<Field> last_;
    std::size_t run_ = 0;
    bool word_end_ = false;
};

} // namespace notes
