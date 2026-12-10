// SPDX-License-Identifier: MIT

// Issue #1239: a callback prop of a component in a list template may read a loop *record*
// (`onOpen={() => open(n.id)}` over a `Note[]`). The capturing callback hashes the printable
// fields of the record to rebind on change, instead of rejecting the record as unprintable.

#include "tessera/testing/err_stream.hpp"
#include "codegen_list_callback_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

constexpr const char* kRow =
    "import { Children } from \"tessera\";\n"
    "export type RowProps = { label: string; onOpen: () => void; children: Children };\n"
    "export function Row({ label, onOpen, children }: RowProps) {\n"
    "  return (\n"
    "    <View role=\"radio\" aria-label={label} onClick={() => onOpen()}>{children}</View>\n"
    "  );\n"
    "}\n";

constexpr const char* kList =
    "import { useState } from \"tessera\";\n"
    "import { Row } from \"./Picker\";\n"
    "export type Note = { id: int; title: string };\n"
    "export function Host() {\n"
    "  const [notes, setNotes] = useState<Note[]>([]);\n"
    "  const [last, setLast] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      {notes.map((n) => (\n"
    "        <Row key={n.id} label={n.title} onOpen={() => setLast(n.id)}>\n"
    "          <Text>{n.title}</Text>\n"
    "        </Row>\n"
    "      ))}\n"
    "      <Text>{last}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main() {
    std::string error;
    const auto module = tessera::test::list_callback::compile_sources(kRow, kList, error);
    check(module.has_value(), "the record-capturing fixture compiles");
    if (!module) {
        tessera::testing::err() << "  error: " << error << "\n";
        return 1;
    }
    const auto generated = tessera::compiler::codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(), "a callback prop reading a loop record generates");
    if (!generated) {
        tessera::testing::err() << "  error: " << generated.error().front() << "\n";
        return 1;
    }
    std::string text;
    for (const auto& file : *generated) {
        text += file.text;
    }
    check(text.find("tessera_cap_0 = ") != std::string::npos,
          "the callback captures the record by value");
    check(text.find("effect_hash(item_cb_") != std::string::npos,
          "the capture is hash-guarded per field");
    if (failures == 0) {
        tessera::testing::out() << "codegen_list_record_callback: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
