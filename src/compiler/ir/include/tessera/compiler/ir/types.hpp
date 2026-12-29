// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/source_span.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir {

// docs/specs/ir-v1.md section 2.2: the module-level record type table (ADR-051). A record is a
// TypeScript object type with named, typed members (`type Size = { w: int; h: int }`); the first
// slice accepts it as a `useState` initial or a prop default.

// One member of a declared record. `optional` is the source `?`: a record value may omit it.
struct RecordMember {
    std::string name;
    std::string type; // an IR type of section 2: primitive, list<T>, optional<T> or a record name
    bool optional = false;
};

// One entry of `IrModule.types`. `id` is `type::<name>`; members keep declaration order, which is
// the aggregate-initialization order of the generated C++ (ADR-051 decision 5).
struct RecordType {
    std::string id;
    std::string name;
    std::vector<RecordMember> members;
    SourceSpan source;
};

// The framework's payload records (the typed event objects of
// docs/specs/jsx-intrinsics-v1/common-and-events.md section 2: `TextChangeEvent`, `KeyEvent`, ...).
// They are valid IR type names for a prop or a handler parameter, but they are NOT listed in
// `types`: their identity and their values belong to the framework, not to the project. The IR
// layer keeps only their names, because its member types live in the element schema and
// `tessera_ir` links no project library; a dotted `ref` into a payload record is therefore not
// member-checked here (docs/specs/ir-v1.md section 9.1, "deliberately not covered").
std::span<const std::string_view> predeclared_record_names();

// True when `name` is one of `predeclared_record_names()`.
bool is_predeclared_record(std::string_view name);

// One file of a structured image source (ADR-092, #1299): a project-relative asset and its
// descriptor. At most one descriptor is set: `x` when non-zero (`2x`), `w` when non-zero (`800w`);
// a file with neither is `1x`.
struct ImageSourceFile {
    std::string src;
    float x = 0.0f;
    std::uint32_t w = 0;
};

// One priority group of a structured image source (ADR-092, #1299). The groups are in source
// order: the first whose `media` matches wins outright (HTML `<picture>`), the `<img>` fallback is
// last. `media`/`sizes`/`type` are the authored strings (empty when absent); `type` is carried for
// a later build-time capability filter and does not reach the runtime yet.
struct ImageSourceGroup {
    std::string media;
    std::string sizes;
    std::string type;
    std::vector<ImageSourceFile> candidates;
};

// One declared media source of a `Video`/`AudioPlayer` node (`sources` in
// docs/specs/media-components-v1.md section 3; issue #1793). The list order is the fallback order:
// `src` is the asset id, path or URL and `type` the optional MIME/codecs hint. Written by the
// `<video>`/`<audio>` lowering from a `src` shorthand or `<source src type>` children.
struct MediaSourceDecl {
    std::string src;
    std::string type;

    [[nodiscard]] friend bool operator==(const MediaSourceDecl&, const MediaSourceDecl&) = default;
};

// The most parameters a callback prop takes (ADR-162).
inline constexpr std::size_t kMaxCallbackParams = 4;

// True for a value a callback prop can carry.
inline bool is_callback_scalar(std::string_view type) {
    return type == "int" || type == "float" || type == "double" || type == "bool" ||
           type == "string";
}

// A callback prop that carries one scalar (#1069, component-model-v1.md section 3) has the IR type
// `callback<int>`, `callback<float>`, `callback<double>`, `callback<bool>` or `callback<string>`
// (#1091; the string is valid only for the call). Returns the payload type, or an empty view for
// any other type, including a callback of several parameters.
inline std::string_view scalar_callback_payload(std::string_view type) {
    constexpr std::string_view kPrefix = "callback<";
    if (type.size() <= kPrefix.size() || !type.starts_with(kPrefix) || type.back() != '>') {
        return {};
    }
    const std::string_view inner = type.substr(kPrefix.size(), type.size() - kPrefix.size() - 1);
    return is_callback_scalar(inner) ? inner : std::string_view{};
}

// The parameter types of a scalar callback prop type in order: one for `callback<T>`, two to
// `kMaxCallbackParams` for `callback<T1,...,Tn>` (ADR-162). Empty for every other type, the
// payload-free `callback` included. The views point into `type`.
inline std::vector<std::string_view> callback_param_types(std::string_view type) {
    constexpr std::string_view kPrefix = "callback<";
    if (type.size() <= kPrefix.size() || !type.starts_with(kPrefix) || type.back() != '>') {
        return {};
    }
    std::string_view rest = type.substr(kPrefix.size(), type.size() - kPrefix.size() - 1);
    std::vector<std::string_view> params;
    while (true) {
        const std::size_t comma = rest.find(',');
        const std::string_view piece = rest.substr(0, comma);
        if (!is_callback_scalar(piece) || params.size() == kMaxCallbackParams) {
            return {};
        }
        params.push_back(piece);
        if (comma == std::string_view::npos) {
            return params;
        }
        rest.remove_prefix(comma + 1);
    }
}

} // namespace tessera::compiler::ir
