#version 450

// The trivial add-on shader of the custom-element golden (issue #1137): a full-NDC quad whose UV
// travels to the fragment stage. No push constants and no bindings, so the element's pipeline is
// the resolved SPIR-V id plus the manifest's packed vertex layout.
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;

layout(location = 0) out vec2 v_uv;

void main() {
  v_uv = uv;
  gl_Position = vec4(position, 0.0, 1.0);
}
