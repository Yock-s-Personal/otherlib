#include "shader-modules/basic-material.glsl"

void main() {
  /// a cutout casts the shadow of what is left of it
  if (material_cut_away(material_base_color().a)) {
    discard;
  }
}
