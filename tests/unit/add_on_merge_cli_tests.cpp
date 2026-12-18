// SPDX-License-Identifier: MIT
//
// Add-on services and elements merged into the project registries (ADR-082 slice 3,
// docs/specs/add-on-manifest-v1.md) through the real driver: a fixture add-on with one service and
// one element is used from TSX, its types reach services.d.ts and elements.d.ts next to the
// project's own, and every collision or bad manifest stops the run with a stable code naming the
// providers.

#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

[[nodiscard]] std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

[[nodiscard]] bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

[[nodiscard]] std::string quote(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

int run_cli(const std::string& cli, const std::string& arguments, const fs::path& log) {
    std::string command;
#ifdef _WIN32
    command = "call "; // cmd strips a leading quote from the whole command line
#endif
    command += quote(cli) + ' ' + arguments + " > " + quote(log.generic_string()) + " 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return status != -1 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

constexpr std::string_view kApp =
    "import { useState, useService } from \"tessera\";\n"
    "export function App() {\n"
    "  const telemetry = useService<Telemetry>();\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return <View onClick={() => { telemetry.track(\"tap\"); setCount(count + 1); }} />;\n"
    "}\n";

[[nodiscard]] std::string service(std::string_view id, std::string_view name) {
    return R"({"version":1,"services":[{"id":")" + std::string(id) + R"(","name":")" +
           std::string(name) + R"(","cpp":{"type":"acme::)" + std::string(name) +
           R"(","header":"acme/x.hpp"},"methods":[{"name":"track","params":)"
           R"([{"name":"event","type":"string"}],"returns":"void"}]}]})";
}

[[nodiscard]] std::string element(std::string_view id) {
    return R"({"elementsVersion":1,"elements":[{"id":")" + std::string(id) +
           R"(","cppClass":"acme::Gauge","source":"ui/elements/Gauge.cpp","props":)"
           R"([{"name":"value","type":"float"},{"name":"label","type":"string","default":""}],)"
           R"("events":[{"name":"select","payload":{"id":"int","at":"vec2"}}],)"
           R"("shaders":["gauge"],"pipeline":{"shader":"gauge"},"render":{}}]})";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        tessera::testing::err() << "usage: add_on_merge_cli_tests <codegen-cli>\n";
        return 2;
    }
    const std::string cli = argv[1];
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "add-on-merge-scratch";
    fs::remove_all(work, ignored);
    fs::create_directories(work);
    const fs::path project = work / "project";
    const fs::path log = work / "cli.log";

    write_file(project / "ui" / "App.tsx", kApp);
    write_file(project / "tessera.json",
               R"({"schemaVersion":2,"app":{"namespace":"factory"},"packages":[)"
               R"({"name":"acme.telemetry","root":"packages/telemetry"},)"
               R"({"name":"acme.other","root":"packages/other"}]})");
    const fs::path telemetry = project / "packages" / "telemetry";
    const fs::path other = project / "packages" / "other";
    write_file(telemetry / "tessera-package.json",
               R"({"name":"acme.telemetry","version":"1.0.0","contributes":{)"
               R"("services":"ui/services.json","elements":"ui/elements.json"}})");
    write_file(telemetry / "ui" / "services.json", service("acme.telemetry", "Telemetry"));
    write_file(telemetry / "ui" / "elements.json", element("acme.Gauge"));
    write_file(other / "tessera-package.json",
               R"({"name":"acme.other","version":"1.0.0","contributes":{)"
               R"("services":"ui/services.json","elements":"ui/elements.json"}})");
    write_file(other / "ui" / "services.json", service("acme.other", "Other"));
    write_file(other / "ui" / "elements.json", element("acme.Dial"));

    int count = 0;
    fs::path output;
    const auto run = [&] {
        output = work / ("out-" + std::to_string(++count));
        return run_cli(cli,
                       "--write --out " + quote(output.generic_string()) + " --root " +
                           quote(project.generic_string()) + ' ' +
                           quote((project / "ui" / "App.tsx").generic_string()),
                       log);
    };
    const auto log_has = [&](std::string_view text) { return has(read_file(log), text); };

    // The project's own manifests come first, then each add-on in `packages` order.
    write_file(project / "ui" / "services.json", service("demo.nav", "Navigator"));
    write_file(project / "ui" / "elements.json", element("Local"));
    check(run() == 0, "an add-on with a service and an element merges: " + read_file(log));
    const std::string services = read_file(output / "services.d.ts");
    const std::string elements = read_file(output / "elements.d.ts");
    check(has(services, "interface Navigator") && has(services, "interface Telemetry") &&
              has(services, "interface Other") &&
              services.find("Navigator") < services.find("Telemetry") &&
              services.find("Telemetry") < services.find("Other"),
          "services.d.ts lists the project service, then the add-ons' in packages order");
    check(has(elements, "\"Local\"") && has(elements, "\"acme.Gauge\"") &&
              has(elements, "\"acme.Dial\"") && has(elements, "value: number;") &&
              has(elements, "label?: string;") &&
              has(elements, "onSelect?: (event: { id: number, at: [number, number] }) => void;"),
          "elements.d.ts types every element's props and events");
    check(has(read_file(output / "App.g.hpp"), "acme::Telemetry"),
          "TSX resolves useService<T> against the add-on's service and generates its accessor");
    const std::string registry = read_file(output / "elements.g.cpp");
    const std::string registry_header = read_file(output / "elements.g.hpp");
    check(has(registry, "\"Local\"") && has(registry, "\"acme.Gauge\"") &&
              has(registry, "\"acme.Dial\"") && has(registry_header, "manifests()") &&
              has(registry_header, "register_factories("),
          "elements.g.cpp/.hpp register every element factory in manifest order");
    const fs::path first = output;
    check(run() == 0 && read_file(output / "elements.d.ts") == elements &&
              read_file(output / "elements.g.cpp") == registry &&
              read_file(output / "elements.g.hpp") == registry_header &&
              read_file(first / "App.g.hpp") == read_file(output / "App.g.hpp"),
          "the merge is deterministic");

    // Collisions name both providers.
    write_file(other / "ui" / "services.json", service("acme.telemetry", "Other"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") && log_has("package `acme.other`") &&
              log_has("package `acme.telemetry`"),
          "two add-ons declaring one service id collide");
    write_file(other / "ui" / "services.json", service("acme.other", "Navigator"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") && log_has("the application"),
          "an add-on service named like the application's collides with the application");
    write_file(other / "ui" / "services.json", service("acme.other", "Other"));
    write_file(other / "ui" / "elements.json", element("acme.Gauge"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") && log_has("acme.Gauge"),
          "two add-ons declaring one element id collide");
    write_file(other / "ui" / "elements.json", element("Local"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") && log_has("the application"),
          "an add-on element with an application element id collides");
    write_file(other / "ui" / "elements.json", element("acme.Dial"));

    write_file(other / "ui" / "services.json", service("tessera.http", "Other"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_RESERVED_ID"),
          "an add-on may not declare a service under the tessera. namespace");
    write_file(other / "ui" / "services.json", "{}");
    check(run() == 1 && log_has("TESSERA_SVC_MANIFEST") &&
              log_has("packages/other/ui/services.json"),
          "a malformed add-on services manifest reports the reader's code and the file");
    write_file(other / "ui" / "services.json", service("acme.other", "Other"));
    write_file(other / "ui" / "elements.json", R"({"elementsVersion":2,"elements":[]})");
    check(run() == 1 && log_has("TESSERA_ELEMENT_MANIFEST_VERSION") &&
              log_has("packages/other/ui/elements.json"),
          "a malformed add-on elements manifest reports its code and the file");
    write_file(other / "ui" / "elements.json", element("acme.Dial"));
    check(run() == 0, "the fixture is valid again");

    if (failures != 0) {
        tessera::testing::err() << "add_on_merge_cli: " << failures << " failure(s)\n";
        return 1;
    }
    fs::remove_all(work, ignored);
    tessera::testing::out() << "add_on_merge_cli: ok\n";
    return 0;
}
