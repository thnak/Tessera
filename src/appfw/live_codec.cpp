// SPDX-License-Identifier: MIT

#include "tessera/appfw/live_codec.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_value.hpp"
#include "tessera/harness/json_write.hpp"

#include <optional>
#include <utility>

namespace tessera::appfw {
namespace {

using harness::JsonValue;

constexpr char kRecordSeparator = '\x1e';

std::string write_json(const JsonValue& value) {
    auto text = harness::to_json(value);
    return text.has_value() ? std::move(*text) : std::string{};
}

LiveEvent malformed(std::string reason) {
    LiveEvent event;
    event.kind = LiveEvent::Kind::Malformed;
    event.text = std::move(reason);
    return event;
}

LiveEvent message(std::string topic, std::string payload) {
    LiveEvent event;
    event.kind = LiveEvent::Kind::Message;
    event.topic = std::move(topic);
    event.payload = std::move(payload);
    return event;
}

LiveEvent plain(LiveEvent::Kind kind, std::string text = {}) {
    LiveEvent event;
    event.kind = kind;
    event.text = std::move(text);
    return event;
}

std::string_view string_of(const JsonValue& object, std::string_view key) {
    const JsonValue* value = object.find(key);
    if (value == nullptr) {
        return {};
    }
    return value->as_string().value_or(std::string_view{});
}

class EnvelopeCodec final : public LiveCodec {
public:
    void reset() override {}
    [[nodiscard]] std::string handshake() const override {
        return {};
    }
    [[nodiscard]] std::string subscribe(std::string_view topic) const override {
        return op("subscribe", topic);
    }
    [[nodiscard]] std::string unsubscribe(std::string_view topic) const override {
        return op("unsubscribe", topic);
    }
    [[nodiscard]] std::string ping_reply() const override {
        return write_json(JsonValue::object({{"op", JsonValue::string("pong")}}));
    }
    [[nodiscard]] std::string publish(std::string_view topic,
                                      std::string_view payload) const override {
        auto data = harness::parse_json(payload);
        if (!data.has_value()) {
            return {};
        }
        return write_json(JsonValue::object({{"op", JsonValue::string("publish")},
                                             {"topic", JsonValue::string(std::string(topic))},
                                             {"data", std::move(*data)}}));
    }

    [[nodiscard]] std::vector<LiveEvent> decode(std::string_view frame) override {
        std::vector<LiveEvent> out;
        auto parsed = harness::parse_json(frame);
        if (!parsed.has_value() || !parsed->is_object()) {
            out.push_back(malformed("frame is not a JSON object"));
            return out;
        }
        const std::string_view operation = string_of(*parsed, "op");
        if (operation == "ping") {
            out.push_back(plain(LiveEvent::Kind::Ping));
        } else if (operation == "close") {
            out.push_back(plain(LiveEvent::Kind::Close, std::string(string_of(*parsed, "reason"))));
        } else if (const JsonValue* data = parsed->find("data");
                   data != nullptr && !string_of(*parsed, "topic").empty()) {
            out.push_back(message(std::string(string_of(*parsed, "topic")), write_json(*data)));
        } else {
            out.push_back(malformed("frame has neither op nor topic and data"));
        }
        return out;
    }

private:
    static std::string op(std::string_view name, std::string_view topic) {
        return write_json(JsonValue::object({{"op", JsonValue::string(std::string(name))},
                                             {"topic", JsonValue::string(std::string(topic))}}));
    }
};

class SignalRJsonCodec final : public LiveCodec {
public:
    explicit SignalRJsonCodec(SignalRConfig config)
        : config_(std::move(config)) {}

