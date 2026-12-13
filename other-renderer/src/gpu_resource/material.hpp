/**
 * \file gpu_resource/material.hpp
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_MATERIAL_HPP
#define OTHER_RENDERER_GPU_RESOURCE_MATERIAL_HPP

#include <span>
#include <string>

#include <glm/glm.hpp>

#include "core/defines.hpp"

namespace other {

  /// layout-agnostic bag of typed params + texture-slot paths; packing against a
  ///  pipeline-declared material_layout happens late, at bind time (render_pipeline)
  struct material_value {
    enum class kind : uint8_t { F32,
                                VEC2,
                                VEC3,
                                VEC4,
                                I32,
                                B32 };
    kind value_kind = kind::F32;
    glm::vec4 data = glm::vec4(0.f);  //< scalars in .x, ints/bools bit-cast into .x

    static material_value from(float v) { return { kind::F32, glm::vec4(v, 0.f, 0.f, 0.f) }; }
    static material_value from(const glm::vec2& v) { return { kind::VEC2, glm::vec4(v, 0.f, 0.f) }; }
    static material_value from(const glm::vec3& v) { return { kind::VEC3, glm::vec4(v, 0.f) }; }
    static material_value from(const glm::vec4& v) { return { kind::VEC4, v }; }
    static material_value from(int32_t v) {
      material_value mv{ kind::I32 };
      std::memcpy(&mv.data.x, &v, sizeof(v));
      return mv;
    }
    static material_value from(bool v) {
      material_value mv{ kind::B32 };
      const int32_t iv = v ? 1 : 0;
      std::memcpy(&mv.data.x, &iv, sizeof(iv));
      return mv;
    }
  };

  struct material {
    std::string name;
    ostd::map<natural_t, material_value> params;      //< FNV(param name) -> value
    ostd::map<natural_t, std::string> param_names;    //< FNV(param name) -> name, kept for diagnostics
    ostd::map<natural_t, std::string> texture_paths;  //< FNV(slot name) -> as-authored path ("" = none)
    ostd::map<natural_t, std::string> texture_names;  //< FNV(slot name) -> name, kept so the material can be written back
    ostd::map<natural_t, natural_t> texture_hashes;   //< FNV(slot name) -> texture asset path_hash (resolved at load)
    /// its own shader's file as its own file names it ("" = none), and what the renderer
    ///  holds that shader under once it is read (0 = none, or one that could not be read)
    std::string surface_path;
    natural_t surface_hash = 0;

    /// registry identity + revision, stamped by renderer_backend when registered;
    ///  pipeline pack caches key off (key, revision) so reloads repack and reuse never aliases
    natural_t key = 0;
    uint32_t revision = 0;
  };

  /// how much of a surface its alpha covers. k-prefixed because wingdi.h claims OPAQUE
  /// \note basic-material.glsl has the same numbers, and C#'s AlphaMode the same list
  enum class alpha_mode : int32_t {
    kAuto,    //< see-through when its colour's alpha or a tint is under 1: what says nothing has this
    kOpaque,  //< its picture's alpha is not looked at
    kCutout,  //< no surface where the alpha is under the cutoff
    kBlend,   //< always drawn with the see-through things
  };
  /// the words a material's file has for them, in the same order
  constexpr std::string_view kAlphaModeWords[] = { "auto", "opaque", "cutout", "blend" };

  /// what of a material is how its draw is set up, and not a number for its shader alone:
  ///  read from its parameters "alpha_mode" and "two_sided", whatever a pipeline's layout has
  struct material_surface {
    alpha_mode alpha = alpha_mode::kAuto;
    bool two_sided = false;
  };
  /// a material that says nothing, or none at all, is one-sided and kAuto
  material_surface surface_of(const material* mat);

  /// scene_parse_result discipline: files are data, so malformed input is an error result with
  ///  a message plus non-fatal warnings - never an assert
  struct material_parse_result {
    opt<material> mat;
    std::string error;
    ostd::vector<std::string> warnings;

    bool success() const { return mat.has_value(); }
  };

  /// a material from its file: a file of declarations, read by what
  ///  set_material_declarations_reader was given. texture slot paths come back as written:
  ///  resolving them against the file's directory is the loader's job. a .omat or a .toml
  ///  is the TOML a material once was, and is refused
  material_parse_result read_material_file(const filepath& path);

  /// the same parameters with the same values, the same textures by their paths and
  ///  the same shader by its path: what a file holds of a material. what it is registered as is not looked at
  bool same_material_values(const material& a, const material& b);

  /// a value as a file writes it. a float always has a point, so that it is read back as
  ///  a float and not as a whole number, which is another kind
  std::string material_value_text(const material_value& value);

  /// the names of a material's parameters in the order a file is written in: those of
  ///  first that it has, in that order, and then its others by name
  ostd::vector<std::string> material_param_order(const material& mat, std::span<const std::string> first = {});
  /// its texture slots that have a path, by name. a slot whose name was not kept is left out
  ostd::vector<std::string> material_texture_order(const material& mat);

  using material_declarations_reader = material_parse_result (*)(const filepath& path);
  /// the renderer cannot read a file of declarations itself: the command language is above
  ///  it. whatever starts the engine says how
  void set_material_declarations_reader(material_declarations_reader reader);

}  // namespace other

#endif  // OTHER_RENDERER_GPU_RESOURCE_MATERIAL_HPP
