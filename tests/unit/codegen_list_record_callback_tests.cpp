// SPDX-License-Identifier: MIT

// Issue #1239: a callback prop of a component in a list template may read a loop *record*
// (`onOpen={() => open(n.id)}` over a `Note[]`). Field-granular capture: the handler takes the
// leaves it reads (`n.id`, `n.meta.id`, an optional or list leaf) as leading parameters, the
// callback hashes exactly those leaves, and a whole-record read keeps the whole capture hashed
// with the record's generated `hash_value`. The scene-event counterpart (`<View onClick>` in
// the template) stores the same leaves per item.

#include "codegen_list_callback_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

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

// A nested-record leaf read on a callback prop: only `n.meta.id` is read, so only it is hashed.
constexpr const char* kNestedList =
    "import { useState } from \"tessera\";\n"
    "import { Row } from \"./Picker\";\n"
    "export type Meta = { id: int; tag: string };\n"
    "export type Note = { id: int; title: string; meta: Meta };\n"
    "export function Host() {\n"
    "  const [notes, setNotes] = useState<Note[]>([]);\n"
    "  const [last, setLast] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      {notes.map((n) => (\n"
    "        <Row key={n.id} label={n.title} onOpen={() => setLast(n.meta.id)}>\n"
    "          <Text>{n.title}</Text>\n"
    "        </Row>\n"
    "      ))}\n"
    "      <Text>{last}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// An optional leaf read on a callback prop: presence plus value are hashed.
constexpr const char* kOptionalList =
    "import { useState } from \"tessera\";\n"
    "import { Row } from \"./Picker\";\n"
    "export type Note = { id: int; title: string; nick?: string };\n"
    "export function Host() {\n"
    "  const [notes, setNotes] = useState<Note[]>([]);\n"
    "  const [seen, setSeen] = useState<string>(\"\");\n"
    "  return (\n"
    "    <View>\n"
    "      {notes.map((n) => (\n"
    "        <Row key={n.id} label={n.title} onOpen={() => setSeen(n.nick ?? \"x\")}>\n"
    "          <Text>{n.title}</Text>\n"
    "        </Row>\n"
    "      ))}\n"
    "      <Text>{seen}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// A whole-record read on an element handler (`setSel(n)`): the record is captured whole.
constexpr const char* kWholeRecord =
    "import { useState } from \"tessera\";\n"
    "export type Meta = { id: int; tag: string };\n"
    "export type Note = { id: int; title: string; meta: Meta };\n"
    "export function Host() {\n"
    "  const [notes, setNotes] = useState<Note[]>([]);\n"
    "  const [sel, setSel] = useState<Note>({ id: 0, title: \"\", meta: { id: 0, tag: \"\" } });\n"
    "  return (\n"
    "    <View>\n"
    "      {notes.map((n) => (\n"
    "        <View key={n.id} role=\"radio\" onClick={() => setSel(n)}>\n"
    "          <Text>{n.title}</Text>\n"
    "        </View>\n"
    "      ))}\n"
    "      <Text>{sel.title}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

std::string generate_text(const char* host_source, std::string& error) {
    const auto module = tessera::test::list_callback::compile_sources(kRow, host_source, error);
    if (!module) {
        return {};
    }
    const auto generated = tessera::compiler::codegen::generate(*module, {}, std::nullopt);
    if (!generated) {
        error = generated.error().front();
        return {};
    }
    std::string text;
    for (const auto& file : *generated) {
        text += file.text;
    }
    return text;
}

} // namespace

int main() {
    std::string error;
    const std::string text = generate_text(kList, error);
    check(!text.empty(), "a callback prop reading a loop record generates: " + error);
    if (!text.empty()) {
        // Field-granular (#1239): the handler takes the leaf it reads, the lambda init-captures
        // the leaf value, and the rebind guard hashes the leaf — not the whole record.
        check(contains(text, "void handler_1(const int& n_id,"),
              "the handler takes the read leaf as its leading parameter");
        check(contains(text, "tessera_cap_0 = n.id"), "the callback captures the leaf value");
        check(contains(text, "effect_hash(item_cb_") &&
                  contains(text, "effect_hash(item_cb_2_onOpen_hash, n.id)"),
              "the capture is hash-guarded by the read leaf");
        check(!contains(text, "effect_hash(item_cb_2_onOpen_hash, n.title)"),
              "an unread field is not hashed");
        // The item builder binds the same lambda the refresh pass does, not the whole record.
        check(!contains(text, "tessera_cap_0 = n]") && !contains(text, "tessera_cap_0 = n,"),
              "the item builder captures the leaf too");
    }

    error.clear();
    const std::string nested = generate_text(kNestedList, error);
    check(!nested.empty(), "a callback prop reading a nested leaf generates: " + error);
    if (!nested.empty()) {
        check(contains(nested, "void handler_1(const int& n_meta_id,"),
              "the handler takes the nested leaf");
        check(contains(nested, "tessera_cap_0 = n.meta.id"),
              "the callback captures the nested leaf");
        check(contains(nested, "effect_hash(item_cb_2_onOpen_hash, n.meta.id)"),
              "the nested leaf is hashed, so a meta change rebinds");
    }

    error.clear();
    const std::string optional = generate_text(kOptionalList, error);
    check(!optional.empty(), "a callback prop reading an optional leaf generates: " + error);
    if (!optional.empty()) {
        check(contains(optional, "void handler_1(const std::optional<std::string>& n_nick,"),
              "the handler takes the optional leaf");
        check(contains(optional, "effect_hash(item_cb_2_onOpen_hash, n.nick.has_value())"),
              "optional presence is hashed");
    }

    error.clear();
    const std::string whole = generate_text(kWholeRecord, error);
    check(!whole.empty(), "a whole-record element handler generates: " + error);
    if (!whole.empty()) {
        check(contains(whole, "void handler_1(const Note& n,"),
              "a whole-record read keeps the whole-record parameter");
        check(contains(whole, "component->handler_1(capture->v0, event)"),
              "the item adapter forwards the whole record");
    }

    if (failures == 0) {
        tessera::testing::out() << "codegen_list_record_callback: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
