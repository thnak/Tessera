// SPDX-License-Identifier: MIT

#include "calc_length.hpp"
#include "tessera/ui/style/query/length_math.hpp"

#include <bit>
#include <limits>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace tessera::ui::layout {
namespace {

// Bounds the memory a hostile stylesheet can pin (ADR-127); far past any real screen.
constexpr std::size_t kMaxPrograms = 65536;

struct Slot {
    style::LengthMathValue program;
    std::uint64_t hash = 0;
    std::uint32_t refs = 0;
    bool clamp_zero = false;
};

struct Programs {
    std::mutex mutex;
    std::vector<Slot> slots;
    std::vector<std::uint32_t> free;
    std::unordered_multimap<std::uint64_t, std::uint32_t> by_hash;
};

// Never destroyed: a style with static storage may release its handles after this file's statics.
Programs& programs() {
    static auto* instance = new Programs;
    return *instance;
}

std::uint64_t hash_of(const style::LengthMathValue& program, bool clamp_zero) noexcept {
    std::uint64_t hash = clamp_zero ? 0x9E3779B97F4A7C15ULL : 0xC2B2AE3D27D4EB4FULL;
    for (const style::LengthMathOp& op : program.ops) {
        const std::uint64_t word = (static_cast<std::uint64_t>(op.code) << 48U) |
                                   (static_cast<std::uint64_t>(op.unit) << 40U) |
                                   (static_cast<std::uint64_t>(op.count) << 32U) |
                                   std::bit_cast<std::uint32_t>(op.value);
        hash ^= word + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    }
    return hash;
}

void release(std::uint32_t id) noexcept {
    Programs& all = programs();
    const std::lock_guard lock(all.mutex);
    Slot& slot = all.slots[id];
    if (--slot.refs != 0) {
        return;
    }
    const auto range = all.by_hash.equal_range(slot.hash);
    for (auto it = range.first; it != range.second; ++it) {
        if (it->second == id) {
            all.by_hash.erase(it);
            break;
        }
    }
    slot.program = {};
    all.free.push_back(id);
}

thread_local CalcScope* g_scope = nullptr;

} // namespace

struct CalcRefs {
    std::vector<std::uint32_t> ids;
    std::shared_ptr<const CalcRefs> inherited;

    CalcRefs(std::vector<std::uint32_t> own, std::shared_ptr<const CalcRefs> parent)
        : ids(std::move(own)),
          inherited(std::move(parent)) {}
    CalcRefs(const CalcRefs&) = delete;
    CalcRefs& operator=(const CalcRefs&) = delete;
    ~CalcRefs() {
        for (const std::uint32_t id : ids) {
            release(id);
        }
    }
};

CalcScope::CalcScope() noexcept
    : previous_(g_scope) {
    g_scope = this;
}

CalcScope::~CalcScope() {
    g_scope = previous_;
    for (const std::uint32_t id : ids_) {
        release(id);
    }
}

CalcHold CalcScope::take(const CalcHold& inherited) {
    if (ids_.empty()) {
        return inherited;
    }
    CalcHold hold{std::make_shared<const CalcRefs>(ids_, inherited.refs)};
    ids_.clear();
    return hold;
}

Length make_calc_length(style::LengthMathValue&& program, bool clamp_zero) {
    CalcScope* scope = g_scope;
    if (scope == nullptr) {
        return Length{};
    }
    // Reserved first, so a counted handle is never lost to a failed allocation.
    scope->ids_.reserve(scope->ids_.size() + 1);
    const std::uint64_t hash = hash_of(program, clamp_zero);
    Programs& all = programs();
    const std::lock_guard lock(all.mutex);
    const auto range = all.by_hash.equal_range(hash);
    for (auto it = range.first; it != range.second; ++it) {
        Slot& slot = all.slots[it->second];
        if (slot.clamp_zero == clamp_zero && slot.program == program) {
            ++slot.refs;
            scope->ids_.push_back(it->second);
            return Length{Length::Kind::Calc, static_cast<float>(it->second)};
        }
    }
    std::uint32_t id = 0;
    if (!all.free.empty()) {
        id = all.free.back();
        all.free.pop_back();
    } else if (all.slots.size() < kMaxPrograms) {
        id = static_cast<std::uint32_t>(all.slots.size());
        all.slots.emplace_back();
        // `release` is noexcept, so the free list never grows there.
        all.free.reserve(all.slots.capacity());
    } else {
        return Length{};
    }
    all.by_hash.emplace(hash, id);
    all.slots[id] = Slot{std::move(program), hash, 1, clamp_zero};
    scope->ids_.push_back(id);
    return Length{Length::Kind::Calc, static_cast<float>(id)};
}

float resolve_calc(const Length& length, float basis) noexcept {
    constexpr float kIndefinite = std::numeric_limits<float>::quiet_NaN();
    // `min()`/`max()` could drop a NaN operand, so an indefinite basis is refused up front.
    if (basis != basis) {
        return kIndefinite;
    }
    style::LengthContext context;
    context.font_size = basis; // what `evaluate_length_math` takes a percentage of
    style::LengthDependencies used;
    Programs& all = programs();
    const std::lock_guard lock(all.mutex);
    const Slot& slot = all.slots[static_cast<std::uint32_t>(length.value)];
    const std::optional<float> points = style::evaluate_length_math(slot.program, context, used);
    if (!points) {
        return kIndefinite;
    }
    return slot.clamp_zero && *points < 0.0f ? 0.0f : *points;
}

std::size_t live_calc_programs() noexcept {
    Programs& all = programs();
    const std::lock_guard lock(all.mutex);
    return all.slots.size() - all.free.size();
}

} // namespace tessera::ui::layout
