// SPDX-License-Identifier: MIT

#include "builder_internal.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/stage/builder.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tier0_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::stage {

namespace {

// Per-Mesh bookkeeping while its children are walked.
struct MeshState {
    bool has_geometry = false;
    bool has_material = false;
};

struct Ctx {
    const ElementSpec* spec = nullptr;
    Handle handle{}; // invalid means "under the scene root" (and in a dry run, nothing)
    std::string path;
    MeshState* mesh = nullptr;
};

class Walker {
public:
    Walker(StageScene* scene, const BuildOptions& options, BuildResult& result)
        : scene_(scene),
          options_(options),
          result_(result) {}

    void run(const ElementNode& root) {
        const ElementSpec* spec = find_element(root.element);
        if (spec == nullptr || spec->role != ElementRole::root) {
            diag("stage.bad_root",
                 "the root of a Stage must be a Stage element, not '" + root.element + "'",
                 root.element);
            return;
        }
        check_props(*spec, root, "Stage");
        stage_props(root);
        Ctx ctx{spec, {}, "Stage", nullptr};
        children(root.children, ctx);
    }

private:
    void diag(std::string code, std::string message, std::string path) {
        result_.diagnostics.push_back({std::move(code), std::move(message), std::move(path)});
    }

    static const PropValue* get(const ElementNode& node, std::string_view name) {
        for (const ElementProp& p : node.props) {
            if (p.name == name) {
                return &p.value;
            }
        }
        return nullptr;
    }

    static std::string value_problem(const PropSpec& spec, const PropValue& v) {
        return prop_value_problem(spec, v);
    }

    void check_frame(const ElementSpec& spec, const PropSpec& ps, const ElementNode& node,
                     const ElementProp& p, const std::string& path) {
        const std::string why = frame_prop_problem(spec, ps, p);
        if (!why.empty()) {
            diag(why.starts_with("shape:")    ? "stage.frame_shape"
                 : why.starts_with("target:") ? "stage.frame_target"
                                              : "stage.frame_expr",
                 "prop '" + p.name + "' of <" + node.element +
                     ">: " + why.substr(why.find(':') + 1),
                 path);
        }
    }

    void bind_frame(const ElementSpec& spec, const ElementNode& node, Handle h,
                    const std::string& path) {
        if (scene_ == nullptr) {
            return;
        }
        for (const ElementProp& p : node.props) {
            const PropSpec* ps = find_prop(spec, p.name);
            if (!p.frame.empty() && ps != nullptr) {
                FrameBinding b;
                if (make_frame_binding(spec, *ps, p, h, path, b)) {
                    result_.frame_bindings.push_back(std::move(b));
                }
            }
        }
    }

    void check_props(const ElementSpec& spec, const ElementNode& node, const std::string& path) {
        for (std::size_t i = 0; i < node.props.size(); ++i) {
            const ElementProp& p = node.props[i];
            const PropSpec* ps = find_prop(spec, p.name);
            if (ps == nullptr) {
                diag("stage.unknown_prop", "<" + node.element + "> has no prop '" + p.name + "'",
                     path);
                continue;
            }
            if (!p.frame.empty()) {
                check_frame(spec, *ps, node, p, path);
            }
            for (std::size_t j = 0; j < i; ++j) {
                if (node.props[j].name == p.name) {
                    diag("stage.duplicate_prop", "prop '" + p.name + "' is set twice", path);
                }
            }
            const std::string why = value_problem(*ps, p.value);
            if (!why.empty()) {
                diag(ps->type == PropType::number || ps->type == PropType::vec2 ||
                             ps->type == PropType::vec3 || ps->type == PropType::vec4
                         ? "stage.bad_range"
                         : "stage.bad_value",
                     "prop '" + p.name + "' of <" + node.element + ">: " + why, path);
            }
        }
        for (const PropSpec& ps : spec.props) {
            if (ps.required && get(node, ps.name) == nullptr) {
                diag(ps.name == "alt" ? "stage.missing_alt" : "stage.missing_prop",
                     "<" + node.element + "> requires '" + std::string(ps.name) + "'", path);
            }
        }
    }

    static Tier tier_of(const PropValue& v) {
        Tier t = Tier::poster;
        if (v.is_text) {
            (void)parse_tier(v.text, t);
        } else {
            t = static_cast<Tier>(static_cast<int>(v.numbers[0]));
        }
        return t;
    }

