// SPDX-License-Identifier: MIT

// State a secure field fills is secret (decisions/ADR-164): the compiler marks it and the generated
// snapshot, the dev session's saved states, tree snapshots, mock traces and reloads leave it out.
// The reveal toggle starts open here, so the field paints plain text and only the mark protects it.

#include "dev_commands.hpp"
#include "dev_session.hpp"
#include "scene_project.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/secret_state.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/automation/snapshot_json.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace codegen = tessera::compiler::codegen;
namespace dev = tessera::dev;
namespace fs = std::filesystem;
namespace ir = tessera::compiler::ir;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "secret_state: " << message << "\n";
        ++failures;
    }
}

constexpr std::string_view kSecret = "hunter2secret";

constexpr std::string_view kServices =
    R"({"version":1,"services":[{"id":"demo.auth","name":"AuthService",)"
    R"("cpp":{"type":"demo::AuthService","header":"auth.hpp"},)"
    R"("methods":[{"name":"login","params":[{"name":"user","type":"string"},)"
    R"({"name":"password","type":"string"}],"returns":"void"}]}]})";

constexpr std::string_view kApp = R"tsx(import { useService, useStorage } from "tessera";
import { Field, Form } from "tessera-ui";
export function App(): Node {
  const auth = useService<AuthService>();
  const [shown, setShown] = useState<bool>(true);
  const [user, setUser] = useState<string>("ada");
  const [password, setPassword] = useState<string>("");
  const [copy, setCopy] = useState<string>("");
  const [size, setSize] = useState<bool>(false);
  const [token, setToken] = useStorage("auth.token", "");
  const [checked, setChecked] = useState<string>("");
  const [preset, setPreset] = useState<string>("");
  return (<View>
    <TextInput aria-label="user" value={user} onChange={(e) => setUser(e.value)} />
    <TextInput aria-label="pass" secure={!shown} value={password}
      onChange={(e) => setPassword(e.value)} />
    <Button label="reveal" onClick={() => setShown(!shown)} />
    <Button label="go" onClick={() => {
      setCopy(`is ${password}`); setSize(password === ""); setToken(password);
      auth.login(user, password); }} />
    <Text>{copy}</Text>
    <Form>
      <Field name="key" label="Key" onValidate={(e) => setChecked(e.value)}>
        <TextInput aria-label="key" secure={true} />
      </Field>
      <Field name="next" label="Next" formValue={preset}>
        <TextInput aria-label="next" secure={true} />
      </Field>
    </Form>
    <Text>{checked}</Text>
    <Text>{size ? "empty" : "typed"}</Text>
  </View>);
}
)tsx";

constexpr std::string_view kMock = R"ts(export default defineMock({
  interface: "demo.auth",
  methods: {
    login: (args, ctx) => { ctx.session.last = args[1]; return { value: null }; },
  },
});
)ts";

constexpr std::string_view kComposed = R"tsx(import { PasswordInput } from "./PasswordInput";
import { PinInput } from "./PinInput";
export function Secret({ value, onChange }:
    { value: string; onChange: TextChangeEvent }): Node {
  return (<TextInput secure={true} value={value} onChange={(e) => onChange(e)} />);
}
export function App(): Node {
  const [pin, setPin] = useState<string>("");
  const [other, setOther] = useState<string>("");
  return (<View>
    <Secret value={pin} onChange={(e) => setPin(e.value)} />
    <TextInput value={other} onChange={(e) => setOther(e.value)} />
    <PasswordInput label="password" />
    <PinInput label="plain code" />
  </View>);
}
)tsx";

