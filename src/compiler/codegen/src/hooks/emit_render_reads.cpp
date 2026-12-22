// SPDX-License-Identifier: MIT

#include "emit_render_reads.hpp"

#include <algorithm>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr std::string_view kPropPrefix = "prop::";

class Collector {
public:
    explicit Collector(const ir::Component& component)
        : component_(component) {}

    void actions(std::span<const ir::Action> list) {
        for (const ir::Action& action : list) {
            expr(action.guard);
            expr(action.value);
            for (const ir::ExprPtr& arg : action.args) {
                expr(arg);
            }
            ir::for_each_child_list(
                action, [this](const std::vector<ir::Action>& child) { actions(child); });
        }
    }

    std::vector<ir::Param> take() {
        return std::move(reads_);
    }

private:
    void expr(const ir::ExprPtr& value) {
        if (!value) {
            return;
        }
        if (value->kind == ir::ExprKind::Ref || value->kind == ir::ExprKind::RecordUpdate) {
            read(std::string_view(value->id).substr(0, value->id.find('.')));
        }
        for (const ir::ExprPtr& operand : value->operands) {
            expr(operand);
        }
        for (const ir::TemplatePart& part : value->parts) {
            expr(part.expr);
        }
        for (const ir::RecordField& field : value->fields) {
            expr(field.value);
        }
    }

    void read(std::string_view id) {
        if (std::ranges::any_of(reads_, [&](const ir::Param& seen) { return seen.name == id; })) {
            return;
        }
        if (id.starts_with(kStatePrefix)) {
            for (const ir::State& state : component_.state) {
                if (state.id == id) {
                    reads_.push_back(ir::Param{state.id, state.type});
                }
            }
        } else if (id.starts_with(kPropPrefix)) {
            for (const ir::Prop& prop : component_.props) {
                if (prop.name == id.substr(kPropPrefix.size())) {
                    reads_.push_back(ir::Param{std::string(id), prop.type});
                }
            }
        }
    }

    const ir::Component& component_;
    std::vector<ir::Param> reads_;
};

} // namespace

std::vector<ir::Param> render_reads(std::span<const ir::Action> actions,
                                    const ir::Component& component) {
    Collector collector(component);
    collector.actions(actions);
    return collector.take();
}

bool is_render_read(const ir::Param& param) {
    return param.name.starts_with(kStatePrefix) || param.name.starts_with(kPropPrefix);
}

std::string render_copy_name(std::string_view id) {
    return "tessera_render_" + member_name(id);
}

std::string render_copy_params(std::span<const ir::Param> reads,
                               std::span<const ir::RecordType> records) {
    std::string params;
    for (const ir::Param& read : reads) {
        // The field of the same type was emitted before, so the type has a C++ form.
        params += ", " + cpp_type(read.type, records).value_or(read.type) + " " +
                  render_copy_name(read.name);
    }
    return params;
}

std::string render_copy_args(std::span<const ir::Param> reads) {
    std::string args;
    for (const ir::Param& read : reads) {
        args += ", " + member_name(read.name);
    }
    return args;
}

std::string render_copy_lines(std::span<const ir::Param> reads) {
    std::string lines;
    for (const ir::Param& read : reads) {
        lines +=
            "const auto " + render_copy_name(read.name) + " = " + member_name(read.name) + ";\n";
    }
    return lines;
}

} // namespace tessera::compiler::codegen::internal