    void reset() override {
        handshaken_ = false;
    }
    [[nodiscard]] std::string handshake() const override {
        return write_json(JsonValue::object(
                   {{"protocol", JsonValue::string("json")}, {"version", JsonValue::integer(1)}})) +
               kRecordSeparator;
    }
    [[nodiscard]] std::string subscribe(std::string_view topic) const override {
        return invocation(config_.subscribe_target, topic);
    }
    [[nodiscard]] std::string unsubscribe(std::string_view topic) const override {
        return invocation(config_.unsubscribe_target, topic);
    }
    [[nodiscard]] std::string ping_reply() const override {
        return write_json(JsonValue::object({{"type", JsonValue::integer(6)}})) + kRecordSeparator;
    }
    [[nodiscard]] std::string publish(std::string_view topic,
                                      std::string_view payload) const override {
        auto data = harness::parse_json(payload);
        if (!data.has_value()) {
            return {};
        }
        JsonValue arguments = JsonValue::array();
        arguments.push_back(JsonValue::string(std::string(topic)));
        arguments.push_back(std::move(*data));
        return write_json(JsonValue::object({{"type", JsonValue::integer(1)},
                                             {"target", JsonValue::string(config_.publish_target)},
                                             {"arguments", std::move(arguments)}})) +
               kRecordSeparator;
    }

    [[nodiscard]] std::vector<LiveEvent> decode(std::string_view frame) override {
        std::vector<LiveEvent> out;
        std::size_t begin = 0;
        while (begin < frame.size()) {
            std::size_t end = frame.find(kRecordSeparator, begin);
            if (end == std::string_view::npos) {
                // A frame is a complete message, so an unterminated tail is a protocol error.
                out.push_back(malformed("record is not terminated"));
                break;
            }
            if (end > begin) {
                record(frame.substr(begin, end - begin), out);
            }
            begin = end + 1;
        }
        return out;
    }

private:
    void record(std::string_view text, std::vector<LiveEvent>& out) {
        auto parsed = harness::parse_json(text);
        if (!parsed.has_value() || !parsed->is_object()) {
            out.push_back(malformed("record is not a JSON object"));
            return;
        }
        if (!handshaken_) {
            // The first record is the handshake response, never a hub message.
            const std::string_view error = string_of(*parsed, "error");
            if (!error.empty()) {
                out.push_back(plain(LiveEvent::Kind::HandshakeError, std::string(error)));
            } else {
                handshaken_ = true;
                out.push_back(plain(LiveEvent::Kind::HandshakeOk));
            }
            return;
        }
        const JsonValue* type = parsed->find("type");
        const std::optional<std::int64_t> kind =
            type != nullptr ? type->as_integer() : std::nullopt;
        if (!kind.has_value()) {
            out.push_back(malformed("record has no integer type"));
        } else if (*kind == 1) {
            invocation_in(*parsed, out);
        } else if (*kind == 6) {
            out.push_back(plain(LiveEvent::Kind::Ping));
        } else if (*kind == 7) {
            out.push_back(plain(LiveEvent::Kind::Close, std::string(string_of(*parsed, "error"))));
        }
        // 2 StreamItem, 3 Completion, 4 StreamInvocation, 5 Cancel: not used by a topic client.
    }

    static void invocation_in(const JsonValue& record, std::vector<LiveEvent>& out) {
        const std::string_view target = string_of(record, "target");
        const JsonValue* arguments = record.find("arguments");
        if (target.empty() || arguments == nullptr || !arguments->is_array()) {
            out.push_back(malformed("invocation needs a target and an arguments array"));
            return;
        }
        const auto* list = arguments->as_array();
        out.push_back(message(std::string(target), list->size() == 1 ? write_json(list->front())
                                                                     : write_json(*arguments)));
    }

    static std::string invocation(const std::string& target, std::string_view topic) {
        JsonValue arguments = JsonValue::array();
        arguments.push_back(JsonValue::string(std::string(topic)));
        return write_json(JsonValue::object({{"type", JsonValue::integer(1)},
                                             {"target", JsonValue::string(target)},
                                             {"arguments", std::move(arguments)}})) +
               kRecordSeparator;
    }

    SignalRConfig config_;
    bool handshaken_ = false;
};

} // namespace

std::unique_ptr<LiveCodec> make_envelope_codec() {
    return std::make_unique<EnvelopeCodec>();
}

std::unique_ptr<LiveCodec> make_signalr_json_codec(SignalRConfig config) {
    return std::make_unique<SignalRJsonCodec>(std::move(config));
}

} // namespace tessera::appfw
