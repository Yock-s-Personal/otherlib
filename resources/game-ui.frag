layout(location = 0) in vec2 OE_vert_uv;
layout(location = 1) in vec4 OE_vert_color;

uniform sampler2D OE_canvas_texture;
/// 0 for a run that is its colour alone, 1 for one with a picture, 2 for one of glyphs
uniform uint OE_canvas_textured;
/// for glyphs: over how many pixels of their texture a field runs from outside to inside
uniform float OE_canvas_distance_range;
/// 0 for the game's UI in its own colours. 1 for a canvas that is a thing of the world:
///  its colours are light, written before the picture is toned. 2 when only its depth is
///  kept. for 1 and 2, where nothing of it is drawn it is in front of nothing
uniform uint OE_canvas_in_world;

out vec4 frag_color;

/// the middle one of three: where two of a glyph's three fields agree, which keeps a
///  corner sharp where one field alone would round it
float median(vec3 field) {
  return max(min(field.r, field.g), min(max(field.r, field.g), field.b));
}

void main() {
  vec4 color = OE_vert_color;
  if (OE_canvas_textured == 1u) {
    color *= texture(OE_canvas_texture, OE_vert_uv);
  } else if (OE_canvas_textured == 2u) {
    /// how many pixels of the screen the field's range is here, from how fast the
    ///  texture is crossed: the edge is then one pixel wide at any size of text
    vec2 range_in_texture = vec2(OE_canvas_distance_range) / vec2(textureSize(OE_canvas_texture, 0));
    float range_on_screen = max(0.5 * dot(range_in_texture, vec2(1.0) / fwidth(OE_vert_uv)), 1.0);
    float inside = range_on_screen * (median(texture(OE_canvas_texture, OE_vert_uv).rgb) - 0.5);
    color.a *= clamp(inside + 0.5, 0.0, 1.0);
  }
  if (OE_canvas_in_world != 0u && color.a < 1.0 / 255.0) {
    discard;
  }
  if (OE_canvas_in_world == 1u) {
    color.rgb = pow(color.rgb, vec3(2.2));
  }
  frag_color = color;
}
