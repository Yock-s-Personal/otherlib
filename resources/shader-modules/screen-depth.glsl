/// a place on the screen from the depth the geometry pass kept for it (OE_gbuff_depth, the
/// depth as the graphics API has it), in the camera's own space: x right, y up, the
/// camera looking down -z. for a camera that narrows with distance and one that does not

/// how far before the camera a kept depth is: its z there, below zero
float oe_view_depth(float kept) {
  float ndc = kept * 2.0 - 1.0;
  return (projection_matrix[3][2] - ndc * projection_matrix[3][3]) / (ndc * projection_matrix[2][3] - projection_matrix[2][2]);
}

/// the place at a point of the screen (0 to 1 across and up) that is so far before the camera
vec3 oe_view_place(vec2 at, float z) {
  float w = projection_matrix[2][3] * z + projection_matrix[3][3];
  vec2 ndc = at * 2.0 - 1.0;
  vec2 across = ndc * w - vec2(projection_matrix[2][0], projection_matrix[2][1]) * z - vec2(projection_matrix[3][0], projection_matrix[3][1]);
  return vec3(across / vec2(projection_matrix[0][0], projection_matrix[1][1]), z);
}
