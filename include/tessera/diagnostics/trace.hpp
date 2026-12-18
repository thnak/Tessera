// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Span tracing is a development and automation feature, never a production one: ADR-022 decision 11
// requires disabled diagnostics to add zero measurable frame time, and
// docs/specs/diagnostics-config-v1.md section 5 keeps `tracing` off in the production profile.
//
// TESSERA_ENABLE_TRACING=OFF (the default) removes the recorder from the build entirely: the type
// below stores nothing, every method inlines to nothing, and no event ring or JSON encoder is
// compiled. Automation call sites keep compiling and `collect_trace()` still answers with the
// documented empty Chrome document (docs/specs/headless-automation-v1.md section 7.1), so nothing
// downstream needs to know which flavour it was built against. Only the recorder's own query
// surface (`events()`), which exists for tests, is unavailable when tracing is off.
#if defined(TESSERA_ENABLE_TRACING)

#include <cstddef>
#include <iterator>
#include <memory>

namespace tessera::runtime {
class Clock;
}

namespace tessera::diagnostics {

enum class TraceCategory : std::uint8_t {
    Frame,
    Input,
    Style,
    Layout,
    Paint,
    Rhi,
    Async,
    Text,
    Gpu,
    Service,
    Stage,
};

enum class TracePhase : std::uint8_t { Begin, End, Instant, Complete };

// Chrome Trace tracks are (pid, tid) pairs. CPU zones share tid 1; GPU timestamp intervals arrive
// on tid 2 with `ph: "X"` complete events so Perfetto renders a distinct GPU track beside the CPU.
enum class TraceTrack : std::uint8_t { Cpu, Gpu };

[[nodiscard]] std::string_view trace_category_name(TraceCategory category);

struct TraceEvent {
    TracePhase phase = TracePhase::Instant;
    TraceCategory category = TraceCategory::Frame;
    TraceTrack track = TraceTrack::Cpu;
    std::string_view name;
    std::uint64_t ts = 0;
    std::uint64_t duration = 0; // microseconds, Complete events only
    std::uint64_t frame = 0;
    std::uint64_t tick = 0;
    std::uint32_t depth = 0;
};

// Bounded ring of span events. The storage is allocated once in the constructor; begin/end/instant
// and complete only write into that fixed storage (no allocation on the hot path). Names are
// string_views and must outlive the recorder (interned literals in practice). With a Clock
// attached, timestamps are the clock's microseconds (deterministic under ManualClock); without one
// they are a deterministic sequence so legacy golden traces stay reproducible.
class TraceRecorder {
public:
    // Chronological, read-only view over the ring. Returned by value; it borrows the recorder's
    // storage like the former `const std::deque<TraceEvent>&` accessor did.
    class EventView {
    public:
        class Iterator {
        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = TraceEvent;
            using difference_type = std::ptrdiff_t;
            using pointer = const TraceEvent*;
            using reference = const TraceEvent&;

            Iterator() noexcept = default;

            [[nodiscard]] const TraceEvent& operator*() const noexcept;
            [[nodiscard]] const TraceEvent* operator->() const noexcept;
            Iterator& operator++() noexcept;
            Iterator operator++(int) noexcept;
            [[nodiscard]] bool operator==(const Iterator& other) const noexcept;
            [[nodiscard]] bool operator!=(const Iterator& other) const noexcept {
                return !(*this == other);
            }

        private:
            friend class EventView;
            Iterator(const EventView* view, std::size_t index) noexcept
                : view_(view),
                  index_(index) {}
            const EventView* view_ = nullptr;
            std::size_t index_ = 0;
        };

        [[nodiscard]] std::size_t size() const noexcept {
            return size_;
        }
        [[nodiscard]] bool empty() const noexcept {
            return size_ == 0;
        }
        [[nodiscard]] const TraceEvent& operator[](std::size_t index) const noexcept;
        [[nodiscard]] const TraceEvent& front() const noexcept {
            return (*this)[0];
        }
        [[nodiscard]] const TraceEvent& back() const noexcept {
            return (*this)[size_ - 1];
        }
        [[nodiscard]] Iterator begin() const noexcept {
            return Iterator(this, 0);
        }
        [[nodiscard]] Iterator end() const noexcept {
            return Iterator(this, size_);
        }

