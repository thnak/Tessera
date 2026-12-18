#version 450
// SPDX-License-Identifier: MIT
//
// Shared-element group composite (docs/specs/element-transitions-v1.md section 4.4, issue #1811):
// one fullscreen pass per moving group, reading the group's old snapshot (set 0 binding 0) and new
// snapshot (set 2 binding 0, RHI 1.27) as premultiplied images. The destination already holds the
// root composite and earlier groups; the pipeline's Alpha blend writes source-over, so the shader
// outputs straight alpha (premultiplied result divided by its alpha). A group is scissored to its
// box, transformed around the box centre for developer `::view-transition-group(<name>)`
// translate/scale overrides, clipped to the optional common-ancestor rectangle, and cross-fades old
// and new at their fit-resolved destination rectangles.

layout(set = 0, binding = 0) uniform sampler2D u_old;
layout(set = 2, binding = 0) uniform sampler2D u_new;

layout(push_constant) uniform PushConstants {
    vec4 window;    // xy = window size px, zw reserved
    vec4 box;       // moving group box x, y, w, h in destination pixels
    vec4 old_dest;  // old snapshot destination rectangle x, y, w, h
    vec4 new_dest;  // new snapshot destination rectangle x, y, w, h
    vec4 weights;   // x = old opacity, y = new opacity, z = has clip, w = group opacity
    vec4 clip;      // common-ancestor clip x, y, w, h
    vec4 transform; // xy = translate px, zw = scale
} pc;

layout(location = 0) out vec4 out_color;

vec4 sample_snapshot(sampler2D image, vec2 pixel, vec4 dest) {
    if (dest.z <= 0.0 || dest.w <= 0.0) {
        return vec4(0.0);
    }
    vec2 uv = (pixel - dest.xy) / dest.zw;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x >= 1.0 || uv.y >= 1.0) {
        return vec4(0.0);
    }
    return texture(image, uv);
}

void main() {
    vec2 pixel = gl_FragCoord.xy;
    vec2 center = pc.box.xy + pc.box.zw * 0.5;
    vec2 local = (pixel - center - pc.transform.xy) / max(pc.transform.zw, vec2(0.0001)) + center;
    vec4 result = vec4(0.0);
    bool inside_box = local.x >= pc.box.x && local.y >= pc.box.y &&
                      local.x < pc.box.x + pc.box.z && local.y < pc.box.y + pc.box.w;
    bool inside_clip = pc.weights.z <= 0.5 ||
                       (pixel.x >= pc.clip.x && pixel.y >= pc.clip.y &&
                        pixel.x < pc.clip.x + pc.clip.z && pixel.y < pc.clip.y + pc.clip.w);
    if (inside_box && inside_clip) {
        vec4 old_pixel = sample_snapshot(u_old, local, pc.old_dest) * pc.weights.x;
        vec4 new_pixel = sample_snapshot(u_new, local, pc.new_dest) * pc.weights.y;
        vec4 summed = (old_pixel + new_pixel) * pc.weights.w;
        if (summed.a > 1.0e-6) {
            result = vec4(summed.rgb / summed.a, summed.a);
        }
    }
    out_color = result;
}
