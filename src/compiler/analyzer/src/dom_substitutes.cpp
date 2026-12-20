// SPDX-License-Identifier: MIT

// See dom_substitutes.hpp.

#include "dom_substitutes.hpp"
#include "shim_ast_build.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::dom {
namespace {

constexpr std::string_view kDom = "TESSERA_JSX_SUBSET_DOM";

struct GlobalRow {
    std::string_view global;
    std::string_view member; // empty: any member, and a bare use
    Substitute substitute;
};

// The first row whose `member` equals the property read wins; the empty-member row of a global is
// its fallback. The spec table (dom-substitutes-v1.md section 3) is the normative copy.
constexpr std::array kGlobals = std::to_array<GlobalRow>({
    {"document", "title", {"useDocumentTitle(title)", false}},
    {"document",
     "querySelector",
     {"a literal selector (`const x = document.querySelector(\".x\")`) resolved at compile time, "
      "or a `useRef` attached with `ref={r}`",
      false}},
    {"document", "querySelectorAll", {"a `useRef` attached with `ref={r}`", false}},
    {"document",
     "getElementById",
     {"a literal selector (`const x = document.querySelector(\".x\")`) resolved at compile time, "
      "or a `useRef` attached with `ref={r}`",
      false}},
    {"document",
     "addEventListener",
     {"useWindowEvent(name, handler) or useShortcut(keys, handler)", false}},
    {"document", "body", {"`className`, `style` or `useTheme` on a component", false}},
    {"document", "", {"a `useRef` for an element, `useDocumentTitle` for the title", false}},
    {"window",
     "addEventListener",
     {"useWindowEvent(name, handler) or useShortcut(keys, handler)", false}},
    {"window",
     "removeEventListener",
     {"useWindowEvent(name, handler): the listener is removed with the component", false}},
    {"window", "innerWidth", {"useBreakpoint() or useMediaQuery(query)", false}},
    {"window",
     "innerHeight",
     {"useMediaQuery(query), or useElementSize(ref) on a root element", false}},
    {"window", "matchMedia", {"useMediaQuery(query)", false}},
    {"window", "localStorage", {"useStorage(key, default) or useStorageJson(key, default)", false}},
    {"window",
     "sessionStorage",
     {"useStorage(key, default) or useStorageJson(key, default)", false}},
    {"window", "scrollTo", {"r.scrollIntoView() on a `useRef`", false}},
    {"window", "", {"useWindowEvent for events, useMediaQuery for sizes", false}},
    {"globalThis", "", {"the typed hooks of docs/specs/dom-substitutes-v1.md", true}},
    {"self", "", {"the typed hooks of docs/specs/dom-substitutes-v1.md", true}},
    {"localStorage", "", {"useStorage(key, default) or useStorageJson(key, default)", false}},
    {"sessionStorage", "", {"useStorage(key, default) or useStorageJson(key, default)", false}},
    {"navigator",
     "clipboard",
     {"useClipboard({ text }) to copy, useClipboardRead({ active }) to paste", false}},
    {"navigator", "", {"useClipboard for the clipboard, useMediaQuery for capabilities", false}},
    {"IntersectionObserver", "", {"useIntersection(ref)", false}},
    {"ResizeObserver", "", {"useElementSize(ref)", false}},
});

struct MemberRow {
    std::string_view member;
    Substitute substitute;
};

constexpr std::array kMembers = std::to_array<MemberRow>({
    {"querySelector",
     {"a literal selector (`const x = document.querySelector(\".x\")`) resolved at compile time, "
      "or a `useRef` attached with `ref={r}`",
      false}},
    {"querySelectorAll", {"a `useRef` attached with `ref={r}`", false}},
    {"getElementById",
     {"a literal selector (`const x = document.querySelector(\".x\")`) resolved at compile time, "
      "or a `useRef` attached with `ref={r}`",
      false}},
    {"getElementsByClassName", {"a `useRef` attached with `ref={r}`", false}},
    {"getElementsByTagName", {"a `useRef` attached with `ref={r}`", false}},
    {"closest",
     {"`const x = r.closest(\".x\")` on a `useRef` resolved at compile time, or another `useRef`",
      false}},
    {"addEventListener", {"an `on...` prop, or useWindowEvent(name, handler)", false}},
    {"removeEventListener",
     {"useWindowEvent(name, handler): the listener is removed with the component", false}},
    {"dispatchEvent", {"a callback prop of the component", false}},
    {"innerHTML", {"JSX children; there is no HTML string", false}},
    {"outerHTML", {"JSX children; there is no HTML string", false}},
    {"insertAdjacentHTML", {"JSX children; there is no HTML string", false}},
    {"getBoundingClientRect", {"useElementSize(ref)", false}},
    {"offsetWidth", {"useElementSize(ref)", false}},
    {"offsetHeight", {"useElementSize(ref)", false}},
    {"clientWidth", {"useElementSize(ref)", false}},
    {"clientHeight", {"useElementSize(ref)", false}},
    {"scrollIntoView", {"r.scrollIntoView() on a `useRef`", false}},
    {"classList", {"`className` bound to state", false}},
});

// Reported by the parser with their own code (ADR-090).
bool is_timing(std::string_view name) {
    return name == "requestAnimationFrame" || name == "cancelAnimationFrame" ||
           name == "requestIdleCallback";
}

class Checker {
public:
    Checker(DiagnosticSink& sink, const std::set<std::string>& declared,
            const std::set<std::string>& refs)
        : sink_(sink),
          declared_(declared),
          refs_(refs) {}

