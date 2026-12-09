/// fog between the camera and what it sees: by distance, and thinner with height where
/// it is told to be. a scene's Fog says it, and with none every cover here is 0. a pass
/// that lights the scene mixes its colour toward the fog's by oe_fog_cover

/// the fog's colour, and the most it hides of a thing
uniform vec4 OE_fog_color;
/// its density, how far from the camera it begins, how fast it thins with height and the
/// height it thins from: whole below that, never more
uniform vec4 OE_fog_shape;
/// how much of it lies over the sky
uniform vec4 OE_fog_more;

/// how much the fog hides of a place seen from eye, both in the world
float oe_fog_cover(vec3 eye, vec3 place) {
  if (OE_fog_shape.x <= 0.0) {
    return 0.0;
  }
  vec3 to = place - eye;
  float far = length(to);
  float through = far - OE_fog_shape.y;
  if (through <= 0.0) {
    return 0.0;
  }
  /// how much fog the way goes through: its length times the density, where the density
  /// is the same all along it
  float thick = OE_fog_shape.x * through;
  float thins = OE_fog_shape.z;
  if (thins > 1e-5) {
    /// the heights the way begins and ends at, over the height the fog thins from. the
    /// part of it under that height is in whole fog, and the part over it in fog that
    /// thins as it rises, which summed along the way is the difference of the two ends
    float way_up = to.y / far;
    float from = eye.y + way_up * OE_fog_shape.y - OE_fog_shape.w;
    float rise = way_up * through;
    float till = from + rise;
    if (abs(rise) > 1e-3) {
      float whole = abs(min(till, 0.0) - min(from, 0.0));
      float thinned = abs(exp(-thins * max(from, 0.0)) - exp(-thins * max(till, 0.0))) / thins;
      thick = OE_fog_shape.x * through / abs(rise) * (whole + thinned);
    } else {
      thick *= exp(-thins * max(from, 0.0));
    }
  }
  return min(1.0 - exp(-thick), OE_fog_color.a);
}

/// how much it hides of the sky along a way out from eye: the sky as a place very far off
float oe_fog_sky_cover(vec3 eye, vec3 way) {
  return oe_fog_cover(eye, eye + way * 1.0e5) * OE_fog_more.x;
}

vec3 oe_fogged(vec3 colour, float cover) {
  return mix(colour, OE_fog_color.rgb, cover);
}
