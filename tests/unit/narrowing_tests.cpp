// SPDX-License-Identifier: MIT

// Issue #1533, narrowing of nullable values (jsx-subset-v1.md section 8.2): the reads that must
// still be refused because nothing proves the value present, and the IR evaluator agreeing with
// the generated C++ of `codegen_narrowing_runtime_tests` on what each form shows.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <string>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace eval = tessera::compiler::eval;

constexpr const char* kTypes =
    "type Pet = { name: string };\n"
    "type User = { name: string; age: int; pet?: Pet };\n"
    "function Show({ user }: { user: User }) { return <Text>{user.name}</Text>; }\n";

ir::IrModule lower(const std::string& source) {
    Project project;
    project.add(parse_file("ui/Page.tsx", source));
    auto lowered = project.lower("demo");
    check(lowered.has_value(), "the module lowers: " + source);
    ir::IrModule module;
    if (!lowered) {
        return module;
    }
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.types = std::move(lowered->types);
    module.stylesheets = std::move(lowered->stylesheets);
    module.stores = std::move(lowered->stores);
    return module;
}

// The codegen errors of `body` after the shared types, joined; empty when it generates.
std::string errors(const std::string& body) {
    const ir::IrModule module = lower(kTypes + body);
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    std::string text;
    if (!result) {
        for (const std::string& error : result.error()) {
            text += error + "\n";
        }
    }
    return text;
}

// A component with a nullable prop and nullable state, rendering `jsx`.
std::string page(const std::string& jsx) {
    return "function Page({ user, on }: { user?: User; on: boolean }) {\n"
           "  const [who, setWho] = useState<User | null>(null);\n"
           "  const [seen, setSeen] = useState<string>(\"-\");\n"
           "  return <View>" +
           jsx + "<Text>{seen}</Text></View>;\n}\n";
}

std::string click(const std::string& body) {
    return page("<View onClick={() => {" + body + "}}/>");
}

void refused(const std::string& body, std::string_view what) {
    const std::string found = errors(body);
    check(found.find("may be null") != std::string::npos,
          std::string(what) + " is refused: " + found);
}

void accepted(const std::string& body, std::string_view what) {
    check_eq(errors(body), "", std::string(what) + " is accepted");
}

void test_reads_outside_a_guard_are_refused() {
    refused(page("<Text>{user.name}</Text>"), "a plain read");
    refused(page("{user && <Text>ok</Text>}<Text>{user.name}</Text>"), "a read after the guard");
    refused(page("{!user && <Text>{user.name}</Text>}"), "a read under the negation");
    refused(page("{user ? <Text>a</Text> : <Text>{user.name}</Text>}"), "the else branch");
    refused(page("{user === null && <Text>{user.name}</Text>}"), "under `=== null`");
    refused(page("{(user || on) && <Text>{user.name}</Text>}"), "under an `||`");
    refused(page("{who && <Text>{user.name}</Text>}"), "a guard of another value");
    refused(page("{user && <Text>{user.pet.name}</Text>}"), "an unguarded optional member");
    refused(page("{user && <Show user={who} />}"), "an unguarded value for a required prop");
    refused("function Page({ user }: { user?: User }) {\n"
            "  if (user) return <Text>a</Text>;\n  return <Text>{user.name}</Text>;\n}\n",
            "after an early return of the present value");
}

void test_handlers_drop_what_they_change() {
    accepted(click("if (who) { setSeen(who.name); }"), "a guarded read");
    accepted(click("if (who) { setSeen(who.name); setSeen(who.name); }"),
             "another cell's setter keeps the guard");
    accepted(click("if (who === null) { return; } setSeen(who.name);"), "an early return");
    refused(click("if (who) { setWho(null); setSeen(who.name); }"), "after the cell is set");
    refused(click("if (!who) return; setWho(null); setSeen(who.name);"),
            "after the cell is set past an early return");
    refused(click("if (who) { if (on) { setWho(null); } setSeen(who.name); }"),
            "after a branch that may set it");
    refused(click("if (on) { if (!who) return; } setSeen(who.name);"),
            "after a return of one branch only");
    refused(page("<View onClick={() => { setSeen(who.name); }}/>"), "an unguarded handler");
    refused("function Page({ user, done }: { user?: User; done: () => void }) {\n"
            "  const [seen, setSeen] = useState<string>(\"-\");\n"
            "  return <View onClick={() => { if (user) { done(); setSeen(user.name); } }}>"
            "<Text>{seen}</Text></View>;\n}\n",
            "after a call out of the component");
}