constexpr std::string_view kMaskedPin = R"tsx(import { PinInput } from "./PinInput";
export function App(): Node {
  return (<View><PinInput label="code" mask={true} /></View>);
}
)tsx";

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::optional<cli::EvaluatedScene> evaluate(std::string_view source) {
    const fs::path library = fs::path(TESSERA_LIBRARY_DIR);
    const std::string password = read_file(library / "PasswordInput.tsx");
    const std::string pin = read_file(library / "PinInput.tsx");
    const cli::ProjectFile files[] = {
        {"ui/App.tsx", source}, {"ui/PasswordInput.tsx", password}, {"ui/PinInput.tsx", pin}};
    cli::ProjectInput input;
    input.sources = files;
    input.entry = "ui/App.tsx";
    input.services_manifest = kServices;
    auto evaluated = cli::evaluate_project(input, "salt", "");
    if (!evaluated) {
        expect(false, "the project evaluates: " + evaluated.error().detail);
        return std::nullopt;
    }
    return std::move(*evaluated);
}

// -1 when the module has no such cell.
int secret_of(const ir::IrModule& module, std::string_view component, std::string_view cell) {
    for (const ir::Component& entry : module.components) {
        if (entry.name != component) {
            continue;
        }
        for (const ir::State& state : entry.state) {
            if (state.name == cell) {
                return state.secret ? 1 : 0;
            }
        }
    }
    return -1;
}

