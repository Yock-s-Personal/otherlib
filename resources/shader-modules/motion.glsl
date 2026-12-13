/// how far a place of the picture moved in the frame, read from the geometry pass's sixth
/// target (basic-instancing-gbuffer.frag): rg is how far, 1 the picture's width and its
/// height, and a is 2 wherever something was drawn. camera.glsl is included before this

/// the camera's matrix of the frame before
uniform mat4 OE_view_before = mat4(1.0);
/// which anti-aliasing the view has, the share it takes of the picture kept, and how far
/// the temporal one shifts this frame's picture (zw, 1 the picture's width and height)
uniform vec4 OE_post_aliasing = vec4(2.0, 0.0, 0.0, 0.0);

/// whether anything was drawn at a pixel of the target: the sky has none of its own
bool oe_drawn(vec4 kept) {
  return kept.a > 1.5;
}

/// how far the sky at a place of the picture (0 to 1 across and up) moved: it turns with
/// the camera and is never nearer
vec2 oe_sky_moved(vec2 at) {
  vec4 before = OE_view_before * vec4(oe_view_ray(at), 0.0);
  if (before.w <= 0.0) {
    return vec2(0.0);
  }
  /// the picture is drawn shifted: where the place is in a picture that is not
  return at - OE_post_aliasing.zw - (before.xy / before.w * 0.5 + 0.5);
}
