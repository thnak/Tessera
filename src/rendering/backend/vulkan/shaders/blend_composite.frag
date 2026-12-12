#version 450
// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` composite (Compositing 1 section 5, docs/design/gpu/offscreen-layers.md
// section 5.2g): one fullscreen pass that blends an isolated layer into the backdrop. The layer
// target is sampled in set 0 binding 0 (the primary sampled image every pipeline declares) and
// the backdrop copy in set 2 binding 0 (the second sampled set, RHI 1.27; set 1 is the
// storage-buffer set these pipelines also declare), both premultiplied. The colour is divided
// back to straight alpha, B(backdrop, source) is evaluated, and the isolated result
//   co = (1 - as') * Cb + (1 - ab) * Cs' + B(Cb, Cs'),  ao = as' + ab - as' * ab,  as' = as * opacity
// is written premultiplied with NO blending: the frame target already holds the backdrop, and the
// pass replaces it, so a fixed-factor blend would composite the result a second time. A backend
// without the second sampled set never creates this pipeline and the layer composites as
// `normal` instead.
//
// `mode` is the LayerBlendMode id (blend_mode.hpp): 0 = normal (source-over, the layer composite
// the glass program already runs), then the separable modes, then hue/saturation/color/luminosity
// (section 5.3: SetLum/SetSat over the spec's 0.3/0.59/0.11 luminosity). Mirrors
// `gpu::blend_pixels`/`composite_blend` exactly.

layout(set = 0, binding = 0) uniform sampler2D u_layer;
layout(set = 2, binding = 0) uniform sampler2D u_backdrop;

// The block below is the whole interface (16 bytes). The push-constant range is the batched2d
// block's size like glass_blur's, so a set bind recorded against one pipeline stays valid under
// the other.
layout(push_constant) uniform PushConstants {
    vec2 region_origin; // destination-space origin of the layer region
    vec2 region_size;   // destination-space size of the layer region
    float mode;         // LayerBlendMode id
    float opacity;      // group opacity, folded into the source alpha
} pc;

layout(location = 0) out vec4 out_color;

float lum(vec3 c) {
    return 0.3 * c.r + 0.59 * c.g + 0.11 * c.b;
}

float sat(vec3 c) {
    return max(max(c.r, c.g), c.b) - min(min(c.r, c.g), c.b);
}

vec3 clamp_luminance(vec3 c, float l) {
    float lo = min(min(c.r, c.g), c.b);
    if (lo < 0.0) {
        float k = l / (l - lo);
        c = vec3(l) + (c - vec3(l)) * k;
    }
    float hi = max(max(c.r, c.g), c.b);
    if (hi > 1.0) {
        float k = (1.0 - l) / max(hi - l, 1.0e-6);
        c = vec3(l) + (c - vec3(l)) * k;
    }
    return c;
}

vec3 set_sat(vec3 c, float s) {
    float l = lum(c);
    float mn = min(min(c.r, c.g), c.b);
    float mx = max(max(c.r, c.g), c.b);
    if (mx > mn) {
        c = vec3(l) + (c - vec3(l)) * s / (mx - mn);
    } else {
        c = vec3(l);
    }
    return clamp_luminance(c, l);
}

vec3 set_lum(vec3 c, float l) {
    return clamp_luminance(c + vec3(l - lum(c)), l);
}

float soft_light(float cb, float cs) {
    if (cs <= 0.25) {
        return cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb);
    }
    return cb + (2.0 * cs - 1.0) * (sqrt(cb) - cb);
}

vec3 blend_separable(vec3 cb, vec3 cs, int mode) {
    if (mode == 1) { // multiply
        return cb * cs;
    }
    if (mode == 2) { // screen
        return cb + cs - cb * cs;
    }
    if (mode == 3) { // overlay
        vec3 low = 2.0 * cb * cs;
        vec3 high = vec3(1.0) - 2.0 * (vec3(1.0) - cb) * (vec3(1.0) - cs);
        return mix(high, low, step(cb, vec3(0.5)));
    }
    if (mode == 4) { // darken
        return min(cb, cs);
    }
    if (mode == 5) { // lighten
        return max(cb, cs);
    }
    if (mode == 6) { // color-dodge
        return mix(vec3(1.0), min(vec3(1.0), cb / max(vec3(1.0) - cs, vec3(1.0e-6))),
                   step(cs, vec3(1.0 - 1.0e-6)));
    }
    if (mode == 7) { // color-burn
        return mix(vec3(0.0), max(vec3(0.0), vec3(1.0) - (vec3(1.0) - cb) / max(cs, vec3(1.0e-6))),
                   step(vec3(1.0e-6), cs));
    }
    if (mode == 8) { // hard-light
        vec3 low = 2.0 * cb * cs;
        vec3 high = vec3(1.0) - 2.0 * (vec3(1.0) - cb) * (vec3(1.0) - cs);
        return mix(high, low, step(cs, vec3(0.5)));
    }
    if (mode == 9) { // soft-light
        return vec3(soft_light(cb.r, cs.r), soft_light(cb.g, cs.g), soft_light(cb.b, cs.b));
    }
    if (mode == 10) { // difference
        return abs(cb - cs);
    }
    if (mode == 11) { // exclusion
        return cb + cs - 2.0 * cb * cs;
    }
    if (mode == 12) { // plus
        return min(cb + cs, vec3(1.0));
    }
    return cs;
}

void main() {
    vec2 uv = (gl_FragCoord.xy - pc.region_origin) / max(pc.region_size, vec2(1.0));
    vec4 layer = texture(u_layer, uv);
    vec4 backdrop = texture(u_backdrop, uv);

    float as = clamp(layer.a, 0.0, 1.0);
    float ab = clamp(backdrop.a, 0.0, 1.0);
    vec3 cs = as > 0.0 ? layer.rgb / as : vec3(0.0);
    vec3 cb = ab > 0.0 ? backdrop.rgb / ab : vec3(0.0);
    cs = clamp(cs, vec3(0.0), vec3(1.0));
    cb = clamp(cb, vec3(0.0), vec3(1.0));

    float source_alpha = as * pc.opacity;
    int mode = int(pc.mode + 0.5);
    vec3 blended;
    if (mode == 13) { // hue
        blended = set_lum(set_sat(cs, sat(cb)), lum(cb));
    } else if (mode == 14) { // saturation
        blended = set_lum(set_sat(cs, sat(cb)), lum(cs));
    } else if (mode == 15 || mode == 16) { // color / luminosity
        blended = set_lum(cs, lum(cb));
    } else {
        blended = blend_separable(cb, cs, mode);
    }

    // (1-as')*Cb*ab + (1-ab)*Cs*as' + B*as'*ab (premultiplied): the middle term keeps the
    // unblended source where the backdrop is transparent.
    vec3 co = (1.0 - source_alpha) * cb * ab + (1.0 - ab) * cs * source_alpha +
              blended * source_alpha * ab;
    float ao = source_alpha + ab - source_alpha * ab;
    out_color = vec4(co, ao);
}
