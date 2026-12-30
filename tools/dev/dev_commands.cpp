// SPDX-License-Identifier: MIT

#include "dev_commands.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_write.hpp"
#include "tessera/ui/automation/snapshot_json.hpp"
#include "tessera/ui/input.hpp"

#include <expected>
#include <fstream>

namespace tessera::dev {
namespace {

namespace harness = tessera::harness;
using Json = harness::JsonValue;
using Code = harness::ProtocolErrorCode;
using Result = std::expected<Json, harness::ProtocolError>;

Result refuse(Code code, std::string message) {
    return std::unexpected(harness::ProtocolError{code, std::move(message), {}, std::nullopt});
}

Result done(std::string failure) {
    return failure.empty() ? Result(Json::object()) : refuse(Code::InvalidArgument, failure);
}

std::optional<std::string> text_argument(const Json& args, std::string_view name) {
    const Json* node = args.find(name);
    const auto text = node != nullptr ? node->as_string() : std::nullopt;
    return text ? std::optional<std::string>(*text) : std::nullopt;
}

std::optional<double> number_argument(const Json& args, std::string_view name) {
    const Json* node = args.find(name);
    return node != nullptr ? node->as_number() : std::nullopt;
}

// A uiId, a decimal string on the wire.
std::optional<std::uint64_t> id_argument(const Json& args) {
    const auto text = text_argument(args, "uiId");
    std::uint64_t id = 0;
    if (!text || !harness::parse_decimal_id(*text, id)) {
        return std::nullopt;
    }
    return id;
}

Json strings(const std::vector<std::string>& values) {
    Json::Array out;
    for (const std::string& value : values) {
        out.push_back(Json::string(value));
    }
    return Json::array(std::move(out));
}

Json diagnostics_json(DevSession& session) {
    Json::Array out;
    for (const DevDiagnostic& entry : session.diagnostics()) {
        out.push_back(Json::object({{"severity", Json::string(entry.severity)},
                                    {"code", Json::string(entry.code)},
                                    {"message", Json::string(entry.message)}}));
    }
    return Json::array(std::move(out));
}

Json status(DevSession& session) {
    DevRouter& router = session.host().router();
    Json::Object out;
    out.emplace_back("running", Json::boolean(session.running()));
    out.emplace_back("route", Json::string(router.history().back()));
    out.emplace_back("routes", strings(router.patterns()));
    if (session.running()) {
        out.emplace_back("droppedCells", strings(session.canvas().preview()->dropped_cells()));
    }
    out.emplace_back("diagnostics", diagnostics_json(session));
    return Json::object(std::move(out));
}

Result click(DevSession& session, const Json& args) {
    if (const auto id = id_argument(args)) {
        return done(session.click(*id));
    }
    if (const auto text = text_argument(args, "text")) {
        return done(session.click_text(*text));
    }
    const auto x = number_argument(args, "x");
    const auto y = number_argument(args, "y");
    if (x && y) {
        return done(session.click_at(static_cast<float>(*x), static_cast<float>(*y)));
    }
    return refuse(Code::InvalidArgument, "click takes `uiId`, `text` or `x` and `y`");
}

std::uint32_t modifiers_of(const Json& args) {
    std::uint32_t mask = 0;
    const Json* list = args.find("modifiers");
    const Json::Array* items = list != nullptr ? list->as_array() : nullptr;
    if (items == nullptr) {
        return mask;
    }
    for (const Json& item : *items) {
        const auto name = item.as_string();
        if (name == "shift") {
            mask |= static_cast<std::uint32_t>(tessera::ui::Modifier::Shift);
        } else if (name == "ctrl") {
            mask |= static_cast<std::uint32_t>(tessera::ui::Modifier::Control);
        } else if (name == "alt") {
            mask |= static_cast<std::uint32_t>(tessera::ui::Modifier::Alt);
        } else if (name == "meta") {
            mask |= static_cast<std::uint32_t>(tessera::ui::Modifier::Meta);
        }
    }
    return mask;
}

Result snapshot(DevSession& session) {
    const auto tree = session.snapshot();
    if (!tree) {
        return refuse(Code::Internal, tree.error());
    }
    auto document = harness::parse_json(tessera::ui::automation::snapshot_to_json(*tree));
    if (!document) {
        return refuse(Code::Internal, "the snapshot is not readable");
    }
    return Json::object({{"snapshot", std::move(*document)}});
}

Result state(DevSession& session, std::string_view command, const Json& args) {
    if (command == "state.list") {
        return Json::object(
            {{"state", session.state_document()},
             {"saved", strings(session.saved_states())},
             {"directory", Json::string(session.options().state_dir.generic_string())},
             {"persisting", Json::boolean(session.host().storage().persistent())}});
    }
    if (command == "state.clear") {
        session.clear_state();
        return status(session);
    }
    const auto name = text_argument(args, "name");
    if (!name) {
        return refuse(Code::InvalidArgument, "`name` is required");
    }
    if (command == "state.save") {
        return done(session.save_state(*name));
    }
    if (command == "state.delete") {
        return done(session.delete_state(*name));
    }
    if (command == "state.load") {
        if (const std::string failure = session.load_state(*name); !failure.empty()) {
            return refuse(Code::InvalidArgument, failure);
        }
        return status(session);
    }
    return refuse(Code::UnknownCommand, "unknown command");
}

Result mocks(DevSession& session, std::string_view command, const Json& args) {
    if (command == "mocks.list") {
        return Json::object(
            {{"mocks", session.host().mocks().list()}, {"diagnostics", diagnostics_json(session)}});
    }
    if (command == "mocks.reset") {
        session.reset_mocks();
        return status(session);
    }
    if (command != "mocks.trace") {
        return refuse(Code::UnknownCommand, "unknown command");
    }
    Json trace = session.host().mocks().trace();
    if (const auto path = text_argument(args, "path")) {
        const auto text = harness::to_json(trace);
        std::ofstream out(*path, std::ios::binary | std::ios::trunc);
        if (!text || !(out << *text)) {
            return refuse(Code::InvalidArgument, "cannot write `" + *path + "`");
        }
        return Json::object({{"path", Json::string(*path)}});
    }
    return Json::object({{"trace", std::move(trace)}});
}

Result run(DevSession& session, std::string_view command, const Json& args) {
    if (command == "status" || command == "diagnostics") {
        return status(session);
    }
    if (command == "snapshot" || command == "tree") {
        return snapshot(session);
    }
    if (command == "click") {
        return click(session, args);
    }
    if (command == "type" || command == "setValue") {
        if (const auto id = id_argument(args)) {
            if (const std::string failure = session.click(*id); !failure.empty()) {
                return refuse(Code::UiIdNotFound, failure);
            }
        }
        const auto value = text_argument(args, command == "type" ? "text" : "value");
        if (!value) {
            return refuse(Code::InvalidArgument, "`type` takes `text`, `setValue` `value`");
        }
        if (command == "setValue") {
            const auto control = static_cast<std::uint32_t>(tessera::ui::Modifier::Control);
            if (const std::string failure = session.key("a", control); !failure.empty()) {
                return refuse(Code::Internal, failure);
            }
        }
        return done(session.type(*value));
    }
    if (command == "key") {
        const auto name = text_argument(args, "key");
        return name ? done(session.key(*name, modifiers_of(args)))
                    : refuse(Code::InvalidArgument, "`key` is required");
    }
    if (command == "navigate") {
        const auto path = text_argument(args, "path");
        if (!path || !path->starts_with('/')) {
            return refuse(Code::InvalidArgument, "`path` must start with '/'");
        }
        if (const std::string failure = session.navigate(*path); !failure.empty()) {
            return refuse(Code::InvalidArgument, failure);
        }
        return status(session);
    }
    if (command == "back") {
        return done(session.back());
    }
    if (command == "advance") {
        const auto ms = number_argument(args, "ms");
        return ms && *ms >= 0.0 ? done(session.advance(static_cast<std::uint64_t>(*ms)))
                                : refuse(Code::InvalidArgument, "`ms` is required");
    }
    if (command == "screenshot") {
        const auto path = text_argument(args, "path");
        if (!path) {
            return refuse(Code::InvalidArgument, "`path` is required");
        }
        const std::string failure = session.screenshot(*path);
        if (!failure.empty()) {
            return refuse(Code::Internal, failure);
        }
        return Json::object({{"path", Json::string(*path)}});
    }
    if (command == "scroll") {
        const auto dx = number_argument(args, "dx");
        const auto dy = number_argument(args, "dy");
        if (!dx && !dy) {
            return refuse(Code::InvalidArgument, "`dx` or `dy` is required");
        }
        const double x = number_argument(args, "x").value_or(double{session.width()} / 2.0);
        const double y = number_argument(args, "y").value_or(double{session.height()} / 2.0);
        return done(session.scroll(static_cast<float>(x), static_cast<float>(y),
                                   static_cast<float>(dx.value_or(0.0)),
                                   static_cast<float>(dy.value_or(0.0))));
    }
    if (command == "viewport") {
        const auto width = number_argument(args, "width");
        const auto height = number_argument(args, "height");
        if (!width || !height) {
            return refuse(Code::InvalidArgument, "`width` and `height` are required");
        }
        const double scale =
            number_argument(args, "scale").value_or(double{session.options().scale});
        return done(session.resize(static_cast<float>(*width), static_cast<float>(*height),
                                   static_cast<float>(scale)));
    }
    if (command == "theme") {
        const auto scheme = text_argument(args, "scheme");
        const auto theme = text_argument(args, "theme");
        if ((!scheme && !theme) || (scheme && *scheme != "light" && *scheme != "dark")) {
            return refuse(Code::InvalidArgument,
                          "`theme` takes `scheme` (light or dark) or `theme` (an id)");
        }
        session.set_appearance(scheme ? std::optional<bool>(*scheme == "dark") : std::nullopt,
                               theme);
        return status(session);
    }
    if (command == "reload") {
        session.reload();
        return status(session);
    }
    if (command.starts_with("mocks.")) {
        return mocks(session, command, args);
    }
    if (command.starts_with("state.")) {
        return state(session, command, args);
    }
    if (command == "close") {
        return Json::object();
    }
    return refuse(Code::UnknownCommand, "unknown command `" + std::string(command) + "`");
}

// The commands whose result can be large, so it can go to a file instead of the line.
bool writes_to_path(std::string_view command) {
    return command == "snapshot" || command == "tree" || command == "status" ||
           command == "diagnostics" || command == "state.list" || command == "mocks.list";
}

Result to_file(const Json& result, const std::string& path) {
    const auto text = harness::to_json(result);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!text || !(out << *text) || !out.flush()) {
        return refuse(Code::InvalidArgument, "cannot write `" + path + "`");
    }
    return Json::object({{"path", Json::string(path)}});
}

std::string encode(const harness::Response& response) {
    auto line = harness::encode_response(response);
    if (line) {
        return std::move(*line);
    }
    return R"({"protocolVersion":1,"id":"0","ok":false,)"
           R"("error":{"code":"internal","message":"the reply could not be encoded"}})";
}

} // namespace

