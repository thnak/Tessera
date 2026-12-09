// SPDX-License-Identifier: MIT

#include "shim_forms.hpp"
#include "shim_table.hpp"
#include "tessera/compiler/jsx/forms_codemod.hpp"
#include "tessera/compiler/jsx/parser.hpp"

#include <cstdint>
#include <utility>

namespace tessera::compiler::jsx {

FormsCodemodResult codemod_forms(std::string_view source) {
    FormsCodemodResult result;
    result.text = std::string(source);
    ModuleParseResult parsed = parse_module(source);
    const SourceMap map(source);
    DiagnosticSink sink(map, Limits{});
    if (!parsed.ok() || parsed.root == nullptr) {
        sink.error("TESSERA_FORMS_UNSUPPORTED",
                   "the file does not parse; fix it before the codemod", Span{0, 0});
        result.diagnostics = sink.take();
        return result;
    }
    shim::forms::FormsEdits edits;
    edits.source = source;
    shim::FormsLocals locals;
    // The shim packages' imports go; the Field/Form import is added where the first import was.
    std::uint32_t first_import = 0;
    bool seen_import = false;
    bool has_state_import = false;
    for (const ModuleItem& item : parsed.root->items) {
        if (item.kind != ItemKind::Import) {
            continue;
        }
        for (const ImportName& name : item.names) {
            has_state_import = has_state_import || name.local() == "useState";
        }
        if (!seen_import) {
            first_import = item.span.offset;
            seen_import = true;
        }
        if (item.source != shim::kHookFormPackage && item.source != shim::kHookResolversPackage &&
            item.source != shim::kZodPackage) {
            continue;
        }
        for (const ImportName& name : item.names) {
            shim::note_forms_import(locals, item.source, name.name, name.local());
        }
        edits.replace(shim::forms::with_line(source, item.span), "");
    }
    shim::rewrite_forms(*parsed.root, sink, locals, &edits);
    result.diagnostics = sink.take();
    if (!result.ok() || edits.edits.empty()) {
        return result;
    }
    edits.replace(Span{first_import, 0},
                  std::string("import { Field } from \"tessera-ui/Field\";\nimport { Form } from "
                              "\"tessera-ui/Form\";\n") +
                      (has_state_import ? "" : "import { useState } from \"tessera\";\n"));
    std::string why;
    if (auto text = shim::forms::apply_edits(source, std::move(edits.edits), &why)) {
        result.text = std::move(*text);
        result.changed = true;
    } else {
        Diagnostic overlap;
        overlap.code = "TESSERA_FORMS_UNSUPPORTED";
        overlap.severity = Severity::Error;
        overlap.message = "two rewrites of the codemod overlap (a Controller whose render body "
                          "contains another rewritten form); rewrite it by hand (" +
                          why + ")";
        result.diagnostics.push_back(std::move(overlap));
    }
    return result;
}

} // namespace tessera::compiler::jsx
