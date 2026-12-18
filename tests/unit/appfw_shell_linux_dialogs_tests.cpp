// SPDX-License-Identifier: MIT
//
// Linux file dialogs (issue #1247): the FileChooser portal wire call/response over the loopback
// bus, the URI decoder, and the Linux shell back end over an injected chooser (no real portal or
// dialog).

#include "portal_file_chooser.hpp"
#include "shell_linux.hpp"
#include "tessera/appfw/shell.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace dbus = tessera::dbus;
namespace runtime = tessera::runtime;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_shell_linux_dialogs: " << message << "\n";
        ++g_failures;
    }
}

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    return {text.begin(), text.end()};
}

bool contains(const std::vector<std::uint8_t>& haystack, const std::vector<std::uint8_t>& needle) {
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end()) !=
           haystack.end();
}

std::vector<std::uint8_t> reply(dbus::MessageType type, std::uint32_t reply_serial,
                                std::string_view sender, std::string_view signature = "",
                                const std::function<void(dbus::MessageWriter&)>& body = {}) {
    dbus::MessageHeader header;
    header.type = type;
    header.serial = 100 + reply_serial;
    header.reply_serial = reply_serial;
    header.sender = std::string(sender);
    header.signature = std::string(signature);
    if (type == dbus::MessageType::Error) {
        header.error_name = "org.freedesktop.DBus.Error.Failed";
    }
    dbus::MessageWriter writer;
    (void)writer.begin_message(header);
    if (body) {
        body(writer);
    }
    (void)writer.end_message();
    return {writer.bytes().begin(), writer.bytes().end()};
}

std::vector<std::uint8_t> response_signal(std::string_view sender, std::string_view path,
                                          std::uint32_t code, std::vector<std::string> uris) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::Signal;
    header.serial = 200;
    header.sender = std::string(sender);
    header.path = std::string(path);
    header.interface = "org.freedesktop.portal.Request";
    header.member = "Response";
    header.signature = "ua{sv}";
    dbus::MessageWriter writer;
    (void)writer.begin_message(header);
    writer.write_uint32(code);
    writer.begin_array('{');
    writer.begin_struct();
    writer.write_string("uris");
    writer.write_variant("as", [&uris](dbus::MessageWriter& inner) {
        inner.begin_array('s');
        for (const std::string& uri : uris) {
            inner.write_string(uri);
        }
        inner.end_array();
    });
    writer.end_struct();
    writer.end_array();
    (void)writer.end_message();
    return {writer.bytes().begin(), writer.bytes().end()};
}

void append(std::vector<std::uint8_t>& to, const std::vector<std::uint8_t>& from) {
    to.insert(to.end(), from.begin(), from.end());
}

std::vector<std::uint8_t> exchange_script(std::uint32_t response_code,
                                          std::vector<std::string> uris,
                                          std::string_view response_sender = ":1.9",
                                          bool error_call = false) {
    const std::string path = "/org/freedesktop/portal/desktop/request/1_9/tessera";
    std::vector<std::uint8_t> server = bytes_of("OK 0123456789abcdef\r\n");
    append(server, reply(dbus::MessageType::MethodReturn, 1, "org.freedesktop.DBus"));
    append(server, reply(dbus::MessageType::MethodReturn, 2, "org.freedesktop.DBus", "s",
                         [](dbus::MessageWriter& w) { w.write_string(":1.9"); }));
    append(server, reply(dbus::MessageType::MethodReturn, 3, "org.freedesktop.DBus"));
    if (error_call) {
        append(server, reply(dbus::MessageType::Error, 4, ":1.9"));
        return server;
    }
    append(server, reply(dbus::MessageType::MethodReturn, 4, ":1.9", "o",
                         [&path](dbus::MessageWriter& w) { w.write_object_path(path); }));
    append(server, response_signal(response_sender, path, response_code, std::move(uris)));
    return server;
}

struct PortalRun {
    bool ok = false;
    appfw::DialogResult result;
    std::vector<std::uint8_t> written;
};

PortalRun run_portal(const std::vector<std::uint8_t>& server, const appfw::DialogRequest& request,
                     int timeout_ms = 2000) {
    auto pair = dbus::LoopbackTransport::create();
    pair.first->feed(server);
    PortalRun run;
    run.ok = appfw::portal_choose_file(*pair.first, dbus::BusAddress{}, request, {}, timeout_ms,
                                       run.result);
    run.written = pair.first->take_written();
    return run;
}

appfw::DialogRequest open_request() {
    appfw::DialogRequest request;
    request.kind = appfw::DialogKind::Open;
    request.open.title = "Open notes";
    request.open.filters.push_back(appfw::DialogFilter{"JSON", {".json"}});
    request.open.default_directory = "/home/user";
    request.open.multiple = true;
    return request;
}