    bool failed() const {
        return failed_;
    }

    void expr(const Expr& e) {
        if (e.kind == ExprKind::Arrow) {
            const std::size_t mark = shadowed_.size();
            shadowed_.insert(shadowed_.end(), e.params.begin(), e.params.end());
            children(e);
            shadowed_.resize(mark);
            return;
        }
        if (e.kind == ExprKind::Const) {
            shadowed_.push_back(
                e.text); // a handler-body local stays visible to the end of the arrow
        }
        if ((e.kind == ExprKind::Member || e.kind == ExprKind::OptionalMember) &&
            !e.operands.empty() && e.operands[0]) {
            const Expr& object = *e.operands[0];
            if (object.kind == ExprKind::Identifier && is_global(object.text)) {
                if (!is_timing(e.text)) {
                    report_global(object.text, e.text, e.span);
                }
                return;
            }
            // `r.scrollIntoView()` on a `useRef` is the substitute itself (ADR-110), not the DOM
            // method.
            const bool ref_call = e.text == "scrollIntoView" &&
                                  object.kind == ExprKind::Identifier &&
                                  refs_.contains(object.text);
            if (const Substitute* row = ref_call ? nullptr : member_substitute(e.text)) {
                report("`." + e.text + "`", *row, e.span);
            }
            // `r.current` on a `useRef` (issue #1527, ADR-110): the ref IS the node, so there is
            // no `.current` to read. The React habit is rejected by name, pointing at the direct
            // ref ops, instead of passing silently into lowering's generic member rules. A
            // shadowed name (a handler parameter or body local with the same spelling) is an
            // ordinary value and keeps its meaning.
            if (e.text == "current" && object.kind == ExprKind::Identifier &&
                refs_.contains(object.text) &&
                std::ranges::find(shadowed_, object.text) == shadowed_.end()) {
                failed_ = true;
                sink_.error(kDom,
                            "`" + object.text +
                                "` is a `useRef` and has no `.current`: the ref is the node itself "
                                "(ADR-110)",
                            e.span,
                            "call the ref op directly: `" + object.text + ".focus()`, `" +
                                object.text + ".blur()`, `" + object.text +
                                ".scrollIntoView()` or `" + object.text + ".scrollTo(x, y)`");
            }
        } else if (e.kind == ExprKind::Identifier && is_global(e.text)) {
            report_global(e.text, {}, e.span);
            return;
        }
        children(e);
    }

    void jsx(const JsxNode& node) {
        for (const JsxAttribute& attribute : node.attributes) {
            if (attribute.expr) {
                expr(*attribute.expr);
            }
        }
        for (const JsxPtr& child : node.children) {
            if (child) {
                jsx(*child);
            }
        }
        if (node.expr) {
            expr(*node.expr);
        }
    }

private:
    bool is_global(const std::string& name) const {
        const bool known =
            std::ranges::any_of(kGlobals, [&](const GlobalRow& row) { return row.global == name; });
        return known && !declared_.contains(name) &&
               std::ranges::find(shadowed_, name) == shadowed_.end();
    }

