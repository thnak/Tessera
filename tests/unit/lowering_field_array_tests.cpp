// SPDX-License-Identifier: MIT

// The field-array front-end rewrite (ADR-165): what it refuses, and that a good one passes. The
// generated app behaviour is in tests/unit/field_array_app.

#include "lowering_module_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

std::string rewrite_code(std::string_view form) {
    const std::string source =
        "import { FieldArray } from \"tessera-ui/FieldArray\";\n"
        "export function Page() {\n  const [other, setOther] = useState<string>(\"\");\n"
        "  return <View>" +
        std::string(form) + "</View>;\n}\n";
    jsx::ModuleParseResult parsed = jsx::parse_module(source);
    const jsx::SourceMap map(source);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (parsed.root != nullptr) {
        (void)jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    }
    const auto diagnostics = std::move(sink).take();
    return diagnostics.empty() ? std::string() : std::string(diagnostics.front().code);
}

std::string array(std::string_view row, std::string_view form_props = "") {
    return "<Form " + std::string(form_props) +
           "><FieldArray name=\"tags\">{(tags) => <View>{tags.map((tag, index) => " +
           std::string(row) + ")}</View>}</FieldArray></Form>";
}

constexpr std::string_view kRow =
    "<View key={tag.id}><Field name={`tags.${index}`}><TextInput /></Field></View>";

void test_accepted() {
    check_eq(rewrite_code(array(kRow)), "", "a list of values");
    check_eq(rewrite_code(array(kRow, "initial={{ tags: ['a'] }} onSubmit={(data) => "
                                      "setOther(data.tags.join(','))}")),
             "", "a handler that reads the array");
}

void test_refused() {
    for (const char* props :
         {"onSubmit={(data) => setOther(data.email)}", "onSubmit={(data) => setOther(data)}",
          "onSubmit={({ tags }) => setOther(tags)}", "initial={{ tags: [other] }}"}) {
        check_eq(rewrite_code(array(kRow, props)), "TESSERA_FORMS_UNSUPPORTED",
                 std::string("refused: ") + props);
    }
    for (const char* row :
         {"<View><Field name={`other.${index}`}><TextInput /></Field></View>",
          "<View><Field name={`tags.${index}`}><TextInput /></Field><Text>{other}</Text></View>",
          "<View><Text>no field</Text></View>"}) {
        check_eq(rewrite_code(array(row)), "TESSERA_FORMS_UNSUPPORTED",
                 std::string("refused: ") + row);
    }
    check_eq(rewrite_code("<Form><FieldArray name=\"tags\"><View /></FieldArray></Form>"),
             "TESSERA_FORMS_UNSUPPORTED", "a child that is not a render function");
}

} // namespace

int main() {
    test_accepted();
    test_refused();
    return finish("lowering field array tests");
}
