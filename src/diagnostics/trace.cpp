// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/export.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/runtime/clock.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

namespace tessera::diagnostics {
namespace {

constexpr const char* kProcessName = "Tessera";
constexpr const char* kCpuTrackName = "CPU";
constexpr const char* kGpuTrackName = "GPU";
constexpr std::uint64_t kGpuTrackId = 2;
constexpr std::uint64_t kCpuTrackId = 1;

void append_json_string(std::string& out, std::string_view value) {
    out.push_back('"');
    for (const unsigned char c : value) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        default:
            if (c < 0x20U) {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(kHex[(c >> 4U) & 0xFU]);
                out.push_back(kHex[c & 0xFU]);
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

const char* phase_name(TracePhase phase) {
    switch (phase) {
    case TracePhase::Begin:
        return "B";
    case TracePhase::End:
        return "E";
    case TracePhase::Instant:
        return "i";
    case TracePhase::Complete:
        return "X";
    }
    return "i";
}

void append_track_metadata(std::string& out, bool& first) {
    const auto separator = [&out, &first]() {
        if (!first) {
            out.push_back(',');
        }
        first = false;
    };
    separator();
    out += "{\"name\":\"process_name\",\"ph\":\"M\",\"pid\":1,\"args\":{\"name\":";
    append_json_string(out, kProcessName);
    out += "}}";
    separator();
    out += "{\"name\":\"thread_name\",\"ph\":\"M\",\"pid\":1,\"tid\":1,\"args\":{\"name\":";
    append_json_string(out, kCpuTrackName);
    out += "}}";
    separator();
    out += "{\"name\":\"thread_name\",\"ph\":\"M\",\"pid\":1,\"tid\":2,\"args\":{\"name\":";
    append_json_string(out, kGpuTrackName);
    out += "}}";
}

void append_event(std::string& out, const TraceEvent& event) {
    out += "{\"name\":";
    append_json_string(out, event.name);
    out += ",\"cat\":";
    append_json_string(out, trace_category_name(event.category));
    out += ",\"ph\":\"";
    out += phase_name(event.phase);
    out += "\",\"ts\":";
    out += std::to_string(event.ts);
    if (event.phase == TracePhase::Complete) {
        out += ",\"dur\":";
        out += std::to_string(event.duration);
    }
    out += ",\"pid\":1,\"tid\":";
    out += std::to_string(event.track == TraceTrack::Gpu ? kGpuTrackId : kCpuTrackId);
    if (event.phase == TracePhase::Instant) {
        out += ",\"s\":\"t\"";
    }
    out += ",\"args\":{\"frame\":";
    out += std::to_string(event.frame);
    out += ",\"tick\":";
    out += std::to_string(event.tick);
    out += "}}";
}

template<typename EachEvent>
void append_events(std::string& out, bool& first, EachEvent&& each, std::size_t max_events,
                   std::size_t max_text_bytes, std::size_t& emitted, bool& truncated) {
    std::string entry;
    each([&](const TraceEvent& event) {
        if (emitted >= max_events) {
            truncated = true;
            return;
        }
        entry.clear();
        append_event(entry, event);
        if (max_text_bytes != 0 && out.size() + entry.size() + 1 + 48 > max_text_bytes) {
            truncated = true;
            return;
        }
        if (!first) {
            out.push_back(',');
        }
        first = false;
        out += entry;
        ++emitted;
    });
}

} // namespace

std::string_view trace_category_name(TraceCategory category) {
    switch (category) {
    case TraceCategory::Frame:
        return "frame";
    case TraceCategory::Input:
        return "input";
    case TraceCategory::Style:
        return "style";
    case TraceCategory::Layout:
        return "layout";
    case TraceCategory::Paint:
        return "paint";
    case TraceCategory::Rhi:
        return "rhi";
    case TraceCategory::Async:
        return "async";
    case TraceCategory::Text:
        return "text";
    case TraceCategory::Gpu:
        return "gpu";
    case TraceCategory::Service:
        return "service";
    case TraceCategory::Stage:
        return "stage";
    }
    return "frame";
}

const TraceEvent& TraceRecorder::EventView::operator[](std::size_t index) const noexcept {
    return events_[(head_ + index) % capacity_];
}

const TraceEvent& TraceRecorder::EventView::Iterator::operator*() const noexcept {
    return (*view_)[index_];
}

const TraceEvent* TraceRecorder::EventView::Iterator::operator->() const noexcept {
    return &(*view_)[index_];
}

TraceRecorder::EventView::Iterator& TraceRecorder::EventView::Iterator::operator++() noexcept {
    ++index_;
    return *this;
}

TraceRecorder::EventView::Iterator TraceRecorder::EventView::Iterator::operator++(int) noexcept {
    Iterator copy = *this;
    ++index_;
    return copy;
}

bool TraceRecorder::EventView::Iterator::operator==(const Iterator& other) const noexcept {
    return view_ == other.view_ && index_ == other.index_;
}

TraceRecorder::TraceRecorder(std::size_t capacity)
    : TraceRecorder(capacity, nullptr, true) {}

TraceRecorder::TraceRecorder(std::size_t capacity, const runtime::Clock* clock, bool started)
    : events_(std::make_unique<TraceEvent[]>(std::max<std::size_t>(1, capacity))),
      capacity_(std::max<std::size_t>(1, capacity)),
      clock_(clock),
      active_(started) {}

std::uint64_t TraceRecorder::now_us() const noexcept {
    if (clock_ == nullptr) {
        return next_ts_;
    }
    const double seconds = clock_->now_seconds();
    if (!(seconds > 0.0) || !std::isfinite(seconds)) {
        return 0;
    }
    return static_cast<std::uint64_t>(seconds * 1'000'000.0);
}

std::uint64_t TraceRecorder::next_timestamp() const noexcept {
    return clock_ != nullptr ? now_us() : next_ts_;
}

std::uint64_t TraceRecorder::stamp() noexcept {
    return clock_ != nullptr ? now_us() : next_ts_++;
}

void TraceRecorder::begin(std::string_view name, TraceCategory category, std::uint64_t frame,
                          std::uint64_t tick) {
    if (!active_) {
        return;
    }
    TraceEvent event;
    event.phase = TracePhase::Begin;
    event.category = category;
    event.name = name;
    event.ts = stamp();
    event.frame = frame;
    event.tick = tick;
    event.depth = depth_;
    ++depth_;
    push(event);
}

void TraceRecorder::end(std::string_view name, TraceCategory category, std::uint64_t frame,
                        std::uint64_t tick) {
    if (!active_) {
        return;
    }
    if (depth_ > 0) {
        --depth_;
    }
    TraceEvent event;
    event.phase = TracePhase::End;
    event.category = category;
    event.name = name;
    event.ts = stamp();
    event.frame = frame;
    event.tick = tick;
    event.depth = depth_;
    push(event);
}

void TraceRecorder::instant(std::string_view name, TraceCategory category, std::uint64_t frame,
                            std::uint64_t tick) {
    if (!active_) {
        return;
    }
    TraceEvent event;
    event.phase = TracePhase::Instant;
    event.category = category;
    event.name = name;
    event.ts = stamp();
    event.frame = frame;
    event.tick = tick;
    event.depth = depth_;
    push(event);
}

void TraceRecorder::complete(std::string_view name, TraceCategory category,
                             std::uint64_t duration_us, TraceTrack track, std::uint64_t frame,
                             std::uint64_t tick) {
    if (!active_) {
        return;
    }
    TraceEvent event;
    event.phase = TracePhase::Complete;
    event.category = category;
    event.track = track;
    event.name = name;
    event.duration = duration_us;
    if (clock_ != nullptr) {
        const std::uint64_t now = now_us();
        event.ts = now >= duration_us ? now - duration_us : 0;
    } else {
        event.ts = next_ts_++;
    }
    event.frame = frame;
    event.tick = tick;
    event.depth = depth_;
    push(event);
}

void TraceRecorder::clear() {
    head_ = 0;
    size_ = 0;
    dropped_ = 0;
    next_ts_ = 0;
    depth_ = 0;
}

void TraceRecorder::push(TraceEvent event) {
    if (size_ == capacity_) {
        events_[head_] = event;
        head_ = (head_ + 1) % capacity_;
        ++dropped_;
        return;
    }
    events_[(head_ + size_) % capacity_] = event;
    ++size_;
}

TraceSpan::TraceSpan(TraceRecorder& recorder, std::string_view name, TraceCategory category,
                     std::uint64_t frame, std::uint64_t tick)
    : recorder_(&recorder),
      name_(name),
      category_(category),
      frame_(frame),
      tick_(tick),
      active_(true) {
    recorder_->begin(name_, category_, frame_, tick_);
}

TraceSpan::~TraceSpan() {
    end();
}

TraceSpan::TraceSpan(TraceSpan&& other) noexcept
    : recorder_(other.recorder_),
      name_(other.name_),
      category_(other.category_),
      frame_(other.frame_),
      tick_(other.tick_),
      active_(other.active_) {
    other.active_ = false;
    other.recorder_ = nullptr;
}

TraceSpan& TraceSpan::operator=(TraceSpan&& other) noexcept {
    if (this != &other) {
        end();
        recorder_ = other.recorder_;
        name_ = other.name_;
        category_ = other.category_;
        frame_ = other.frame_;
        tick_ = other.tick_;
        active_ = other.active_;
        other.active_ = false;
        other.recorder_ = nullptr;
    }
    return *this;
}

void TraceSpan::end() {
    if (!active_ || recorder_ == nullptr) {
        return;
    }
    recorder_->end(name_, category_, frame_, tick_);
    active_ = false;
}

std::string to_chrome_trace_json(const TraceRecorder& recorder) {
    const TraceRecorder::EventView events = recorder.events();
    std::string out;
    if (events.empty()) {
        return "[]";
    }
    out.reserve(events.size() * 128 + 256);
    out.push_back('[');
    bool first = true;
    append_track_metadata(out, first);
    for (const TraceEvent& event : events) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        append_event(out, event);
    }
    out.push_back(']');
    return out;
}

std::string to_perfetto_trace_json(const TraceRecorder& recorder) {
    const TraceRecorder::EventView events = recorder.events();
    if (events.empty()) {
        return "{\"traceEvents\":[]}";
    }
    std::string out;
    out.reserve(events.size() * 128 + 320);
    out += "{\"traceEvents\":[";
    bool first = true;
    append_track_metadata(out, first);
    for (const TraceEvent& event : events) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        append_event(out, event);
    }
    out += "],\"displayTimeUnit\":\"ms\"}";
    return out;
}

std::string chrome_trace_json(std::span<const TraceEvent> events, ExportLimits limits) {
    std::string out;
    out.reserve(std::min<std::size_t>(limits.max_text_bytes, events.size() * 128 + 256));
    out += "{\"traceEvents\":[";
    bool first = true;
    const std::size_t max_events = limits.max_events;
    const std::size_t skip = events.size() > max_events ? events.size() - max_events : 0;
    std::size_t emitted = 0;
    bool truncated = skip > 0;
    if (skip < events.size()) {
        append_track_metadata(out, first);
    }
    append_events(
        out, first,
        [&](auto&& visit) {
            for (std::size_t index = skip; index < events.size(); ++index) {
                visit(events[index]);
            }
        },
        max_events, limits.max_text_bytes, emitted, truncated);
    const std::size_t dropped = events.size() - emitted;
    truncated = truncated || dropped > 0;
    out += "],\"truncated\":";
    out += truncated ? "true" : "false";
    out += ",\"droppedEvents\":";
    out += std::to_string(dropped);
    out.push_back('}');
    return out;
}

} // namespace tessera::diagnostics