appfw::DialogRequest save_request() {
    appfw::DialogRequest request;
    request.kind = appfw::DialogKind::Save;
    request.save.title = "Export notes";
    request.save.suggested_name = "notes.json";
    request.save.filters.push_back(appfw::DialogFilter{"JSON", {".json"}});
    return request;
}

appfw::DialogRequest folder_request() {
    appfw::DialogRequest request;
    request.kind = appfw::DialogKind::Folder;
    request.folder.title = "Pick folder";
    request.folder.default_directory = "/home/user";
    return request;
}

void test_call_bytes() {
    const auto open = appfw::build_portal_file_chooser_call(4, open_request(), "tessera1");
    expect(!open.empty(), "open call frames");
    expect(contains(open, bytes_of("org.freedesktop.portal.FileChooser")), "interface");
    expect(contains(open, bytes_of("OpenFile")), "OpenFile member");
    expect(contains(open, bytes_of("Open notes")), "title");
    expect(contains(open, bytes_of("multiple")), "multi-select option");
    expect(contains(open, bytes_of("filters")), "filters option");
    expect(contains(open, bytes_of("JSON")), "filter label");
    expect(contains(open, bytes_of("*.json")), "filter pattern");
    expect(contains(open, bytes_of("current_folder")), "default directory option");
    expect(contains(open, bytes_of("handle_token")), "request token option");
    expect(!contains(open, bytes_of("directory")), "an open dialog is not a folder pick");

    const auto save = appfw::build_portal_file_chooser_call(4, save_request(), "tessera2");
    expect(contains(save, bytes_of("SaveFile")), "SaveFile member");
    expect(contains(save, bytes_of("current_name")), "suggested name option");
    expect(contains(save, bytes_of("notes.json")), "suggested file name");

    const auto folder = appfw::build_portal_file_chooser_call(4, folder_request(), "tessera3");
    expect(contains(folder, bytes_of("OpenFile")), "a folder pick uses OpenFile");
    expect(contains(folder, bytes_of("directory")), "directory=true option");
    expect(contains(folder, bytes_of("/home/user")), "folder default directory");

    // An extension without a leading dot is still a valid pattern; an empty filter is "*".
    appfw::DialogRequest odd;
    odd.kind = appfw::DialogKind::Open;
    odd.open.title = "Odd";
    odd.open.filters.push_back(appfw::DialogFilter{"Text", {"txt"}});
    odd.open.filters.push_back(appfw::DialogFilter{"Any", {}});
    const auto odd_call = appfw::build_portal_file_chooser_call(4, odd, "token");
    expect(contains(odd_call, bytes_of("*.txt")), "extension gets a dot");
    expect(contains(odd_call, bytes_of("Any")), "empty filter label kept");
}

void test_uri_decode() {
    expect(appfw::decode_portal_file_uri("file:///tmp/a.json") == "/tmp/a.json", "absolute path");
    expect(appfw::decode_portal_file_uri("file://localhost/tmp/a%20b.json") == "/tmp/a b.json",
           "localhost authority and percent decoding");
    expect(appfw::decode_portal_file_uri("file:///tmp/%C3%A9.json") == "/tmp/\xC3\xA9.json",
           "UTF-8 bytes survive");
    expect(appfw::decode_portal_file_uri("https://example.com/x").empty(), "non-file scheme");
    expect(appfw::decode_portal_file_uri("file://remote/tmp/x").empty(), "remote authority");
    expect(appfw::decode_portal_file_uri("file:///tmp/%00x").empty(), "encoded NUL refused");
    expect(appfw::decode_portal_file_uri("file:///tmp/%GG").empty(), "bad escape refused");
    expect(appfw::decode_portal_file_uri("file://tmp").empty(), "no path");
    expect(appfw::decode_portal_file_uri("").empty(), "empty");
}

void test_exchange() {
    const PortalRun good =
        run_portal(exchange_script(0, {"file:///home/user/a.json"}), open_request());
    expect(good.ok, "a response from the portal success");
    expect(!good.result.cancelled && good.result.paths.size() == 1 &&
               good.result.paths[0] == "/home/user/a.json",
           "the selected path is decoded");
    expect(contains(good.written, bytes_of("FileChooser")), "the FileChooser call was sent");
    expect(contains(good.written, bytes_of("AddMatch")), "the response match rule was installed");
    expect(contains(good.written, bytes_of("GetNameOwner")), "the owner was resolved first");

    const PortalRun cancel = run_portal(exchange_script(1, {}), open_request());
    expect(cancel.ok && cancel.result.cancelled && cancel.result.paths.empty(),
           "response code 1 is a cancel");

    const PortalRun failed = run_portal(exchange_script(0, {}, ":1.9", true), open_request());
    expect(!failed.ok, "a portal Error reply is failure");

    const PortalRun forged =
        run_portal(exchange_script(0, {"file:///etc/passwd"}, ":1.66"), open_request(), 60);
    expect(!forged.ok, "a Response from another sender is ignored to the deadline");

    runtime::CancellationSource source;
    source.cancel();
    auto pair = dbus::LoopbackTransport::create();
    appfw::DialogResult result;
    expect(!appfw::portal_choose_file(*pair.first, dbus::BusAddress{}, open_request(),
                                      source.token(), 2000, result),
           "an already-cancelled picker does not connect");
}

