// SPDX-License-Identifier: MIT

// The built-in hook inventory (issue #1559): one table of every hook name the compiler recognizes,
// its layer, and the used-hook set the front end collects for the app variant manifest.

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/front_end_options.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/hook_inventory.hpp"
#include "tessera/compiler/jsx/hook_manifest.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace jsx = tessera::compiler::jsx;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string read_manifest() {
    std::ifstream file(TESSERA_HOOKS_MANIFEST, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::set<std::string> used_hooks_of(const std::string& source) {
    jsx::ModuleParseResult parsed = jsx::parse_module(source);
    check(parsed.root != nullptr && parsed.ok(), "the fixture parses");
    if (parsed.root == nullptr) {
        return {};
    }
    jsx::SourceMap map(source);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    std::set<std::string> used;
    jsx::FrontEndOptions options;
    options.used_hooks = &used;
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, options, sink);
    (void)metrics;
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        check(diagnostic.severity != jsx::Severity::Error,
              std::string("the fixture expands without error: ") + std::string(diagnostic.code));
    }
    return used;
}

void test_inventory_matches_manifest_and_core() {
    const std::vector<jsx::BuiltinHook>& hooks = jsx::builtin_hooks();
    check(!hooks.empty(), "the embedded inventory parses");
    std::set<std::string> names;
    std::size_t core = 0;
    std::size_t manifest = 0;
    std::size_t shim = 0;
    for (const jsx::BuiltinHook& hook : hooks) {
        check(names.insert(hook.name).second, "the inventory lists " + hook.name + " once");
        switch (hook.origin) {
        case jsx::HookOrigin::Core:
            ++core;
            break;
        case jsx::HookOrigin::Manifest:
            ++manifest;
            break;
        case jsx::HookOrigin::Shim:
            ++shim;
            break;
        }
    }
    check(core == 13, "the inventory has the 13 core hooks");
    check(manifest == 23, "the inventory has the 23 manifest hooks");
    check(shim == 18, "the inventory has the 18 shim hooks");

    const std::optional<jsx::HookManifest> parsed = jsx::parse_hook_manifest(read_manifest());
    check(parsed.has_value(), "the built-in hook manifest parses");
    if (parsed) {
        for (const jsx::HookEntry& hook : parsed->hooks) {
            check(jsx::is_builtin_hook(hook.name), hook.name + " is in the inventory");
            check(jsx::is_canonical_hook(hook.name), hook.name + " is canonical");
            bool listed_manifest = false;
            for (const jsx::BuiltinHook& entry : hooks) {
                if (entry.name == hook.name && entry.origin == jsx::HookOrigin::Manifest) {
                    listed_manifest = true;
                }
            }
            check(listed_manifest, hook.name + " is a manifest entry");
        }
        for (const jsx::BuiltinHook& entry : hooks) {
            if (entry.origin != jsx::HookOrigin::Manifest) {
                continue;
            }
            const bool in_manifest = std::ranges::any_of(
                parsed->hooks, [&](const jsx::HookEntry& hook) { return hook.name == entry.name; });
            check(in_manifest, entry.name + " (manifest origin) is declared by the manifest");
        }
    }
    check(jsx::is_builtin_hook("useQuery"), "useQuery is a built-in shim hook");
    check(!jsx::is_canonical_hook("useQuery"), "useQuery is not canonical after lowering");
    check(jsx::is_canonical_hook("useResource"), "useResource is canonical");
    check(!jsx::is_builtin_hook("useNotAHook"), "an unknown hook is absent");
}

void test_used_hooks_collects_source_and_lowered_names() {
    const std::string source = "export function App() {\n"
                               "  const [count, setCount] = useState(0);\n"
                               "  const [name, setName] = useStorage(\"app.name\", \"x\");\n"
                               "  useShortcut(\"ctrl+s\", () => setCount(2));\n"
                               "  useTimeout(() => setCount(1), 100);\n"
                               "  return <Text>{count}{name}</Text>;\n"
                               "}\n";
    const std::set<std::string> used = used_hooks_of(source);
    for (const char* name :
         {"useState", "useStorage", "useShortcut", "useHotkeys", "useTimeout", "useEffect"}) {
        check(used.contains(name), std::string("the report lists ") + name);
    }
}

void test_custom_hook_body_and_shadowed_name() {
    const std::string source = "function useQuery() {\n"
                               "  const [n, setN] = useState(0);\n"
                               "  return { n };\n"
                               "}\n"
                               "export function App() {\n"
                               "  const q = useQuery();\n"
                               "  return <Text>{q.n}</Text>;\n"
                               "}\n";
    const std::set<std::string> used = used_hooks_of(source);
    check(used.contains("useState"), "a built-in inside an expanded custom hook is reported");
    check(!used.contains("useQuery"),
          "a project custom hook named like a shim is not reported as the built-in");
}

void test_no_used_hooks_pointer_is_a_no_op() {
    const std::string source = "export function App() {\n"
                               "  const [n, setN] = useState(0);\n"
                               "  return <Text>{n}</Text>;\n"
                               "}\n";
    jsx::ModuleParseResult parsed = jsx::parse_module(source);
    check(parsed.root != nullptr && parsed.ok(), "the no-op fixture parses");
    if (parsed.root == nullptr) {
        return;
    }
    jsx::SourceMap map(source);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    (void)metrics;
    check(!sink.has_errors(), "a null used_hooks pointer changes nothing");
}

} // namespace

int main() {
    test_inventory_matches_manifest_and_core();
    test_used_hooks_collects_source_and_lowered_names();
    test_custom_hook_body_and_shadowed_name();
    test_no_used_hooks_pointer_is_a_no_op();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "hook inventory: ok\n";
    return 0;
}
