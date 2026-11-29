// SPDX-License-Identifier: MIT

#include "catalog_keys.hpp"
#include "scene_messages.hpp"
#include "tessera/harness/json_parse.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

// The evaluator's value as the formatter's argument. A string is borrowed from `args`, which
// outlives the format call. Booleans, lists and records have no MessageFormat reading, so they are
// passed as their absence: the formatter reports a missing argument and the id is shown.
std::optional<appfw::MessageValue> to_value(const eval::Value& value) {
    if (const std::string* text = value.as_string()) {
        return appfw::MessageValue{std::string_view(*text)};
    }
    if (const std::int32_t* number = value.as_int()) {
        return appfw::MessageValue{static_cast<std::int64_t>(*number)};
    }
    if (const double* number = value.as_float()) {
        return appfw::MessageValue{*number};
    }
    return std::nullopt;
}

std::optional<std::string> resolve(void* context, const std::string& id,
                                   const std::vector<eval::MessageArg>& args) {
    return static_cast<const PreviewMessages*>(context)->format(id, args);
}

} // namespace

std::expected<std::shared_ptr<const PreviewMessages>, std::string>
PreviewMessages::create(std::string_view catalog_json, std::string_view locale,
                        std::shared_ptr<const PreviewMessages> fallback) {
    const auto parsed = harness::parse_json(catalog_json);
    if (!parsed) {
        return std::unexpected("not valid JSON (offset " + std::to_string(parsed.error().offset) +
                               ")");
    }
    const harness::JsonValue::Object* members = parsed->as_object();
    if (members == nullptr) {
        return std::unexpected("a catalog is one JSON object of message id -> pattern");
    }
    std::shared_ptr<PreviewMessages> out(new PreviewMessages());
    out->fallback_ = std::move(fallback);
    out->locale_ = std::string(locale.empty() ? std::string_view("en") : locale);
    for (const auto& member : *members) {
        const std::optional<std::string_view> pattern = member.second.as_string();
        if (!pattern) {
            return std::unexpected("message `" + member.first + "` is not a string pattern");
        }
        auto message = appfw::ParsedMessage::parse(*pattern);
        if (!message) {
            out->rejected_.insert(member.first);
            continue;
        }
        out->messages_.emplace(member.first, std::move(*message));
    }
    return out;
}

std::optional<std::string>
PreviewMessages::format(const std::string& id, const std::vector<eval::MessageArg>& args) const {
    const auto found = messages_.find(id);
    if (found == messages_.end()) {
        return fallback_ != nullptr ? fallback_->format(id, args) : std::nullopt;
    }
    std::vector<appfw::MessageArgument> arguments;
    arguments.reserve(args.size());
    for (const eval::MessageArg& arg : args) {
        if (const std::optional<appfw::MessageValue> value = to_value(arg.value)) {
            arguments.push_back(appfw::MessageArgument{arg.name, *value});
        }
    }
    auto text = found->second.format(locale_, arguments);
    if (!text) {
        return std::nullopt;
    }
    return std::move(*text);
}

void PreviewMessages::install(eval::Evaluator& evaluator) const noexcept {
    evaluator.set_message_resolver(&resolve, const_cast<PreviewMessages*>(this));
}

std::expected<std::set<std::string>, std::string>
preview_catalog_keys(std::string_view catalog_json) {
    return internal::parse_catalog_keys(catalog_json);
}

} // namespace tessera::compiler::codegen::cli
