// SPDX-License-Identifier: MIT

#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The `elements.json` reader of docs/specs/custom-elements-v1.md section 3, limited to what a
// registry merge and `elements.d.ts` need: the id, the C++ class, the source, and the typed props
// and events. Pipeline, render and shader fields are accepted and ignored here (the custom-element
// compiler slice reads them); it touches no file. ADR-082 slice 3 feeds it the project's manifest
// and each add-on's.
namespace tessera::compiler::codegen::cli::internal {

struct ElementProp {
    std::string name;
    std::string type;      // a prop type of the spec: `bool`, `int`, `vec3`, `texture`, ...
    bool required = false; // no `default` in the manifest
};

struct ElementEvent {
    std::string name;
    std::vector<std::pair<std::string, std::string>> payload; // field name -> payload type
};

struct ElementEntry {
    std::string id;
    std::string cpp_class;
    std::string source;
    std::vector<ElementProp> props;
    std::vector<ElementEvent> events;
};

struct ElementsError {
    std::string code; // `TESSERA_ELEMENT_MANIFEST_*`
    std::string message;
};

// The first problem wins. Codes: `_SYNTAX` (not JSON, wrong shape, missing field), `_VERSION`
// (`elementsVersion` is not 1), `_TYPE` (a prop or payload type outside the spec), `_DUPLICATE`
// (a repeated element id, or a repeated prop or event name inside one element).
[[nodiscard]] std::expected<std::vector<ElementEntry>, ElementsError>
parse_elements_manifest(std::string_view text);

// `elements.d.ts`: the typed props and events of every element, keyed by id, and one
// `CustomElement` declaration that checks `element` against them. Deterministic text, no I/O;
// `elements` order is kept (project first, then add-ons in `packages` order).
[[nodiscard]] std::string write_elements_typings(const std::vector<ElementEntry>& elements);

} // namespace tessera::compiler::codegen::cli::internal
