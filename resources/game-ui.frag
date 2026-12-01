layout(location = 0) in vec2 OE_vert_uv;
layout(location = 1) in vec4 OE_vert_color;

uniform sampler2D OE_canvas_texture;
/// 0 for a run that is its colour alone
uniform uint OE_canvas_textured;

out vec4 frag_color;

void main() {
  vec4 color = OE_vert_color;
  if (OE_canvas_textured != 0u) {
    color *= texture(OE_canvas_texture, OE_vert_uv);
  }
  frag_color = color;
}