    private:
        friend class TraceRecorder;
        EventView(const TraceEvent* events, std::size_t head, std::size_t size,
                  std::size_t capacity) noexcept
            : events_(events),
              head_(head),
              size_(size),
              capacity_(capacity) {}

        const TraceEvent* events_ = nullptr;
        std::size_t head_ = 0;
        std::size_t size_ = 0;
        std::size_t capacity_ = 0;
    };

    explicit TraceRecorder(std::size_t capacity = 1024);
    TraceRecorder(std::size_t capacity, const runtime::Clock* clock, bool started);

    // Clock injection: when non-null, events stamp clock microseconds instead of the sequence.
    void set_clock(const runtime::Clock* clock) noexcept {
        clock_ = clock;
    }
    // Start/stop gate: a stopped recorder drops every event after one inline branch, so an attached
    // but stopped tracer costs no ring write and no timestamp read.
    void start() noexcept {
        active_ = true;
    }
    void stop() noexcept {
        active_ = false;
    }
    [[nodiscard]] bool active() const noexcept {
        return active_;
    }

    void begin(std::string_view name, TraceCategory category, std::uint64_t frame = 0,
               std::uint64_t tick = 0);
    void end(std::string_view name, TraceCategory category, std::uint64_t frame = 0,
             std::uint64_t tick = 0);
    void instant(std::string_view name, TraceCategory category, std::uint64_t frame = 0,
                 std::uint64_t tick = 0);
    // Records a completed interval ending now (clock microseconds when a clock is attached) with
    // `duration_us` — the GPU frame interval from the RHI timestamp query lands here.
    void complete(std::string_view name, TraceCategory category, std::uint64_t duration_us,
                  TraceTrack track = TraceTrack::Gpu, std::uint64_t frame = 0,
                  std::uint64_t tick = 0);

    void clear();

    [[nodiscard]] EventView events() const noexcept {
        return EventView(events_.get(), head_, size_, capacity_);
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return size_;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }
    [[nodiscard]] std::size_t dropped() const noexcept {
        return dropped_;
    }
    [[nodiscard]] std::uint64_t next_timestamp() const noexcept;
    [[nodiscard]] std::uint64_t now_us() const noexcept;

private:
    [[nodiscard]] std::uint64_t stamp() noexcept;
    void push(TraceEvent event);

    std::unique_ptr<TraceEvent[]> events_;
    std::size_t capacity_ = 0;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
    std::size_t dropped_ = 0;
    std::uint64_t next_ts_ = 0;
    std::uint32_t depth_ = 0;
    const runtime::Clock* clock_ = nullptr;
    bool active_ = true;
};

// RAII span: records Begin on construction and End on destruction (or end()). Movable, and the
// moved-from span no longer emits End. The pointer overload checks null and `active()` inline, so a
// disabled or absent tracer costs one predictable branch per zone and never enters the recorder.
class TraceSpan {
public:
    TraceSpan(TraceRecorder& recorder, std::string_view name, TraceCategory category,
              std::uint64_t frame = 0, std::uint64_t tick = 0);
    TraceSpan(TraceRecorder* recorder, std::string_view name, TraceCategory category,
              std::uint64_t frame = 0, std::uint64_t tick = 0) noexcept
        : recorder_(recorder),
          name_(name),
          category_(category),
          frame_(frame),
          tick_(tick),
          active_(recorder != nullptr && recorder->active()) {
        if (active_) {
            recorder_->begin(name_, category_, frame_, tick_);
        }
    }
    ~TraceSpan();

    TraceSpan(const TraceSpan&) = delete;
    TraceSpan& operator=(const TraceSpan&) = delete;

    TraceSpan(TraceSpan&& other) noexcept;
    TraceSpan& operator=(TraceSpan&& other) noexcept;

