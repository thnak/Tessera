#version 450
// SPDX-License-Identifier: MIT

// Draw-3D probe fragment stage (RHI 1.28, ADR-099 slice 3): writes the interpolated vertex colour
// unchanged, so a readback compares exact bytes.

layout(location = 0) in vec4 in_color;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = in_color;
}
