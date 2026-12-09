/// the direction of a place on a face of a cube, as the graphics API finds the face and
/// the place of a direction
vec3 oe_cube_direction(int face, vec2 at) {
  switch (face) {
    case 0: return vec3(1.0, -at.y, -at.x);
    case 1: return vec3(-1.0, -at.y, at.x);
    case 2: return vec3(at.x, 1.0, at.y);
    case 3: return vec3(at.x, -1.0, -at.y);
    case 4: return vec3(at.x, -at.y, 1.0);
    default: return vec3(-at.x, -at.y, -1.0);
  }
}
