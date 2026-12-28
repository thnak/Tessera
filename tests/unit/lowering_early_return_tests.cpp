// SPDX-License-Identifier: MIT

// A component that returns early (jsx-subset-v1.md section 6): `if`, `switch`, `?:` and `null`
// lower to conditional roots under a fragment, and what has no such form is refused.

#include "lowering_module_test_util.hpp"

#include <string>

namespace {

using namespace lowering_module_test;

// The number of conditional roots of `App`, or -1 when the project does not lower.
int roots_of(const std::string& body, std::string& message) {
    Project project;
    project.add(
        parse_file("ui/App.tsx", "export function App({ a, b }: { a: boolean; b: string }) {\n" +
                                     body + "\n}\n"));
    const auto result = project.lower("early");
    message = first_message(result);
    if (!result) {
        return -1;
    }
    const ir::Component* app = find_component(*result, "App");
    if (app == nullptr || app->root.kind != ir::NodeKind::Fragment) {
        return -1;
    }
    for (const ir::Node& root : app->root.children) {
        if (!root.condition) {
            return -1;
        }
    }
    return static_cast<int>(app->root.children.size());
}

void expect_roots(const std::string& body, int count) {
    std::string message;
    const int got = roots_of(body, message);
    check(got == count, body + " gives " + std::to_string(got) + " roots: " + message);
}

// The front end refuses these, so only the parse runs.
void expect_error(const std::string& body, const std::string& part) {
    const FileFixture fixture("ui/App.tsx",
                              "export function App({ a, b }: { a: boolean; b: string }) {\n" +
                                  body + "\n}\n");
    std::string messages;
    for (const auto& diagnostic : fixture.parsed.diagnostics) {
        messages += diagnostic.message + "; ";
    }
    check(messages.find(part) != std::string::npos,
          body + " is refused with `" + part + "`: " + messages);
}

void test_forms() {
    expect_roots("if (a) return <Text>1</Text>; return <Text>2</Text>;", 2);
    expect_roots("if (a) { return null; } return <Text>2</Text>;", 1);
    expect_roots("if (a) return <Text>1</Text>; else return <Text>2</Text>;", 2);
    expect_roots("if (a) return <Text>1</Text>; else if (b === \"x\") return <Text>2</Text>; "
                 "return <Text>3</Text>;",
                 3);
    expect_roots("switch (b) { case \"x\": case \"y\": return <Text>1</Text>; "
                 "default: return <Text>2</Text>; }",
                 2);
    expect_roots("switch (b) { case \"x\": return <Text>1</Text>; } return <Text>2</Text>;", 2);
    expect_roots("return a ? <Text>1</Text> : b === \"x\" ? <Text>2</Text> : null;", 2);
}

void test_refusals() {
    expect_error("if (a) { const x = 1; return <Text>{x}</Text>; } return <Text>2</Text>;",
                 "one `return`");
    expect_error("if (a) return <Text>1</Text>; const [n] = useState<int>(0); "
                 "return <Text>{n}</Text>;",
                 "a hook cannot follow");
    expect_error("if (a) return <Text>1</Text>;", "after its last");
    expect_error("if (a) return b; return <Text>2</Text>;", "expected a JSX element");
    expect_error("switch (b) { case \"x\": break; } return <Text>2</Text>;", "one `return`");
}

} // namespace

int main() {
    test_forms();
    test_refusals();
    return jsx_test::finish("lowering early return");
}