    void stage_props(const ElementNode& root) {
        StageDeclaration& d = result_.declaration;
        if (const PropValue* alt = get(root, "alt"); alt != nullptr && alt->is_text) {
            if (blank(alt->text)) {
                diag("stage.missing_alt", "the alt text of a Stage must not be empty", "Stage");
            }
            d.alt = alt->text;
        }
        if (const PropValue* v = get(root, "description"); v != nullptr && v->is_text) {
            d.description = v->text;
        }
        bool tiers_ok = true;
        for (const char* name : {"minTier", "maxTier", "preferredTier"}) {
            const PropValue* v = get(root, name);
            tiers_ok =
                tiers_ok && (v == nullptr ||
                             value_problem(*find_prop(*find_element("Stage"), name), *v).empty());
        }
        if (tiers_ok) {
            if (const PropValue* v = get(root, "minTier")) {
                d.tiers.min_tier = tier_of(*v);
            }
            if (const PropValue* v = get(root, "maxTier")) {
                d.tiers.max_tier = tier_of(*v);
            }
            if (const PropValue* v = get(root, "preferredTier")) {
                d.tiers.preferred = tier_of(*v);
            }
            if (d.tiers.min_tier > d.tiers.max_tier) {
                diag("stage.tier_range", "minTier is above maxTier", "Stage");
            }
        }
        if (const PropValue* bg = get(root, "background");
            bg != nullptr && bg->is_text && scene_ != nullptr) {
            const auto c = ui::style::parse_color(bg->text);
            if (c.ok) {
                scene_->set_background({srgb_to_working(c.color.r), srgb_to_working(c.color.g),
                                        srgb_to_working(c.color.b), c.color.a});
            }
        }
    }

    bool count_node(const std::string& path) {
        ++result_.nodes;
        if (options_.max_nodes != 0 && result_.nodes > options_.max_nodes) {
            if (!node_budget_reported_) {
                diag("stage.budget_nodes",
                     "the Stage exceeds its node budget of " + std::to_string(options_.max_nodes),
                     path);
                node_budget_reported_ = true;
            }
            return false;
        }
        return true;
    }

    void children(const std::vector<ElementNode>& nodes, const Ctx& ctx) {
        std::vector<std::pair<std::string, std::size_t>>
            seen; // per element id, how many siblings so far
        for (const ElementNode& n : nodes) {
            std::size_t index = 0;
            auto it = std::find_if(seen.begin(), seen.end(),
                                   [&](const auto& s) { return s.first == n.element; });
            if (it == seen.end()) {
                seen.emplace_back(n.element, 1);
            } else {
                index = it->second++;
            }
            element(n, ctx, ctx.path + "/" + n.element + "[" + std::to_string(index) + "]");
        }
    }

    void element(const ElementNode& node, const Ctx& ctx, const std::string& path) {
        const ElementSpec* spec = find_element(node.element);
        if (spec == nullptr) {
            diag("stage.unknown_element", "unknown Stage element <" + node.element + ">", path);
            return;
        }
        if (!child_allowed(*ctx.spec, *spec)) {
            diag("stage.bad_child",
                 "<" + node.element + "> is not allowed inside <" + std::string(ctx.spec->id) + ">",
                 path);
            return;
        }
        check_props(*spec, node, path);
        switch (spec->role) {
        case ElementRole::root:
            break; // child_allowed never admits a nested Stage
        case ElementRole::gate:
            gate(node, ctx);
            break;
        case ElementRole::geometry:
            geometry(node, ctx, path);
            break;
        case ElementRole::material:
            material(node, ctx, path);
            break;
        case ElementRole::camera:
            camera(node, path);
            break;
        case ElementRole::light:
            light(node, *spec, ctx, path);
            break;
        case ElementRole::object:
            object(node, *spec, ctx, path);
            break;
        }
    }

    void gate(const ElementNode& node, const Ctx& ctx) {
        Tier lo = Tier::poster;
        Tier hi = Tier::high;
        if (const PropValue* v = get(node, "min");
            v != nullptr &&
            value_problem(*find_prop(*find_element("TierGate"), "min"), *v).empty()) {
            lo = tier_of(*v);
        }
        if (const PropValue* v = get(node, "max");
            v != nullptr &&
            value_problem(*find_prop(*find_element("TierGate"), "max"), *v).empty()) {
            hi = tier_of(*v);
        }
        if (lo > hi) {
            diag("stage.tier_range", "TierGate min is above max", ctx.path + "/TierGate");
            return;
        }
        if (options_.tier < lo || options_.tier > hi) {
            ++result_.gated_out;
            return;
        }
        // The gate is transparent: its children belong to the enclosing element.
        children(node.children, ctx);
    }

