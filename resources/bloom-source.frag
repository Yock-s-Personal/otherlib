/// the bright part of the lit picture at half its size: where the glow about what is
/// bright begins. bloom-down.comp makes its smaller levels and the tone pass sums them
/// into the picture. run only where a scene's Post Effects asks for bloom

in vec2 frag_tex_coords;
out vec4 frag_color;

/// the lit picture, before the tone curve
uniform sampler2D OE_lit;
/// the bloom's strength, threshold, spread and levels
uniform vec4 OE_post_bloom;

/// how much of a colour is over the threshold, eased in from under it: a place that
/// passes it as the camera moves comes alight and does not snap alight
vec3 oe_bright_part(vec3 colour) {
  float brightest = max(colour.r, max(colour.g, colour.b));
  float knee = OE_post_bloom.y * 0.5;
  float eased = clamp(brightest - OE_post_bloom.y + knee, 0.0, 2.0 * knee);
  eased = eased * eased / (4.0 * knee + 1e-4);
  return colour * max(eased, brightest - OE_post_bloom.y) / max(brightest, 1e-4);
}

void main() {
  vec2 texel = 1.0 / vec2(textureSize(OE_lit, 0));
  /// four places, each the mean of four pixels: sixteen pixels to this one. each is
  /// weighed less the brighter it is: one burning pixel that comes and goes as the
  /// camera moves would flicker through the whole glow
  vec3 sum = vec3(0.0);
  float weights = 0.0;
  for (int corner = 0; corner < 4; ++corner) {
    vec2 at = frag_tex_coords + (vec2(float(corner & 1), float(corner >> 1)) * 2.0 - 1.0) * texel;
    vec3 seen = max(textureLod(OE_lit, at, 0.0).rgb, vec3(0.0));
    /// a number that is none would be in every level made from this one
    if (any(isnan(seen)) || any(isinf(seen))) {
      seen = vec3(0.0);
    }
    float weight = 1.0 / (1.0 + max(seen.r, max(seen.g, seen.b)));
    sum += seen * weight;
    weights += weight;
  }
  frag_color = vec4(oe_bright_part(sum / weights), 1.0);
}
