// SPDX-License-Identifier: MIT

// Member definitions of generated `<CustomElement>` bindings (issue #1432 slices 3/6/7): prop bag
// builders from the manifest-typed JSX props, mount/update/unmount through `ElementSceneHost`,
// and the custom-event / generic-input sink dispatchers that convert payloads into generated
// records and call the resolved handler or binding member. Split from emit_custom_elements.cpp.

#include "emit_custom_elements.hpp"
#include "expr/emit_expr.hpp"

#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::string float_text(float value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    std::string text(buffer, result.ptr);
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find('E') == std::string::npos) {
        text += ".0";
    }
    text += 'f';
    return text;
}

std::string emit_expr_text(const ir::Expr& expr, const ir::Component& component,
                           const LocalBindings& locals, std::span<const ir::RecordType> records,
                           std::string& error) {
    const ExprEmission emitted = emit_expr(expr, component, locals, records);
    if (!emitted.error.empty()) {
        if (error.empty()) {
            error = emitted.error;
        }
        return {};
    }
    return emitted.text;
}

} // namespace

bool emit_custom_element_prop_setter(CppWriter& writer, const CustomElementPropValue& prop,
                                     const ir::Component& component, const LocalBindings& locals,
                                     std::span<const ir::RecordType> records, std::string& error) {
    if (prop.value == nullptr) {
        return true;
    }
    const ir::Expr& expr = *prop.value;
    const std::string name = literal_text(ir::LiteralValue{prop.name});
    if (prop.type == "bool" || prop.type == "int" || prop.type == "float" ||
        prop.type == "string") {
        const std::string value = emit_expr_text(expr, component, locals, records, error);
        if (!error.empty()) {
            return false;
        }
        if (prop.type == "bool") {
            writer.line("bag.set_bool(" + name + ", static_cast<bool>(" + value + "));");
        } else if (prop.type == "int") {
            writer.line("bag.set_int(" + name + ", static_cast<std::int64_t>(" + value + "));");
        } else if (prop.type == "float") {
            writer.line("bag.set_float(" + name + ", static_cast<double>(" + value + "));");
        } else {
            writer.line("bag.set_string(" + name + ", std::string(" + value + "));");
        }
        return true;
    }
    if (prop.type == "color") {
        if (const auto channels = custom_element_color_literal(expr); channels) {
            std::string text = "tessera::element::Vec4Value{";
            for (std::size_t i = 0; i < channels->size(); ++i) {
                text += i == 0 ? "" : ", ";
                text += float_text((*channels)[i]);
            }
            text += "}";
            writer.line("bag.set_color(" + name + ", " + text + ");");
            return true;
        }
        const std::string value = emit_expr_text(expr, component, locals, records, error);
        if (!error.empty()) {
            return false;
        }
        writer.line("bag.set_color(" + name + ", tessera_element_color(std::string_view(" + value +
                    ")));");
        return true;
    }
    if (prop.type == "vec2" || prop.type == "vec3" || prop.type == "vec4" || prop.type == "mat4") {
        const std::size_t count = prop.type == "vec2"   ? 2
                                  : prop.type == "vec3" ? 3
                                  : prop.type == "vec4" ? 4
                                                        : 16;
        const std::string alias =
            "tessera::element::Vec" + std::to_string(count == 16 ? 4 : count) + "Value";
        const std::string value = [&]() -> std::string {
            if (expr.kind != ir::ExprKind::Array) {
                return emit_expr_text(expr, component, locals, records, error);
            }
            if (expr.operands.size() != count) {
                fail(error, "prop `" + prop.name + "` is a " + prop.type +
                                " but its array literal has " +
                                std::to_string(expr.operands.size()) + " elements");
                return {};
            }
            std::string text = alias + "{";
            for (std::size_t i = 0; i < expr.operands.size(); ++i) {
                if (!expr.operands[i]) {
                    fail(error, "prop `" + prop.name + "` has a missing array element");
                    return {};
                }
                const std::string element =
                    emit_expr_text(*expr.operands[i], component, locals, records, error);
                if (!error.empty()) {
                    return {};
                }
                text += i == 0 ? "" : ", ";
                text += "static_cast<float>(" + element + ")";
            }
            text += "}";
            return text;
        }();
        if (!error.empty()) {
            return false;
        }
        const std::string setter = prop.type == "vec2"   ? "set_vec2"
                                   : prop.type == "vec3" ? "set_vec3"
                                   : prop.type == "vec4" ? "set_vec4"
                                                         : "set_mat4";
        if (prop.type == "mat4") {
            writer.line("bag.set_mat4(" + name + ", tessera::element::Mat4Value(" + value + "));");
        } else {
            writer.line("bag." + setter + "(" + name + ", tessera::element::Vec" +
                        std::to_string(count) + "Value(" + value + "));");
        }
        return true;
    }
    if (prop.type == "texture" || prop.type == "buffer" || prop.type == "node") {
        const std::string value = emit_expr_text(expr, component, locals, records, error);
        if (!error.empty()) {
            return false;
        }
        writer.line("bag.set_resource(" + name + ", static_cast<std::uint64_t>(" + value + "));");
        return true;
    }
    return fail(error,
                "prop `" + prop.name + "` has unsupported manifest type `" + prop.type + "`");
}