    void children(const Expr& e) {
        for (const ExprPtr& operand : e.operands) {
            if (operand) {
                expr(*operand);
            }
        }
        for (const ObjectProperty& property : e.properties) {
            if (property.value) {
                expr(*property.value);
            }
        }
        if (e.spread_base) {
            expr(*e.spread_base);
        }
        for (const ExprPtr& part : e.spread_parts) {
            if (part) {
                expr(*part);
            }
        }
        if (e.jsx) {
            jsx(*e.jsx);
        }
    }

    void report_global(const std::string& global, const std::string& member, Span span) {
        const Substitute* row = global_substitute(global, member);
        if (row == nullptr) {
            return;
        }
        report("`" + global + (member.empty() ? "" : "." + member) + "`", *row, span);
    }

    void report(const std::string& what, const Substitute& row, Span span) {
        failed_ = true;
        sink_.error(
            kDom, what + " is not available: Tessera has no DOM or browser globals (ADR-110)", span,
            "use " + std::string(row.replacement) +
                (row.planned ? " (planned, docs/specs/dom-substitutes-v1.md section 3)"
                             : " (docs/specs/dom-substitutes-v1.md section 3)"));
    }

    DiagnosticSink& sink_;
    const std::set<std::string>& declared_;
    const std::set<std::string>& refs_;
    std::vector<std::string> shadowed_;
    bool failed_ = false;
};

std::set<std::string> declared_names(const Module& module, const ModuleItem& item) {
    std::set<std::string> names;
    for (const ModuleItem& other : module.items) {
        if (other.kind == ItemKind::Import) {
            for (const ImportName& name : other.names) {
                names.emplace(name.local());
            }
        } else if (!other.name.empty()) {
            names.insert(other.name);
        }
    }
    if (!item.props_name.empty()) {
        names.insert(item.props_name);
    }
    for (const PropBinding& binding : item.props_bindings) {
        names.insert(binding.name);
    }
    for (const HelperParam& param : item.helper_params) {
        names.insert(param.name);
    }
    for (const CustomHookParam& param : item.hook_params) {
        names.insert(param.name);
    }
    for (const Statement& statement : item.body) {
        names.insert(statement.names.begin(), statement.names.end());
        for (const PatternBinding& binding : statement.object_pattern) {
            names.insert(binding.local);
        }
    }
    return names;
}

} // namespace

const Substitute* global_substitute(std::string_view name, std::string_view member) noexcept {
    const Substitute* fallback = nullptr;
    for (const GlobalRow& row : kGlobals) {
        if (row.global != name) {
            continue;
        }
        if (row.member == member && !member.empty()) {
            return &row.substitute;
        }
        if (row.member.empty()) {
            fallback = &row.substitute;
        }
    }
    return fallback;
}

const Substitute* member_substitute(std::string_view member) noexcept {
    for (const MemberRow& row : kMembers) {
        if (row.member == member) {
            return &row.substitute;
        }
    }
    return nullptr;
}

void reject_dom_access(Module& module, DiagnosticSink& sink) {
    for (ModuleItem& item : module.items) {
        const bool code = item.kind == ItemKind::Component || item.kind == ItemKind::Hook ||
                          item.kind == ItemKind::Helper || item.kind == ItemKind::Const;
        if (!code || !item.valid) {
            continue;
        }
        const std::set<std::string> declared = declared_names(module, item);
        std::set<std::string> refs;
        for (const Statement& statement : item.body) {
            if (statement.init != nullptr && statement.init->kind == ExprKind::Call &&
                !statement.init->operands.empty() &&
                statement.init->operands[0]->kind == ExprKind::Identifier &&
                statement.init->operands[0]->text == "useRef") {
                refs.insert(statement.names.begin(), statement.names.end());
            }
        }
        Checker checker(sink, declared, refs);
        for (const Statement& statement : item.body) {
            if (statement.init) {
                checker.expr(*statement.init);
            }
        }
        if (item.init) {
            checker.expr(*item.init);
        }
        if (item.hook_return) {
            checker.expr(*item.hook_return);
        }
        if (item.returned) {
            checker.jsx(*item.returned);
        }
        if (checker.failed()) {
            item.valid = false;
        }
    }
}