    void common(const ElementNode& node, Handle h) {
        if (scene_ == nullptr) {
            return;
        }
        for (const ElementProp& p : node.props) {
            const auto& n = p.value.numbers;
            if (p.name == "position") {
                scene_->set(h, Field::position,
                            FieldValue::vec3(float(n[0]), float(n[1]), float(n[2])));
            } else if (p.name == "rotation") {
                scene_->set(h, Field::rotation,
                            FieldValue::vec3(float(n[0]), float(n[1]), float(n[2])));
            } else if (p.name == "quaternion") {
                scene_->set(h, Field::quaternion,
                            FieldValue::vec4(float(n[0]), float(n[1]), float(n[2]), float(n[3])));
            } else if (p.name == "scale") {
                scene_->set(h, Field::scale,
                            FieldValue::vec3(float(n[0]), float(n[1]), float(n[2])));
            } else if (p.name == "visible") {
                scene_->set(h, Field::visible, FieldValue::integer(n[0] != 0.0 ? 1U : 0U));
            } else if (p.name == "name") {
                scene_->set_name(h, p.value.text);
            } else if (p.name == "label") {
                result_.labels.emplace_back(h, p.value.text);
            }
        }
    }

    void object(const ElementNode& node, const ElementSpec& spec, const Ctx& ctx,
                const std::string& path) {
        if (get(node, "rotation") != nullptr && get(node, "quaternion") != nullptr) {
            diag("stage.rotation_conflict", "set either rotation or quaternion, not both", path);
        }
        if (!count_node(path)) {
            return;
        }
        Handle h{};
        if (scene_ != nullptr) {
            h = scene_->create(spec.id == "Mesh" ? Kind::mesh : Kind::group, ctx.handle);
        }
        common(node, h);
        bind_frame(spec, node, h, path);
        MeshState mesh;
        Ctx inner{&spec, h, path, spec.id == "Mesh" ? &mesh : nullptr};
        children(node.children, inner);
        if (spec.id == "Mesh" && !mesh.has_geometry) {
            diag("stage.mesh_needs_geometry", "<Mesh> needs a geometry child", path);
        }
    }

    void geometry(const ElementNode& node, const Ctx& ctx, const std::string& path) {
        if (ctx.mesh == nullptr) {
            diag("stage.bad_child", "<" + node.element + "> is only allowed inside <Mesh>", path);
            return;
        }
        if (ctx.mesh->has_geometry) {
            diag("stage.duplicate_child", "a <Mesh> takes one geometry", path);
            return;
        }
        ctx.mesh->has_geometry = true;
        GeometryKind kind = GeometryKind::box;
        std::array<float, 3> size{1.0F, 1.0F, 1.0F};
        if (node.element == "SphereGeometry") {
            kind = GeometryKind::sphere;
            size = {0.5F, 0.0F, 0.0F};
            if (const PropValue* v = get(node, "radius"); v != nullptr && !v->numbers.empty()) {
                size[0] = float(v->numbers[0]);
            }
        } else if (node.element == "PlaneGeometry") {
            kind = GeometryKind::plane;
            if (const PropValue* v = get(node, "size"); v != nullptr && v->numbers.size() == 2) {
                size = {float(v->numbers[0]), float(v->numbers[1]), 0.0F};
            }
        } else if (const PropValue* v = get(node, "size"); v != nullptr && v->numbers.size() == 3) {
            size = {float(v->numbers[0]), float(v->numbers[1]), float(v->numbers[2])};
        }
        result_.triangles += detail::triangle_count(kind);
        if (options_.max_triangles != 0 && result_.triangles > options_.max_triangles &&
            !triangle_budget_reported_) {
            diag("stage.budget_triangles",
                 "the Stage exceeds its triangle budget of " +
                     std::to_string(options_.max_triangles),
                 path);
            triangle_budget_reported_ = true;
        }
        if (scene_ != nullptr) {
            scene_->set(ctx.handle, Field::geometry_kind,
                        FieldValue::integer(static_cast<std::uint32_t>(kind)));
            scene_->set(ctx.handle, Field::geometry_size,
                        FieldValue::vec3(size[0], size[1], size[2]));
        }
    }

    static std::array<float, 4> working_color(const PropValue& v) {
        const auto c = ui::style::parse_color(v.text);
        return {srgb_to_working(c.color.r), srgb_to_working(c.color.g), srgb_to_working(c.color.b),
                c.color.a};
    }

