// SPDX-License-Identifier: MIT

// The reload of a live dev session (tools/dev/dev_reloader.hpp): the build runs as a task the test
// runs by hand, so the old tree can be driven while it is out. Also one run on the owned worker.

#include "dev_reloader.hpp"
#include "tessera/testing/err_stream.hpp"

#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <thread>

namespace {

namespace dev = tessera::dev;
namespace fs = std::filesystem;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dev_reload: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

constexpr std::string_view kApp = R"tsx(export function App(): Node {
  const [count, setCount] = useState<int>(0);
  return (<View>
    <Text>count {count}</Text>
    <Button label="inc" onClick={() => setCount(count + 1)} />
  </View>);
}
)tsx";

std::string app_with(std::string_view from, std::string_view to) {
    std::string text(kApp);
    text.replace(text.find(from), from.size(), to);
    return text;
}

// The worker, run when the test says.
struct Tasks {
    std::deque<std::function<void()>> queued;
    dev::DevReloader::Post post() {
        return [this](std::function<void()> task) {
            queued.push_back(std::move(task));
            return true;
        };
    }
    void run() {
        while (!queued.empty()) {
            auto task = std::move(queued.front());
            queued.pop_front();
            task();
        }
    }
};

bool shows(const dev::DevSession& session, std::string_view text) {
    const auto tree = session.snapshot();
    if (!tree) {
        return false;
    }
    for (const auto& node : tree->nodes) {
        if (node.text == text) {
            return true;
        }
    }
    return false;
}

std::unique_ptr<dev::DevSession> open(const fs::path& root) {
    fs::remove_all(root);
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.reload"}})");
    write_file(root / "ui/App.tsx", kApp);
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    auto opened = dev::DevSession::open(std::move(options));
    expect(opened.has_value() && (*opened)->running(), "the project opens and builds");
    return opened ? std::move(*opened) : nullptr;
}

void test_file_change(const fs::path& root) {
    const auto session = open(root);
    if (session == nullptr) {
        return;
    }
    Tasks tasks;
    dev::DevReloader reloader(*session, tasks.post());

    reloader.check_files();
    expect(reloader.building() && !reloader.poll(), "a check is out until it runs");
    tasks.run();
    expect(!reloader.poll() && !reloader.building(), "unchanged files apply nothing");

    write_file(root / "ui/App.tsx", app_with("count {count}", "total {count}"));
    reloader.check_files();
    reloader.check_files();
    expect(tasks.queued.size() == 1, "one build is out at a time");
    // The old tree takes input while the build is out, and its state is what the new one gets.
    expect(!reloader.poll(), "nothing swaps before the build is done");
    expect(session->click_text("inc").empty() && shows(*session, "count 1"),
           "the old tree stays interactive");
    tasks.run();
    expect(shows(*session, "count 1"), "a finished build waits for poll()");
    expect(reloader.poll() == true && shows(*session, "total 1"),
           "the swap keeps the state made during the build");

    write_file(root / "ui/App.tsx", app_with("</View>);", "</Vie>);"));
    reloader.check_files();
    tasks.run();
    expect(reloader.poll() == false && shows(*session, "total 1"),
           "a file that does not compile keeps the old tree");
    bool named = false;
    for (const dev::DevDiagnostic& entry : session->diagnostics()) {
        named = named || entry.message.find("ui/App.tsx:") != std::string::npos;
    }
    expect(named, "the compiler's diagnostic names the file and line");
    reloader.check_files();
    tasks.run();
    expect(!reloader.poll(), "the broken file is not built again until it changes");
}

void test_commands(const fs::path& root) {
    const auto session = open(root);
    if (session == nullptr) {
        return;
    }
    Tasks tasks;
    dev::DevReloader reloader(*session, tasks.post());
    const auto send = [&](std::string_view command) {
        return reloader.submit(R"({"protocolVersion":1,"id":"7",)" + std::string(command) + "}");
    };
    const auto ok = [](const std::optional<dev::DevReply>& reply) {
        return reply && reply->line.find(R"("ok":true)") != std::string::npos;
    };
    expect(ok(send(R"("cmd":"status")")) && tasks.queued.empty(), "status answers at once");
    expect(session->click_text("inc").empty() && ok(send(R"("cmd":"state.save","name":"one")")),
           "a state saves");

    write_file(root / "ui/App.tsx", app_with("count {count}", "total {count}"));
    reloader.check_files();
    expect(!send(R"("cmd":"reload")") && reloader.holding(), "reload is held for its build");
    expect(!reloader.finish() && !reloader.poll(), "and not answered before it");
    expect(tasks.queued.size() == 2, "the command supersedes the file check");
    tasks.run();
    expect(!reloader.poll(), "a held command owns the build");
    expect(ok(reloader.finish()) && shows(*session, "total 1"), "reload answers once applied");

    expect(!send(R"("cmd":"theme","scheme":"dark")"), "theme is held");
    expect(session->click_text("inc").empty() && shows(*session, "total 2"), "input still works");
    tasks.run();
    expect(ok(reloader.finish()) && shows(*session, "total 2"), "theme keeps the state");

    expect(!send(R"("cmd":"state.load","name":"one")"), "state.load is held");
    tasks.run();
    expect(ok(reloader.finish()) && shows(*session, "total 1"), "the saved state loads");

    expect(!send(R"("cmd":"state.clear")"), "state.clear is held");
    tasks.run();
    expect(ok(reloader.finish()) && shows(*session, "total 0"), "the state clears");

    // A refused command leaves no build behind for a later synchronous reload.
    expect(!send(R"("cmd":"state.load","name":"nothing")"), "held");
    tasks.run();
    write_file(root / "ui/App.tsx", kApp);
    expect(!ok(reloader.finish()), "an unknown state is refused");
    expect(session->reload() && shows(*session, "count 0"), "reload() reads the files again");
}

void test_cancel(const fs::path& root) {
    const auto session = open(root);
    if (session == nullptr) {
        return;
    }
    tessera::runtime::CancellationSource cancel;
    cancel.cancel();
    const dev::ReloadBuild build = dev::build_reload(session->reload_request(), cancel.token());
    expect(build.skipped && !build.loaded, "a cancelled build reads no project");
    Tasks tasks;
    {
        dev::DevReloader reloader(*session, tasks.post());
        reloader.check_files();
    }
    tasks.run(); // the task owns what it needs, so running it late is harmless
}

void test_worker(const fs::path& root) {
    const auto session = open(root);
    if (session == nullptr) {
        return;
    }
    write_file(root / "ui/App.tsx", app_with("count {count}", "total {count}"));
    {
        dev::DevReloader reloader(*session);
        reloader.check_files();
        std::optional<bool> applied;
        while (!applied && reloader.building()) {
            applied = reloader.poll();
            std::this_thread::yield();
        }
        expect(applied == true && shows(*session, "total 0"), "the owned worker builds");
    }
    // Destroyed with a build out: it is cancelled and joined.
    dev::DevReloader reloader(*session);
    (void)reloader.submit(R"({"protocolVersion":1,"id":"1","cmd":"reload"})");
}

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "tessera_dev_reload_tests";
    test_file_change(root / "files");
    test_commands(root / "commands");
    test_cancel(root / "cancel");
    test_worker(root / "worker");
    std::error_code error;
    fs::remove_all(root, error);
    return failures == 0 ? 0 : 1;
}
