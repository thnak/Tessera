#version 450

// Red = u, green = v: a deterministic gradient the lavapipe golden can pin bit for bit.
layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 color;

void main() {
  color = vec4(v_uv, 0.0, 1.0);
}