    void end();

private:
    TraceRecorder* recorder_ = nullptr;
    std::string_view name_;
    TraceCategory category_ = TraceCategory::Frame;
    std::uint64_t frame_ = 0;
    std::uint64_t tick_ = 0;
    bool active_ = false;
};

// Chrome Trace Event JSON (array of B/E/i/X events with process/thread metadata). The output is
// stable for a given recorder and escapes JSON control characters in names and categories.
[[nodiscard]] std::string to_chrome_trace_json(const TraceRecorder& recorder);
// Chrome Trace Event JSON object (`{"traceEvents":[...],"displayTimeUnit":"ms"}`) with the CPU and
// GPU track metadata; this is the document the CLI writes and ui.perfetto.dev opens.
[[nodiscard]] std::string to_perfetto_trace_json(const TraceRecorder& recorder);

} // namespace tessera::diagnostics

#else // TESSERA_ENABLE_TRACING

namespace tessera::runtime {
class Clock;
}

namespace tessera::diagnostics {

// Categories stay available because automation call sites name them; they carry no storage.
enum class TraceCategory : std::uint8_t {
    Frame,
    Input,
    Style,
    Layout,
    Paint,
    Rhi,
    Async,
    Text,
    Gpu,
    Service,
    Stage,
};

enum class TracePhase : std::uint8_t { Begin, End, Instant, Complete };

// Chrome Trace tracks are (pid, tid) pairs. CPU zones share tid 1; GPU timestamp intervals arrive
// on tid 2 with `ph: "X"` complete events so Perfetto renders a distinct GPU track beside the CPU.
enum class TraceTrack : std::uint8_t { Cpu, Gpu };

// No-op recorder for builds without tracing: an empty object whose every method is an empty inline
// body, so the compiler emits no code for any of it and the object occupies no stack.
class TraceRecorder {
public:
    explicit TraceRecorder(std::size_t capacity = 1024) noexcept {
        (void)capacity;
    }
    TraceRecorder(std::size_t capacity, const runtime::Clock*, bool started) noexcept {
        (void)capacity;
        (void)started;
    }

    void set_clock(const runtime::Clock*) noexcept {}
    void start() noexcept {}
    void stop() noexcept {}
    [[nodiscard]] bool active() const noexcept {
        return false;
    }

    void begin(std::string_view, TraceCategory, std::uint64_t = 0, std::uint64_t = 0) noexcept {}
    void end(std::string_view, TraceCategory, std::uint64_t = 0, std::uint64_t = 0) noexcept {}
    void instant(std::string_view, TraceCategory, std::uint64_t = 0, std::uint64_t = 0) noexcept {}
    void complete(std::string_view, TraceCategory, std::uint64_t, TraceTrack = TraceTrack::Gpu,
                  std::uint64_t = 0, std::uint64_t = 0) noexcept {}

    void clear() noexcept {}

    [[nodiscard]] std::size_t size() const noexcept {
        return 0;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return 0;
    }
    [[nodiscard]] std::size_t dropped() const noexcept {
        return 0;
    }
    [[nodiscard]] std::uint64_t next_timestamp() const noexcept {
        return 0;
    }
    [[nodiscard]] std::uint64_t now_us() const noexcept {
        return 0;
    }
};

// Kept so an RAII span declaration never needs its own #if; it records nothing.
class TraceSpan {
public:
    TraceSpan(TraceRecorder&, std::string_view, TraceCategory, std::uint64_t = 0,
              std::uint64_t = 0) noexcept {}
    TraceSpan(TraceRecorder*, std::string_view, TraceCategory, std::uint64_t = 0,
              std::uint64_t = 0) noexcept {}
    ~TraceSpan() = default;

    TraceSpan(const TraceSpan&) = delete;
    TraceSpan& operator=(const TraceSpan&) = delete;

    void end() noexcept {}
};

// The documented empty Chrome document (docs/specs/headless-automation-v1.md section 7.1): a
// `trace` request still succeeds, it just reports no spans.
inline std::string to_chrome_trace_json(const TraceRecorder&) {
    return "[]";
}
inline std::string to_perfetto_trace_json(const TraceRecorder&) {
    return "{\"traceEvents\":[]}";
}

} // namespace tessera::diagnostics

#endif // TESSERA_ENABLE_TRACING
