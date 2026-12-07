/// mirrors the material-layout the pipeline declares in its file - the pipeline owns this
/// ABI, so editing the layout means editing this struct, in one place (std430: vec4 @0,
/// vec3 @16 with roughness packed into its pad @28, then a float every 4 to 48, stride 48)
struct material {
  vec4 base_color;
  vec3 emissive_color;
  float roughness;
  float metalness;
  float emissive_strength;
  float normal_strength;
  float occlusion_strength;
};

layout (std430) readonly buffer material_buffer {
  material materials[];
};

uniform sampler2D OE_mat_base_color_map;
uniform sampler2D OE_mat_normal_map;
uniform sampler2D OE_mat_emissive_map;
uniform sampler2D OE_mat_metallic_roughness_map;
uniform sampler2D OE_mat_occlusion_map;

flat in int OE_material_index;
in vec2 OE_frag_uv;

material get_instance_material() {
  return materials[OE_material_index];
}

/// fallback slots are always bound (1x1 white when untextured), so the multiply is a no-op
/// for untextured materials - same math, zero shader variants
vec4 material_base_color() {
  return materials[OE_material_index].base_color * texture(OE_mat_base_color_map, OE_frag_uv);
}

/// x is the roughness and y the metalness. the map has roughness in its green and metalness
/// in its blue, as glTF packs them, and each scales the material's own number
vec2 material_roughness_metalness() {
  vec4 map = texture(OE_mat_metallic_roughness_map, OE_frag_uv);
  return vec2(materials[OE_material_index].roughness * map.g, materials[OE_material_index].metalness * map.b);
}

/// the light a surface gives off of itself: its colour, where the map has it, as strong as said
vec3 material_emission() {
  material mat = materials[OE_material_index];
  return mat.emissive_color * mat.emissive_strength * texture(OE_mat_emissive_map, OE_frag_uv).rgb;
}

/// how much of the light from all round reaches the surface, from the red of its map: 1 is all
float material_occlusion() {
  return 1.0 + materials[OE_material_index].occlusion_strength * (texture(OE_mat_occlusion_map, OE_frag_uv).r - 1.0);
}

/// the surface's normal bent by its normal map, in the world. the map's red is along u and
/// its green is up the image, as glTF has them. the mesh's tangent says which way u lies
/// where it has one; which way the image's up lies is always worked out from how the place
/// and the uv change across the screen, so a mirrored uv is right and so is a mesh with no
/// tangents. tangent is the world's, of any length; none is vec3(0)
vec3 material_normal(vec3 surface_normal, vec3 tangent, vec3 world_position) {
  vec3 n = normalize(surface_normal);
  vec3 bend = texture(OE_mat_normal_map, OE_frag_uv).xyz * 2.0 - 1.0;
  bend.xy *= materials[OE_material_index].normal_strength;

  vec3 across_x = dFdx(world_position);
  vec3 across_y = dFdy(world_position);
  vec2 uv_x = dFdx(OE_frag_uv);
  vec2 uv_y = dFdy(OE_frag_uv);
  vec3 side_y = cross(across_y, n);
  vec3 side_x = cross(n, across_x);
  vec3 along_u = side_y * uv_x.x + side_x * uv_y.x;
  /// v grows down an image here, and a normal map's green is up it
  vec3 up_image = -(side_y * uv_x.y + side_x * uv_y.y);
  float longest = max(dot(along_u, along_u), dot(up_image, up_image));
  /// a mesh with no uv has no direction for the map to bend along
  if (!(longest > 1e-24)) {
    return n;
  }
  float to_unit = inversesqrt(longest);
  vec3 t = along_u * to_unit;
  vec3 b = up_image * to_unit;

  /// the mesh's own tangent runs evenly over a face where the one above changes at each edge
  vec3 flat_tangent = tangent - n * dot(n, tangent);
  if (dot(flat_tangent, flat_tangent) > 1e-8) {
    t = normalize(flat_tangent);
    vec3 side = cross(n, t);
    b = dot(side, up_image) < 0.0 ? -side : side;
  }

  return normalize(t * bend.x + b * bend.y + n * bend.z);
}
