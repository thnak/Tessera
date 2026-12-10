// SPDX-License-Identifier: MIT

#include "tessera/stage/catalog.hpp"

#include <array>

namespace tessera::stage {

namespace {

using enum PropType;

constexpr double kBig = 1.0e6;

// Props every object element accepts (design 3.1: the Object3D mapping).
#define STAGE_OBJECT_PROPS                                                                         \
    PropSpec{"position", vec3, -kBig, kBig, "0,0,0", Tier::poster, {}, false},                     \
        PropSpec{"rotation", vec3, -kBig, kBig, "0,0,0", Tier::poster, {}, false},                 \
        PropSpec{"quaternion", quaternion, -1.0, 1.0, "0,0,0,1", Tier::poster, {}, false},         \
        PropSpec{"scale", vec3, -kBig, kBig, "1,1,1", Tier::poster, {}, false},                    \
        PropSpec{"visible", boolean, 0, 1, "true", Tier::poster, {}, false},                       \
        PropSpec{"name", text, 0, 64, "", Tier::poster, {}, false}, PropSpec {                     \
        "label", text, 0, 128, "", Tier::poster, {}, false                                         \
    }

constexpr std::array kStageProps{
    PropSpec{"alt", text, 1, 512, "", Tier::poster, {}, true},
    PropSpec{"description", text, 0, 2048, "", Tier::poster, {}, false},
    PropSpec{"minTier", tier, 0, 3, "poster", Tier::poster, {}, false},
    PropSpec{"maxTier", tier, 0, 3, "high", Tier::poster, {}, false},
    PropSpec{"preferredTier", tier, 0, 3, "high", Tier::poster, {}, false},
    PropSpec{"background", color, 0, 0, "#000000", Tier::poster, {}, false},
};
constexpr std::array kGroupProps{STAGE_OBJECT_PROPS};
constexpr std::array kMeshProps{STAGE_OBJECT_PROPS};
constexpr std::array kBoxProps{
    PropSpec{"size", vec3, 0.0001, 10000, "1,1,1", Tier::poster, {}, false}};
constexpr std::array kSphereProps{
    PropSpec{"radius", number, 0.0001, 10000, "0.5", Tier::poster, {}, false}};
constexpr std::array kPlaneProps{
    PropSpec{"size", vec2, 0.0001, 10000, "1,1", Tier::poster, {}, false}};
constexpr std::array kBasicProps{
    PropSpec{"color", color, 0, 0, "#ffffff", Tier::poster, {}, false}};
constexpr std::array kStandardProps{
    PropSpec{"color", color, 0, 0, "#ffffff", Tier::poster, {}, false},
    PropSpec{"metalness", number, 0, 1, "0", Tier::standard, {}, false},
    PropSpec{"roughness", number, 0, 1, "1", Tier::standard, {}, false},
};
constexpr std::array kAmbientProps{
    STAGE_OBJECT_PROPS,
    PropSpec{"color", color, 0, 0, "#ffffff", Tier::low, {}, false},
    PropSpec{"intensity", number, 0, 1000, "1", Tier::low, {}, false},
};
constexpr std::array kHemisphereProps{
    STAGE_OBJECT_PROPS,
    PropSpec{"sky", color, 0, 0, "#ffffff", Tier::low, {}, false},
    PropSpec{"ground", color, 0, 0, "#000000", Tier::low, {}, false},
    PropSpec{"intensity", number, 0, 1000, "1", Tier::low, {}, false},
};
constexpr std::array kDirectionalProps{
    STAGE_OBJECT_PROPS,
    PropSpec{"color", color, 0, 0, "#ffffff", Tier::low, {}, false},
    PropSpec{"intensity", number, 0, 1000, "1", Tier::low, {}, false},
};
constexpr std::array kCameraProps{
    PropSpec{"position", vec3, -kBig, kBig, "0,0,5", Tier::poster, {}, false},
    PropSpec{"target", vec3, -kBig, kBig, "0,0,0", Tier::poster, {}, false},
    PropSpec{"fov", number, 1, 179, "50", Tier::poster, {}, false},
    PropSpec{"near", number, 0.0001, 1000000, "0.1", Tier::poster, {}, false},
    PropSpec{"far", number, 0.001, 1000000, "100", Tier::poster, {}, false},
};
constexpr std::array kGateProps{
    PropSpec{"min", tier, 0, 3, "poster", Tier::poster, {}, false},
    PropSpec{"max", tier, 0, 3, "high", Tier::poster, {}, false},
};

constexpr std::array kElements{
    ElementSpec{"Stage", ElementRole::root, kStageProps, "*object,TierGate", "none"},
    ElementSpec{"Group", ElementRole::object, kGroupProps, "*object,TierGate", "node"},
    ElementSpec{"Mesh", ElementRole::object, kMeshProps,
                "BoxGeometry,SphereGeometry,PlaneGeometry,BasicMaterial,LambertMaterial,"
                "StandardMaterial,TierGate",
                "node"},
    ElementSpec{"BoxGeometry", ElementRole::geometry, kBoxProps, "", "triangles"},
    ElementSpec{"SphereGeometry", ElementRole::geometry, kSphereProps, "", "triangles"},
    ElementSpec{"PlaneGeometry", ElementRole::geometry, kPlaneProps, "", "triangles"},
    ElementSpec{"BasicMaterial", ElementRole::material, kBasicProps, "", "none"},
    ElementSpec{"LambertMaterial", ElementRole::material, kBasicProps, "", "none"},
    ElementSpec{"StandardMaterial", ElementRole::material, kStandardProps, "", "none"},
    ElementSpec{"AmbientLight", ElementRole::light, kAmbientProps, "", "light"},
    ElementSpec{"HemisphereLight", ElementRole::light, kHemisphereProps, "", "light"},
    ElementSpec{"DirectionalLight", ElementRole::light, kDirectionalProps, "", "light"},
    ElementSpec{"PointLight", ElementRole::light, kDirectionalProps, "", "light"},
    ElementSpec{"PerspectiveCamera", ElementRole::camera, kCameraProps, "", "none"},
    ElementSpec{"TierGate", ElementRole::gate, kGateProps,
                "*object,TierGate,BoxGeometry,SphereGeometry,PlaneGeometry,BasicMaterial,"
                "LambertMaterial,StandardMaterial",
                "none"},
};

#undef STAGE_OBJECT_PROPS

} // namespace

std::span<const ElementSpec> catalog_elements() noexcept {
    return kElements;
}

} // namespace tessera::stage
