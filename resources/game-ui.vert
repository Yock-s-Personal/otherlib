layout(location = 0) in vec2 OE_position;
layout(location = 1) in vec2 OE_uv;
layout(location = 2) in vec4 OE_color;

/// from the canvas's own units to where it is drawn
uniform mat4 OE_canvas_to_clip;

layout(location = 0) out vec2 OE_vert_uv;
layout(location = 1) out vec4 OE_vert_color;

void main() {
  OE_vert_uv = OE_uv;
  OE_vert_color = OE_color;
  gl_Position = OE_canvas_to_clip * vec4(OE_position, 0.0, 1.0);
}