bool emit_custom_element_methods(CppWriter& writer, const ir::Component& component,
                                 const std::vector<CustomElementSite>& sites,
                                 const DynamicPlan& plan, const ir::IrModule& module,
                                 std::string& error) {
    if (sites.empty()) {
        return true;
    }
    const bool dynamic = custom_elements_have_dynamic(sites);
    // Prop bags: one builder per component-level site; list sites build theirs per item.
    for (const CustomElementSite& site : sites) {
        if (site.in_template) {
            continue;
        }
        writer.open("tessera::element::PropertyBag " + component.name + "::element_props_" +
                    std::to_string(site.ordinal) + "_()");
        writer.line("tessera::element::PropertyBag bag;");
        for (const CustomElementPropValue& prop : site.props) {
            if (!emit_custom_element_prop_setter(writer, prop, component, {}, module.types,
                                                 error)) {
                return false;
            }
        }
        writer.line("return bag;");
        writer.close("");
        writer.line("");
    }
    if (dynamic) {
        if (!emit_custom_element_dynamic_lifecycle(writer, component, sites, plan, module, error)) {
            return false;
        }
        return emit_custom_element_custom_dispatch(writer, component, sites, plan, module.types,
                                                   error) &&
               emit_custom_element_input_dispatch(writer, component, sites, plan, module.types,
                                                  error);
    }
    // Mounting: resolve each manifest id, register the node with its prop bag, install sinks first.
    writer.open("bool " + component.name +
                "::mount_elements("
                "tessera::element::ElementSceneHost& host, "
                "const tessera::element::ElementRegistry& registry, "
                "std::span<const tessera::element::ElementManifest> manifests, "
                "const tessera::element::FrameInfo& frame)");
    writer.line("if (element_host_ != nullptr) {");
    ++writer.indent;
    writer.line("return element_host_ == &host;");
    --writer.indent;
    writer.line("}");
    writer.line("element_host_ = &host;");
    writer.line("element_frame_ = frame;");
    writer.line("host.set_custom_event_sink([this](tessera::element::ElementSceneHost&, "
                "tessera::ui::Node& node, const tessera::element::EmittedEvent& event) {");
    ++writer.indent;
    writer.line("this->dispatch_custom_element_event(node, event);");
    --writer.indent;
    writer.line("});");
    writer.line("host.set_input_event_sink([this](tessera::element::ElementSceneHost&, "
                "tessera::ui::Node& node, const tessera::element::ElementEvent& event) {");
    ++writer.indent;
    writer.line("this->dispatch_input_event(node, event);");
    --writer.indent;
    writer.line("});");
    writer.line("bool ok = true;");
    for (const CustomElementSite& site : sites) {
        writer.line("if (" + site.node_field + " == nullptr) {");
        ++writer.indent;
        writer.line("ok = false;");
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        writer.line("const tessera::element::ElementManifest* manifest = nullptr;");
        writer.line("for (const tessera::element::ElementManifest& candidate : manifests) {");
        ++writer.indent;
        writer.line("if (candidate.id == " + literal_text(ir::LiteralValue{site.element_id}) +
                    ") {");
        ++writer.indent;
        writer.line("manifest = &candidate;");
        writer.line("break;");
        --writer.indent;
        writer.line("}");
        --writer.indent;
        writer.line("}");
        writer.line("if (manifest == nullptr) {");
        ++writer.indent;
        writer.line("ok = false;");
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        writer.line("if (!host.register_element(*" + site.node_field +
                    ", registry, *manifest, "
                    "element_props_" +
                    std::to_string(site.ordinal) + "_(), frame)) {");
        ++writer.indent;
        writer.line("ok = false;");
        --writer.indent;
        writer.line("} else if (!host.resize(*" + site.node_field + ", frame.scale)) {");
        ++writer.indent;
        writer.line("ok = false;");
        --writer.indent;
        writer.line("}");
        --writer.indent;
        writer.line("}");
        --writer.indent;
        writer.line("}");
    }
    writer.line("return ok;");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name +
                "::update_elements(const tessera::element::FrameInfo& frame)");
    writer.line("element_frame_ = frame;");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    for (const CustomElementSite& site : sites) {
        writer.line("if (" + site.node_field + " != nullptr) {");
        ++writer.indent;
        writer.line("(void)element_host_->update(*" + site.node_field + ", element_props_" +
                    std::to_string(site.ordinal) + "_(), frame);");
        writer.line("(void)element_host_->resize(*" + site.node_field + ", frame.scale);");
        --writer.indent;
        writer.line("}");
    }
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::unmount_elements()");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    for (const CustomElementSite& site : sites) {
        writer.line("if (" + site.node_field + " != nullptr) {");
        ++writer.indent;
        writer.line("(void)element_host_->detach(*" + site.node_field + ");");
        writer.line(site.node_field + " = nullptr;");
        --writer.indent;
        writer.line("}");
    }
    writer.line("element_host_->set_custom_event_sink({});");
    writer.line("element_host_->set_input_event_sink({});");
    writer.line("element_host_ = nullptr;");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::sync_elements()");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    for (const CustomElementSite& site : sites) {
        writer.line("if (" + site.node_field + " != nullptr) {");
        ++writer.indent;
        writer.line("(void)element_host_->update(*" + site.node_field + ", element_props_" +
                    std::to_string(site.ordinal) + "_(), element_frame_);");
        --writer.indent;
        writer.line("}");
    }
    writer.close("");
    writer.line("");
    return emit_custom_element_custom_dispatch(writer, component, sites, plan, module.types,
                                               error) &&
           emit_custom_element_input_dispatch(writer, component, sites, plan, module.types, error);
}

} // namespace tessera::compiler::codegen::internal
