// SPDX-License-Identifier: MIT

// The dev session (tools/dev) over a project folder on the null backend: services degrade, the
// router navigates, `useStorage` persists in the runtime's entry format, saved states resume, and
// a reload keeps state, keeps the last tree on a compile error and reports dropped cells.

#include "dev_commands.hpp"
#include "dev_session.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

namespace dev = tessera::dev;
namespace fs = std::filesystem;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dev_session: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

constexpr std::string_view kApp = R"tsx(import { useStorage } from "tessera";
import { Routes, Route, Link, useNavigate, useParams } from "react-router-dom";
function Home(): Node {
  const [count, setCount] = useState<int>(0);
  const [name, setName] = useStorage("profile.name", "anon");
  const navigate = useNavigate();
  return (<View>
    <Text>count {count}</Text>
    <Button label="inc" onClick={() => setCount(count + 1)} />
    <Text>hello {name}</Text>
    <Button label="rename" onClick={() => setName("zed")} />
    <Button label="open" onClick={() => navigate("/item/7")} />
    <Link to="/item/5">more</Link>
  </View>);
}
function Item(): Node {
  const { id } = useParams();
  return (<View><Text>item {id}</Text></View>);
}
export function App(): Node {
  return (<View><Routes><Route path="/" element={<Home />} />
    <Route path="/item/:id" element={<Item />} /></Routes></View>);
}
)tsx";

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

std::string replaced(std::string_view from, std::string_view to) {
    std::string text(kApp);
    text.replace(text.find(from), from.size(), to);
    return text;
}

dev::DevOptions options_for(const fs::path& root) {
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    options.persist = true;
    return options;
}

void test_session(const fs::path& root) {
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.demo"}})");
    write_file(root / "ui/App.tsx", kApp);
    auto opened = dev::DevSession::open(options_for(root));
    expect(opened.has_value(), "the session opens: " + (opened ? std::string() : opened.error()));
    if (!opened) {
        return;
    }
    dev::DevSession& session = **opened;
    expect(session.running(), "the project builds");
    expect(session.save_state("start").empty(), "the start state saves");
    expect(session.click_text("inc").empty(), "inc is clickable");
    expect(session.click_text("rename").empty(), "rename is clickable");
    expect(shows(session, "count 1") && shows(session, "hello zed"), "the handlers ran");
    expect(fs::exists(root / ".tessera/dev-state/storage/state.profile%2Ename"),
           "useStorage writes the runtime's entry name");
    expect(session.save_state("one").empty(), "the state saves");

    expect(session.click_text("more").empty() && shows(session, "item 5"), "a Link navigates");
    expect(session.back().empty(), "back from the link");
    expect(session.click_text("open").empty(), "open is clickable");
    expect(shows(session, "item 7"), "navigate() shows the route with its param");
    expect(session.back().empty() && shows(session, "count 1"), "back returns with the state");
    expect(session.navigate("/item/9").empty() && shows(session, "item 9"),
           "the navigate command moves the router");
    expect(session.back().empty(), "back again");

    write_file(root / "ui/App.tsx", replaced("count {count}", "total {count}"));
    expect(session.changed_on_disk(), "the edit is seen");
    expect(session.reload() && shows(session, "total 1"), "a reload keeps the instance state");

    write_file(root / "ui/App.tsx",
               replaced("</View>);\n}\nfunction Item", "</Vie>);\n}\nfunction Item"));
    expect(!session.reload(), "a broken file does not apply");
    expect(shows(session, "total 1"), "the last good tree stays");
    expect(!session.diagnostics().empty() && session.diagnostics().front().severity == "error",
           "the compile error is reported");

    write_file(root / "ui/App.tsx", replaced("useState<int>(0)", "useState<string>(\"x\")"));
    expect(session.reload() && shows(session, "count x"), "a retyped cell starts over");
    expect(!session.canvas().preview()->dropped_cells().empty(), "and is reported");

    write_file(root / "ui/App.tsx", kApp);
    expect(session.reload(), "the original applies");
    expect(session.clear_state() && shows(session, "count 0") && shows(session, "hello anon"),
           "clear forgets cells and storage");
    expect(session.load_state("one").empty(), "the saved state loads");
    expect(shows(session, "count 1") && shows(session, "hello zed"), "and resumes the screen");
    expect(session.load_state("start").empty() && shows(session, "count 0") &&
               shows(session, "hello anon"),
           "a saved state replaces the stored entries too");

    const dev::DevReply reply =
        dev::handle_request(session, R"({"id":"5","cmd":"navigate","path":"/item/3"})");
    expect(reply.line.find("\"ok\":true") != std::string::npos && shows(session, "item 3"),
           "the protocol navigates");
    expect(dev::handle_request(session, R"({"id":"6","cmd":"nope"})").line.find("unknownCommand") !=
               std::string::npos,
           "an unknown command is refused");
}

void test_services_degrade(const fs::path& root) {
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.svc"}})");
    write_file(root / "ui/services.json",
               R"({"version":1,"services":[{"id":"demo.shop","name":"ShopService",)"
               R"("cpp":{"type":"demo::ShopService","header":"shop.hpp"},)"
               R"("methods":[{"name":"buy","params":[],"returns":"void"}],)"
               R"("observables":[{"name":"info","type":"Info"}]}]})");
    write_file(root / "ui/App.tsx",
               "import { useService, useObservable } from \"tessera\";\n"
               "type Info = { title: string; count: int; };\n"
               "export function App(): Node {\n"
               "  const shop = useService<ShopService>();\n"
               "  const info = useObservable(shop.info);\n"
               "  return (<View><Text>n {info.count}</Text>\n"
               "    <Button label=\"buy\" onClick={() => shop.buy()} /></View>);\n"
               "}\n");
    auto opened = dev::DevSession::open(options_for(root));
    expect(opened.has_value() && (*opened)->running(), "a screen with a C++ service still builds");
    if (!opened || !(*opened)->running()) {
        return;
    }
    dev::DevSession& session = **opened;
    expect(shows(session, "n 0"), "the observable reads the default record");
    expect(session.click_text("buy").empty(), "the call is accepted");
    bool read = false;
    bool call = false;
    for (const dev::DevDiagnostic& entry : session.diagnostics()) {
        read = read || entry.code == "TESSERA_DEV_SERVICE_DEFAULT";
        call = call || entry.code == "TESSERA_DEV_CALL_IGNORED";
    }
    expect(read && call, "both the default read and the ignored call are reported");
}

} // namespace

int main() {
    const fs::path base = fs::temp_directory_path() / "tessera_dev_session";
    std::error_code ignored;
    fs::remove_all(base, ignored);
    test_session(base / "router");
    test_services_degrade(base / "service");
    fs::remove_all(base, ignored);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