namespace {

// `useDocumentTitle(title)` is the spec's spelling; the behavior hook takes an options object, so a
// bare value becomes `{ title: value }`. An object literal is left alone (the long form).
void rewrite_document_title(Module& module, DiagnosticSink& sink) {
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component && item.kind != ItemKind::Hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            Expr* call = statement.init.get();
            if (call == nullptr || call->kind != ExprKind::Call || call->operands.empty() ||
                call->operands[0]->kind != ExprKind::Identifier ||
                call->operands[0]->text != "useDocumentTitle") {
                continue;
            }
            if (call->operands.size() != 2) {
                sink.error("TESSERA_REACT_HOOK_ARG", "`useDocumentTitle` takes the title",
                           call->span, "write `useDocumentTitle(title);`");
                item.valid = false;
                continue;
            }
            if (call->operands[1]->kind == ExprKind::Object) {
                continue;
            }
            auto options = std::make_unique<Expr>();
            options->kind = ExprKind::Object;
            options->span = call->span;
            options->height = 2;
            options->properties.push_back(
                {"title", false, call->span, std::move(call->operands[1])});
            call->operands[1] = std::move(options);
        }
    }
}

// `useWindowEvent("resize", handler)` is the spec's spelling; the behavior hook takes an options
// object, so the two arguments become `{ name, onEvent }`. An object literal is the long form.
void rewrite_window_event(Module& module, DiagnosticSink& sink) {
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component && item.kind != ItemKind::Hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            Expr* call = statement.init.get();
            if (call == nullptr || call->kind != ExprKind::Call || call->operands.empty() ||
                call->operands[0]->kind != ExprKind::Identifier ||
                call->operands[0]->text != "useWindowEvent") {
                continue;
            }
            if (call->operands.size() == 2 && call->operands[1]->kind == ExprKind::Object) {
                continue;
            }
            if (call->operands.size() != 3) {
                sink.error("TESSERA_REACT_HOOK_ARG",
                           "`useWindowEvent` takes the event name and a handler", call->span,
                           "write `useWindowEvent(\"resize\", onResize);`");
                item.valid = false;
                continue;
            }
            auto options = std::make_unique<Expr>();
            options->kind = ExprKind::Object;
            options->span = call->span;
            options->height = 2;
            options->properties.push_back(
                {"name", false, call->span, std::move(call->operands[1])});
            options->properties.push_back(
                {"onEvent", false, call->span, std::move(call->operands[2])});
            call->operands.resize(1);
            call->operands.push_back(std::move(options));
        }
    }
}

} // namespace

void rewrite_shortcuts(Module& module, DiagnosticSink& sink) {
    rewrite_document_title(module, sink);
    rewrite_window_event(module, sink);
    constexpr std::string_view kShortcut = "useShortcut";
    constexpr std::string_view kHotkeys = "useHotkeys";
    bool rewrote = false;
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component && item.kind != ItemKind::Hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            Expr* call = statement.init.get();
            if (call == nullptr || call->kind != ExprKind::Call || call->operands.empty() ||
                call->operands[0]->kind != ExprKind::Identifier ||
                call->operands[0]->text != kShortcut) {
                continue;
            }
            if (call->operands.size() != 3) {
                sink.error("TESSERA_REACT_HOOK_ARG",
                           "`useShortcut` takes the key chords and a handler", call->span,
                           "write `useShortcut(\"ctrl+s\", save);`");
                item.valid = false;
                continue;
            }
            auto options = std::make_unique<Expr>();
            options->kind = ExprKind::Object;
            options->span = call->span;
            options->height = 2;
            options->properties.push_back(
                {"chords", false, call->span, std::move(call->operands[1])});
            options->properties.push_back(
                {"onTrigger", false, call->span, std::move(call->operands[2])});
            call->operands.resize(1);
            call->operands[0]->text = std::string(kHotkeys);
            call->operands.push_back(std::move(options));
            rewrote = true;
        }
    }
    if (!rewrote) {
        return;
    }
    // The import binds the alias, not the hook the call became: rename it, or drop it when the
    // module already imports `useHotkeys`.
    const bool has_hotkeys = std::ranges::any_of(module.items, [&](const ModuleItem& item) {
        return item.kind == ItemKind::Import &&
               std::ranges::any_of(item.names, [&](const ImportName& name) {
                   return name.name == kHotkeys && name.local() == kHotkeys;
               });
    });
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Import) {
            continue;
        }
        if (has_hotkeys) {
            std::erase_if(item.names,
                          [&](const ImportName& name) { return name.name == kShortcut; });
            continue;
        }
        for (ImportName& name : item.names) {
            if (name.name == kShortcut) {
                name.name = std::string(kHotkeys);
                name.local_name.clear();
            }
        }
    }
}

} // namespace tessera::compiler::jsx::dom