void test_render_guards_reach_their_handlers() {
    accepted(page("{who && <View onClick={() => setSeen(who.name)}/>}"), "an inline handler");
    accepted("function Page({ user }: { user?: User }) {\n"
             "  const [seen, setSeen] = useState<string>(\"-\");\n"
             "  if (!user) return <Text>none</Text>;\n"
             "  const pick = () => setSeen(user.name);\n"
             "  return <View onClick={pick}><Text>{seen}</Text></View>;\n}\n",
             "a handler declared after an early return");
    refused(page("{who && <View onClick={() => { setWho(null); setSeen(who.name); }}/>}"),
            "an inline handler after the cell is set");
    refused("function Page() {\n"
            "  const [who, setWho] = useState<User | null>(null);\n"
            "  const [seen, setSeen] = useState<string>(\"-\");\n"
            "  const pick = () => setSeen(who.name);\n"
            "  return <View>{who && <View onClick={pick}/>}<View onClick={pick}/>"
            "<Text>{seen}</Text></View>;\n}\n",
            "a handler an unguarded node also runs");
}

eval::Value text(const char* value) {
    return eval::Value::of_string(value);
}

eval::Value user(const char* name, bool pet) {
    eval::Value companion = eval::Value::null();
    if (pet) {
        eval::Record animal;
        animal.type = "Pet";
        animal.fields.push_back({"name", text("Rex")});
        companion = eval::Value::of_record(std::move(animal));
    }
    eval::Record record;
    record.type = "User";
    record.fields.push_back({"name", text(name)});
    record.fields.push_back({"age", eval::Value::of_int(3)});
    record.fields.push_back({"pet", std::move(companion)});
    return eval::Value::of_record(std::move(record));
}

// What the evaluator shows under `node`: each true node's text, joined with `|`.
void shown(eval::Evaluator& evaluator, const ir::Node& node, const eval::Scope& scope,
           std::string& out) {
    if (node.condition) {
        const auto flag = evaluator.evaluate(*node.condition, scope);
        check(flag.has_value() && flag->as_bool() != nullptr,
              "a condition evaluates to a bool: " + (flag ? "" : flag.error().message));
        if (!flag || flag->as_bool() == nullptr || !*flag->as_bool()) {
            return;
        }
    }
    if (node.text) {
        const auto value = evaluator.evaluate(*node.text, scope);
        check(value.has_value(), "a text evaluates: " + (value ? "" : value.error().message));
        const std::string* string = value ? value->as_string() : nullptr;
        if (string != nullptr && !string->empty()) {
            out += (out.empty() ? "" : "|") + *string;
        }
    }
    for (const ir::Node& child : node.children) {
        shown(evaluator, child, scope, out);
    }
}

void test_the_evaluator_agrees() {
    const ir::IrModule module =
        lower(std::string(kTypes) +
              "function Page({ user, nick }: { user?: User; nick: string | null }) {\n"
              "  return (<View>\n"
              "    {user && <Text>{`and ${user.name}`}</Text>}\n"
              "    {user ? <Text>{`tern ${user.name}`}</Text> : <Text>tern none</Text>}\n"
              "    <Text>{user && user.name}</Text>\n"
              "    {user != null && <Text>{`loose ${user.age}`}</Text>}\n"
              "    {user?.pet ? <Text>{`pet ${user.pet.name}`}</Text> : <Text>pet none</Text>}\n"
              "    {nick && <Text>{`nick ${nick}`}</Text>}\n"
              "    <Text>{nick || \"no nick\"}</Text>\n"
              "  </View>);\n}\n");
    const ir::Component* page_component = nullptr;
    for (const ir::Component& component : module.components) {
        page_component = component.name == "Page" ? &component : page_component;
    }
    check(page_component != nullptr, "the page lowers");
    if (page_component == nullptr) {
        return;
    }
    const auto run = [&](eval::Value person, eval::Value nick) {
        eval::Evaluator evaluator;
        const eval::Scope scope{{"prop::user", std::move(person)}, {"prop::nick", std::move(nick)}};
        std::string out;
        shown(evaluator, page_component->root, scope, out);
        return out;
    };
    check_eq(run(eval::Value::null(), eval::Value::null()), "tern none|pet none|no nick",
             "absent values");
    check_eq(run(user("Ann", true), text("Zed")),
             "and Ann|tern Ann|Ann|loose 3|pet Rex|nick Zed|Zed", "present values");
    check_eq(run(user("Bo", false), text("")), "and Bo|tern Bo|Bo|loose 3|pet none|no nick",
             "an absent member and an empty string");
}

} // namespace

int main() {
    test_reads_outside_a_guard_are_refused();
    test_handlers_drop_what_they_change();
    test_render_guards_reach_their_handlers();
    test_the_evaluator_agrees();
    return failures == 0 ? 0 : 1;
}