struct Rig {
    runtime::ManualIoExecutor executor{4};
    runtime::CompletionQueue completions{16};
    std::vector<appfw::DialogRequest> seen;
    appfw::DialogResult scripted;
    std::unique_ptr<appfw::ShellBackend> backend;

    Rig() {
        scripted.paths = {"/home/user/out.json"};
        backend = appfw::create_linux_shell_backend(
            executor, completions, {},
            [this](const appfw::DialogRequest& request, runtime::CancellationToken) {
                seen.push_back(request);
                return scripted;
            });
    }

    void pump() {
        executor.run(8);
        executor.run_completions(8);
        completions.run(16);
    }
};

void test_linux_backend_dialogs() {
    Rig rig;
    const auto capabilities = rig.backend->capabilities().capabilities;
    expect(capabilities.supports(appfw::ShellCapability::FileOpen) &&
               capabilities.supports(appfw::ShellCapability::FileSave) &&
               capabilities.supports(appfw::ShellCapability::FolderPick),
           "the Linux back end claims the dialog capabilities");
    expect(!capabilities.supports(appfw::ShellCapability::ClipboardText),
           "clipboard stays unsupported");

    appfw::DialogResult result;
    int calls = 0;
    appfw::DialogRequest request = save_request();
    expect(rig.backend->start_dialog(request, {},
                                     [&](appfw::DialogResult value) {
                                         ++calls;
                                         result = std::move(value);
                                     }),
           "the dialog is accepted");
    expect(calls == 0 && rig.seen.empty(), "the chooser does not run inline");
    rig.pump();
    expect(calls == 1 && result.paths.size() == 1 && result.paths[0] == "/home/user/out.json",
           "the chooser's result arrives through the queue");
    expect(rig.seen.size() == 1 && rig.seen[0].kind == appfw::DialogKind::Save &&
               rig.seen[0].save.title == "Export notes",
           "the request reached the chooser unchanged");

    // Cancelled before the work body runs: the chooser never runs and nothing completes.
    runtime::CancellationSource source;
    calls = 0;
    expect(rig.backend->start_dialog(open_request(), source.token(),
                                     [&](appfw::DialogResult) { ++calls; }),
           "the dialog is accepted before it is cancelled");
    source.cancel();
    rig.pump();
    expect(calls == 0 && rig.seen.size() == 1, "a cancelled picker never calls the chooser");
}

void test_through_shell_service() {
    Rig rig;
    // The backend's chooser returns one path; the module issues a validated capability handle.
    appfw::ShellService service(appfw::ShellConfig{}, *rig.backend, rig.completions);
    std::vector<appfw::FileHandle> handles;
    const auto submitted = service.submit_save_dialog(
        save_request().save,
        [&](std::expected<std::vector<appfw::FileHandle>, appfw::ShellError> value) {
            if (value.has_value()) {
                handles = std::move(*value);
            }
        });
    expect(submitted.has_value(), "the save dialog is submitted");
    rig.pump();
    expect(handles.size() == 1 && handles[0].path == "/home/user/out.json" &&
               service.validate(handles[0]),
           "the chosen path comes back as a validated handle");
}

void test_shell_service_cancel() {
    Rig rig;
    appfw::ShellService service(appfw::ShellConfig{}, *rig.backend, rig.completions);
    bool done = false;
    std::size_t calls = 0;
    const auto submitted = service.submit_save_dialog(
        save_request().save,
        [&](std::expected<std::vector<appfw::FileHandle>, appfw::ShellError> value) {
            ++calls;
            done = value.has_value() && value->empty();
        });
    expect(submitted.has_value(), "the save dialog is submitted");
    expect(service.cancel_dialog(), "the in-flight dialog is cancelled");
    rig.pump();
    expect(done && calls == 1, "cancellation resolves the dialog callback once, empty");
    expect(service.in_flight() == 0 && rig.seen.empty(),
           "the cancelled picker never reaches the chooser and is not left in flight");
}

} // namespace

int main() {
    test_call_bytes();
    test_uri_decode();
    test_exchange();
    test_linux_backend_dialogs();
    test_through_shell_service();
    test_shell_service_cancel();
    if (g_failures != 0) {
        tessera::testing::err() << "appfw_shell_linux_dialogs: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_shell_linux_dialogs: ok\n";
    return 0;
}
