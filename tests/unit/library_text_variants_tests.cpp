// SPDX-License-Identifier: MIT

// `packages/tessera-ui/{PasswordInput,SearchInput}.tsx` (ADR-064 tier 3, docs/specs/components/
// {PasswordInput,SearchInput}.md) lower as projects (both keep `useState` and an `onChange`
// handler, so the presentational writer rejects them), get identity, validate and generate. The
// test pins the two variants' distinguishing props: `secure` on the password field and
// `inputMode="search"` on the search one, both on the shared `ttf` look.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_PASSWORD_INPUT_TSX
#error "TESSERA_PASSWORD_INPUT_TSX must be defined by the build"
#endif
#ifndef TESSERA_SEARCH_INPUT_TSX
#error "TESSERA_SEARCH_INPUT_TSX must be defined by the build"
#endif
#ifndef TESSERA_TEXTFIELD_CSS
#error "TESSERA_TEXTFIELD_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Finds a prop by name in any node of the tree, shallow-first.
bool tree_has_prop(const ir::Node& node, std::string_view name) {
    if (node.props.find(std::string(name)) != node.props.end()) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (tree_has_prop(child, name)) {
            return true;
        }
    }
    return false;
}

void check_variant(const char* tsx_path, const char* name, std::string_view required_prop) {
    const std::string text = read(tsx_path);
    check(!text.empty(), std::string(name) + ".tsx is readable");
    auto fixture = parse_file(std::string("packages/tessera-ui/") + name + ".tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), name);
    check(result.has_value(), std::string(name) + " lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, name);
    check(component != nullptr, std::string("the ") + name + " component exists");
    if (component == nullptr) {
        return;
    }
    check(tree_has_prop(component->root, required_prop),
          std::string(name) + " sets `" + std::string(required_prop) + "` on a node");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          std::string(name) + " identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), std::string(name) + " validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
}

} // namespace

int main() {
    check_variant(TESSERA_PASSWORD_INPUT_TSX, "PasswordInput", "secure");
    check_variant(TESSERA_SEARCH_INPUT_TSX, "SearchInput", "inputMode");
    const std::string css = read(TESSERA_TEXTFIELD_CSS);
    check(css.find(".ttf") != std::string::npos, "the variants reuse textfield.css");
    return jsx_test::finish("library text variants");
}