    void material(const ElementNode& node, const Ctx& ctx, const std::string& path) {
        if (ctx.mesh == nullptr) {
            diag("stage.bad_child", "<" + node.element + "> is only allowed inside <Mesh>", path);
            return;
        }
        if (ctx.mesh->has_material) {
            diag("stage.duplicate_child", "a <Mesh> takes one material", path);
            return;
        }
        ctx.mesh->has_material = true;
        if (scene_ == nullptr) {
            return;
        }
        if (const ElementSpec* spec = find_element(node.element)) {
            bind_frame(*spec, node, ctx.handle, path);
        }
        const MaterialKind kind = node.element == "BasicMaterial"     ? MaterialKind::basic
                                  : node.element == "LambertMaterial" ? MaterialKind::lambert
                                                                      : MaterialKind::standard;
        scene_->set(ctx.handle, Field::material_kind,
                    FieldValue::integer(static_cast<std::uint32_t>(kind)));
        for (const ElementProp& p : node.props) {
            if (p.name == "color") {
                const auto c = working_color(p.value);
                scene_->set(ctx.handle, Field::color, FieldValue::vec4(c[0], c[1], c[2], c[3]));
            } else if (p.name == "metalness") {
                scene_->set(ctx.handle, Field::metalness,
                            FieldValue::scalar(float(p.value.numbers[0])));
            } else if (p.name == "roughness") {
                scene_->set(ctx.handle, Field::roughness,
                            FieldValue::scalar(float(p.value.numbers[0])));
            }
        }
    }

    void light(const ElementNode& node, const ElementSpec& spec, const Ctx& ctx,
               const std::string& path) {
        if (!count_node(path)) {
            return;
        }
        Handle h{};
        if (scene_ != nullptr) {
            h = scene_->create(Kind::light, ctx.handle);
            const LightKind kind = spec.id == "AmbientLight"      ? LightKind::ambient
                                   : spec.id == "HemisphereLight" ? LightKind::hemisphere
                                   : spec.id == "PointLight"      ? LightKind::point
                                                                  : LightKind::directional;
            scene_->set(h, Field::light_kind,
                        FieldValue::integer(static_cast<std::uint32_t>(kind)));
        }
        common(node, h);
        bind_frame(spec, node, h, path);
        if (scene_ == nullptr) {
            return;
        }
        for (const ElementProp& p : node.props) {
            if (p.name == "color" || p.name == "sky") {
                const auto c = working_color(p.value);
                scene_->set(h, Field::color, FieldValue::vec3(c[0], c[1], c[2]));
            } else if (p.name == "ground") {
                const auto c = working_color(p.value);
                scene_->set(h, Field::ground_color, FieldValue::vec3(c[0], c[1], c[2]));
            } else if (p.name == "intensity") {
                scene_->set(h, Field::intensity, FieldValue::scalar(float(p.value.numbers[0])));
            }
        }
        (void)ctx;
    }

    void camera(const ElementNode& node, const std::string& path) {
        if (camera_seen_) {
            diag("stage.duplicate_camera", "a Stage takes one camera", path);
            return;
        }
        camera_seen_ = true;
        Camera cam;
        for (const ElementProp& p : node.props) {
            const auto& n = p.value.numbers;
            if (p.name == "position" && n.size() == 3) {
                cam.position = {float(n[0]), float(n[1]), float(n[2])};
            } else if (p.name == "target" && n.size() == 3) {
                cam.target = {float(n[0]), float(n[1]), float(n[2])};
            } else if (p.name == "fov" && n.size() == 1) {
                cam.fov_y_degrees = float(n[0]);
            } else if (p.name == "near" && n.size() == 1) {
                cam.near_plane = float(n[0]);
            } else if (p.name == "far" && n.size() == 1) {
                cam.far_plane = float(n[0]);
            }
        }
        if (cam.near_plane >= cam.far_plane) {
            diag("stage.bad_range", "camera near must be below far", path);
        }
        if (scene_ != nullptr) {
            scene_->set_camera(cam);
        }
    }

    StageScene* scene_;
    const BuildOptions& options_;
    BuildResult& result_;
    bool camera_seen_ = false;
    bool node_budget_reported_ = false;
    bool triangle_budget_reported_ = false;
};

} // namespace

BuildResult build_stage(const ElementNode& root, StageScene& scene, const BuildOptions& options) {
    const diagnostics::TraceSpan trace_span(options.trace, "stage.build",
                                            diagnostics::TraceCategory::Stage);
    const ElementNode resolved = with_initial_values(root);
    BuildResult dry;
    Walker(nullptr, options, dry).run(resolved);
    if (!dry.diagnostics.empty()) {
        return dry;
    }
    BuildResult result;
    Walker(&scene, options, result).run(resolved);
    result.ok = result.diagnostics.empty();
    return result;
}

} // namespace tessera::stage
