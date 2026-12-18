#version 450
// SPDX-License-Identifier: MIT
//
// Window-wide view-transition composite (docs/specs/view-transitions-v1.md sections 5-6, issue
// #1810): one fullscreen pass that samples the old root image (set 0 binding 0) and the new root
// image (set 2 binding 0, RHI 1.27 second sampled set; set 1 is the storage-buffer set these
// pipelines also declare). Both images are premultiplied sRGB and window-sized. The two image
// styles come from the controller's pseudo tree: opacity, translation, an optional circle or inset
// clip, and a z-order. The circle clip uses the signed distance to the circle, with a one-pixel
// analytic edge, so it needs no mask target or general path rasterizer; the inset clip uses the
// signed distance to the clipped box. The CPU side already folded `opaque_base` into the lower
// layer's opacity (the same rule the glass layer composite uses), so this is source-over of the
// upper layer over the lower one, written premultiplied with NO blending.

layout(set = 0, binding = 0) uniform sampler2D u_old;
layout(set = 2, binding = 0) uniform sampler2D u_new;

// 112 bytes, matching gpu::ViewTransitionShaderPushConstants. Every vec4 is 16-byte aligned.
layout(push_constant) uniform PushConstants {
    vec4 extent_flags; // xy = image size in px, zw = reserved
    vec4 old_style;    // x = opacity, yz = translate px, w = clip kind (0 none, 1 circle, 2 inset)
    vec4 old_circle;   // xy = centre px, z = radius px, w = z-index
    vec4 old_inset;    // top, right, bottom, left px
    vec4 new_style;
    vec4 new_circle;
    vec4 new_inset;
}
pc;

layout(location = 0) out vec4 out_color;

vec4 sample_layer(sampler2D image, vec2 size, vec4 style, vec4 circle, vec4 inset) {
    vec2 local = gl_FragCoord.xy - style.yz;
    if (local.x < 0.0 || local.y < 0.0 || local.x >= size.x || local.y >= size.y) {
        return vec4(0.0);
    }
    float coverage = 1.0;
    int clip = int(style.w + 0.5);
    if (clip == 1) {
        // Circle reveal: signed distance to the circle, half-pixel edge smoothing. A zero radius
        // covers no pixel.
        if (circle.z <= 0.0) {
            return vec4(0.0);
        }
        float distance = length(local - circle.xy);
        coverage = clamp(circle.z - distance + 0.5, 0.0, 1.0);
    } else if (clip == 2) {
        // Inset rectangle: signed distance to the clipped box.
        vec2 lo = vec2(inset.w, inset.x);
        vec2 hi = size - vec2(inset.y, inset.z);
        float distance =
            max(max(lo.x - local.x, local.x - hi.x), max(lo.y - local.y, local.y - hi.y));
        coverage = clamp(0.5 - distance, 0.0, 1.0);
    }
    if (coverage <= 0.0) {
        return vec4(0.0);
    }
    vec4 pixel = texture(image, local / max(size, vec2(1.0)));
    return pixel * clamp(style.x, 0.0, 1.0) * coverage;
}

void main() {
    vec2 size = max(pc.extent_flags.xy, vec2(1.0));
    vec4 old_pixel = sample_layer(u_old, size, pc.old_style, pc.old_circle, pc.old_inset);
    vec4 new_pixel = sample_layer(u_new, size, pc.new_style, pc.new_circle, pc.new_inset);
    vec4 result;
    if (pc.old_circle.w <= pc.new_circle.w) {
        result = new_pixel + old_pixel * (1.0 - clamp(new_pixel.a, 0.0, 1.0));
    } else {
        result = old_pixel + new_pixel * (1.0 - clamp(old_pixel.a, 0.0, 1.0));
    }
    out_color = clamp(result, 0.0, 1.0);
}