void test_marks() {
    const auto composed = evaluate(kComposed);
    const auto masked = evaluate(kMaskedPin);
    const auto app = evaluate(kApp);
    if (!composed || !masked || !app) {
        return;
    }
    (void)ir::annotate_secrets(composed->module);
    expect(secret_of(composed->module, "App", "pin") == 1,
           "a caller's state bound through a component's secure field is secret");
    expect(secret_of(composed->module, "App", "other") == 0, "a plain field stays plain");
    expect(secret_of(composed->module, "PasswordInput", "value") == 1, "PasswordInput is secret");
    expect(secret_of(composed->module, "PinInput", "c1") == 0, "an unmasked PinInput is not");
    (void)ir::annotate_secrets(masked->module);
    for (const char* cell : {"c1", "c6", "distText"}) {
        expect(secret_of(masked->module, "PinInput", cell) == 1,
               std::string("a masked PinInput keeps ") + cell + " secret");
    }

    const ir::SecretReport report = ir::annotate_secrets(app->module);
    expect(secret_of(app->module, "App", "password") == 1, "the bound state is secret");
    expect(secret_of(app->module, "App", "copy") == 1, "a template copy is secret");
    expect(secret_of(app->module, "App", "token") == 1, "a stored copy is secret");
    expect(secret_of(app->module, "App", "checked") == 1, "onValidate of a secure Field is secret");
    expect(secret_of(app->module, "App", "preset") == 1, "setValue into a secure Field is secret");
    expect(secret_of(app->module, "App", "size") == 0, "a comparison is not a copy");
    expect(secret_of(app->module, "App", "user") == 0, "the user name is not secret");
    expect(report.secret_arguments("demo::AuthService", "login") == 2,
           "only the password argument is marked");
    expect(report.storage_keys.contains("auth.token") && report.warnings.size() == 1,
           "a persisted secret is reported");

    const auto files = codegen::generate(app->module, {}, std::nullopt);
    if (!files) {
        expect(false, "the app generates: " + files.error().front());
        return;
    }
    std::string text;
    for (const codegen::GeneratedFile& file : *files) {
        text += file.text;
    }
    expect(text.find("state_cell(\"state::user\"") != std::string::npos,
           "snapshot_state() keeps the user name");
    for (const char* cell : {"password", "copy", "token", "checked", "preset"}) {
        expect(text.find(std::string("state_cell(\"state::") + cell) == std::string::npos,
               std::string("snapshot_state() leaves out ") + cell);
    }
    expect(text.find("value_seen_key_") != std::string::npos,
           "the form binding does not hand the secure value to its Field");
    expect(text.find("set_secret_text(true)") != std::string::npos,
           "the generated tree marks what shows a secret");
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

bool holds(std::string_view text) {
    return text.find(kSecret) != std::string_view::npos;
}

std::string snapshot(const dev::DevSession& session) {
    const auto tree = session.snapshot();
    return tree ? tessera::ui::automation::snapshot_to_json(*tree) : std::string("<failed>");
}

std::string command(dev::DevSession& session, std::string_view request) {
    return dev::handle_request(session, request).line;
}

void clean(dev::DevSession& session, std::string_view when) {
    const std::string at = " holds no password " + std::string(when);
    expect(!holds(snapshot(session)), "the tree snapshot" + at);
    const std::string listed = command(session, R"({"id":"1","cmd":"state.list"})");
    expect(listed.find("ada") != std::string::npos && !holds(listed), "state.list" + at);
    expect(!holds(command(session, R"({"id":"2","cmd":"mocks.trace"})")), "the trace" + at);
    expect(!holds(command(session, R"({"id":"3","cmd":"diagnostics"})")), "diagnostics" + at);
    bool shown = false;
    for (const tessera::ui::StateCell& cell : session.canvas().preview()->state()) {
        const std::string* text = std::get_if<std::string>(&cell.value);
        shown = shown || cell.name == "state::password" || (text != nullptr && holds(*text));
    }
    expect(!shown, "the preview state()" + at);
}

void focus_field(dev::DevSession& session, std::string_view name) {
    const auto tree = session.snapshot();
    if (!tree) {
        return;
    }
    bool found = false;
    for (const auto& node : tree->nodes) {
        if (node.name == name && !found) {
            found = true;
            expect(session.click(node.ui_id).empty(), "the field takes a click");
        }
    }
    expect(found, "the field is in the tree: " + std::string(name));
}

void test_dev_session(const fs::path& root) {
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.demo"}})");
    write_file(root / "ui/App.tsx", kApp);
    write_file(root / "ui/services.json", kServices);
    write_file(root / "mocks/auth.mock.ts", kMock);
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    options.persist = true;
    auto opened = dev::DevSession::open(std::move(options));
    if (!opened || !(*opened)->running()) {
        expect(false, "the dev session runs");
        return;
    }
    dev::DevSession& session = **opened;
    focus_field(session, "key");
    expect(session.type(kSecret).empty(), "the form field types");
    clean(session, "after typing in a form");
    focus_field(session, "pass");
    expect(session.type(kSecret).empty(), "the password types");
    expect(session.click_text("go").empty(), "go is clickable");
    const std::string trace = command(session, R"({"id":"4","cmd":"mocks.trace"})");
    expect(trace.find("login") != std::string::npos && trace.find("ada") != std::string::npos &&
               trace.find("<secret>") != std::string::npos,
           "the call is traced with the password replaced: " + trace);
    clean(session, "after typing");

    expect(session.save_state("one").empty(), "the state saves");
    const std::string saved = read_file(root / ".tessera/dev-state/snapshots/one.json");
    expect(saved.find("ada") != std::string::npos && !holds(saved),
           "the saved state file holds no password: " + saved);
    expect(saved.find("auth.token") == std::string::npos, "nor the stored copy's key");
    expect(fs::exists(root / ".tessera/dev-state/storage/state.auth%2Etoken"),
           "the app's own useStorage write is kept");

    write_file(root / "ui/App.tsx", std::string(kApp) + "\n");
    expect(session.reload(), "a reload applies");
    clean(session, "after a reload");
    expect(session.load_state("one").empty(), "the saved state loads");
    bool initial = false;
    for (const auto& cell : session.canvas().preview()->capture().cells) {
        expect(cell.key.cell_id != "state::password", "a capture has no secret cell");
        initial = initial || cell.key.cell_id == "state::user";
    }
    expect(initial, "the other cells resume");
    expect(snapshot(session).find("\xE2\x80\xA2") == std::string::npos,
           "the password field is back at its empty initial value");
    clean(session, "after a load");
}

} // namespace

int main() {
    test_marks();
    const fs::path root = fs::temp_directory_path() / "tessera_secret_state_tests";
    fs::remove_all(root);
    test_dev_session(root);
    fs::remove_all(root);
    if (failures != 0) {
        tessera::testing::err() << "secret_state: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
