/// mirrors the material-layout the pipeline declares in its file - the pipeline owns this
/// ABI, so editing the layout means editing this struct, in one place (std430: vec4 @0,
/// vec3 @16 with roughness packed into its pad @28, then four bytes each to 64, stride 64)
struct material {
  vec4 base_color;
  vec3 emissive_color;
  float roughness;
  float metalness;
  float emissive_strength;
  float normal_strength;
  float occlusion_strength;
  float alpha_cutoff;
  int alpha_mode;
  int two_sided;
  int unlit;
};

/// the engine's alpha_mode (gpu_resource/material.hpp) has the same numbers
const int OE_ALPHA_AUTO = 0;
const int OE_ALPHA_OPAQUE = 1;
const int OE_ALPHA_CUTOUT = 2;
const int OE_ALPHA_BLEND = 3;

/// each material the frame is drawn with, once: an instance says which is its own
layout (std430) readonly buffer material_buffer {
  material materials[];
};

uniform sampler2D OE_mat_base_color_map;
uniform sampler2D OE_mat_normal_map;
uniform sampler2D OE_mat_emissive_map;
uniform sampler2D OE_mat_metallic_roughness_map;
uniform sampler2D OE_mat_occlusion_map;

flat in int OE_material_index;
flat in vec4 OE_instance_tint;
in vec2 OE_frag_uv;

material get_instance_material() {
  return materials[OE_material_index];
}

/// fallback slots are always bound (1x1 white when untextured), so the multiply is a no-op
/// for untextured materials - same math, zero shader variants
vec4 material_base_color() {
  /// the material's own colour times its instance's tint
  vec4 tinted = materials[OE_material_index].base_color * OE_instance_tint;
  vec4 color = tinted * texture(OE_mat_base_color_map, OE_frag_uv);
  /// an opaque material's picture has no say in what it covers. its own alpha is packed as
  /// 1, so what is left there is its instance's tint
  if (materials[OE_material_index].alpha_mode == OE_ALPHA_OPAQUE) {
    color.a = tinted.a;
  }
  return color;
}

int material_alpha_mode() {
  return materials[OE_material_index].alpha_mode;
}

/// true where a cutout has no surface, given what material_base_color said it covers
bool material_cut_away(float alpha) {
  return materials[OE_material_index].alpha_mode == OE_ALPHA_CUTOUT && alpha < materials[OE_material_index].alpha_cutoff;
}

/// an unlit surface is its colour, whatever light there is
bool material_unlit() {
  return materials[OE_material_index].unlit != 0;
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
  /// only a two-sided surface's back is drawn, and it is lit as a back
  if (!gl_FrontFacing) {
    n = -n;
  }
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

/// the point of a surface that a material's own shader is asked about: where it is and
/// the mesh's normal there in the world, its uv, its object's tint, the four numbers its
/// vertex function sent, and whether it is the face's front
struct oe_point {
  vec3 position;
  vec3 normal;
  vec2 uv;
  vec4 tint;
  vec4 own;
  bool front;
};

/// what a surface is at a point, for the lighting. lit false: it takes no light and is
/// its colour and what it gives off
struct oe_surface {
  vec3 color;
  float alpha;
  vec3 normal;
  float roughness;
  float metalness;
  vec3 emission;
  float occlusion;
  bool lit;
};

/// seconds: the scene's own time while it plays, the program's while it is edited
uniform float OE_time = 0.0;

#ifdef OE_SURFACE
  in vec4 OE_surface_own;
#endif

/// a shader built for a material that names a surface shader has that file's text here
#pragma oe_surface_text

/// the surface at the fragment: what its material's numbers and pictures make it, and
/// then what the material's own shader makes of that
oe_surface oe_surface_of(vec3 surface_normal, vec3 tangent, vec3 world_position) {
  vec4 base = material_base_color();
  vec2 rough_metal = material_roughness_metalness();
  oe_surface s;
  s.color = base.rgb;
  s.alpha = base.a;
  s.normal = material_normal(surface_normal, tangent, world_position);
  s.roughness = rough_metal.x;
  s.metalness = rough_metal.y;
  s.emission = material_emission();
  s.occlusion = material_occlusion();
  s.lit = !material_unlit();
#ifdef OE_SURFACE_FRAGMENT
  surface(oe_point(world_position, normalize(surface_normal), OE_frag_uv, OE_instance_tint, OE_surface_own, gl_FrontFacing), s);
  s.normal = normalize(s.normal);
#endif
  return s;
}