DevReply handle_request(DevSession& session, std::string_view line, std::size_t line_cap) {
    const auto request = harness::decode_request(line);
    if (!request) {
        return {encode(harness::make_error_response(0, request.error())), false};
    }
    Result result = run(session, request->command, request->arguments);
    if (result && writes_to_path(request->command)) {
        if (const auto path = text_argument(request->arguments, "path")) {
            result = to_file(*result, *path);
        }
    }
    if (!result) {
        return {encode(harness::make_error_response(request->id, std::move(result.error()))),
                false};
    }
    harness::Response response;
    response.id = request->id;
    response.result = std::move(*result);
    std::string reply = encode(response);
    if (reply.size() > line_cap) {
        reply = encode(harness::make_error_response(
            request->id,
            {Code::Internal,
             "the reply is " + std::to_string(reply.size()) + " bytes, over the " +
                 std::to_string(line_cap) +
                 " byte line limit; the command ran. Ask `snapshot`, `status` or `state.list` "
                 "with `path` to write the result to a file",
             "lineCap", std::nullopt}));
    }
    return {std::move(reply), request->command == "close"};
}

bool reloads(std::string_view line) {
    const auto request = harness::decode_request(line);
    if (!request) {
        return false;
    }
    const std::string_view command = request->command;
    return command == "reload" || command == "theme" || command == "state.load" ||
           command == "state.clear";
}

std::string failed_reply(std::string_view line, std::string_view message) {
    const auto request = harness::decode_request(line);
    return encode(harness::make_error_response(
        request ? request->id : 0, refuse(Code::Internal, std::string(message)).error()));
}

std::string reload_event(DevSession& session, std::string_view name, bool ok,
                         std::size_t line_cap) {
    const Json body = status(session);
    const Json::Object head{{"event", Json::string(std::string(name))}, {"ok", Json::boolean(ok)}};
    const auto line = [&head](const Json::Object& rest) {
        Json::Object members = head;
        members.insert(members.end(), rest.begin(), rest.end());
        return harness::to_json(Json::object(std::move(members))).value_or("{\"event\":\"error\"}");
    };
    std::string out = line(*body.as_object());
    if (out.size() > line_cap) {
        const Json note = Json::object(
            {{"severity", Json::string("warning")},
             {"code", Json::string("TESSERA_DEV_LINE_CAP")},
             {"message", Json::string("the event did not fit a line; ask `status` with `path`")}});
        out = line({{"diagnostics", Json::array({note})}});
    }
    return out;
}

} // namespace tessera::dev
