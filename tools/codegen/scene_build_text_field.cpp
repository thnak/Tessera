// SPDX-License-Identifier: MIT
//
// The rest of a `TextInput`/`TextArea` node once its value is evaluated (scene_build_walk.cpp): the
// `secure` flag, the painted payload and the record the session attaches an edit controller from.

#include "scene_build_internal.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/secure_mask.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {

bool Builder::finish_text_field(const ir::Node& node, ui::Node& scene, std::string value,
                                std::uint64_t automation_id, bool controlled) {
    bool secure = false;
    if (const auto found = node.props.find("secure");
        found != node.props.end() && found->second != nullptr) {
        evaluator_.reset_steps();
        const auto flag = evaluator_.evaluate(*found->second, *scope_);
        if (!flag) {
            result_.error = "secure: " + flag.error().code + ": " + flag.error().message;
            if (!tolerate()) {
                return false;
            }
            secure = true; // unknown is treated as secret
        } else {
            const bool* on = flag->as_bool();
            secure = on == nullptr || *on;
        }
    }
    ui::PaintData data;
    data.kind = ui::PaintKind::Text;
    data.text = secure ? ui::text::mask_secure_text(value) : value;
    scene.set_paint_data(std::move(data));
    if (!apply_rows(node, scene)) {
        return false;
    }
    if (automation_id != 0) {
        result_.text_fields.push_back({automation_id, node.kind == ir::NodeKind::TextArea,
                                       controlled, secure, std::move(value)});
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
