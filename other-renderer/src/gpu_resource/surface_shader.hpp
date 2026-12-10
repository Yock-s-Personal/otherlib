/**
 * \file gpu_resource/surface_shader.hpp
 * a material's own shader: a file with a `vertex` and a `surface` function, either left
 * out, and `uniform` lines for numbers and pictures of its own
 **/
#ifndef OTHER_RENDERER_GPU_RESOURCE_SURFACE_SHADER_HPP
#define OTHER_RENDERER_GPU_RESOURCE_SURFACE_SHADER_HPP

#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "gpu_resource/material.hpp"

namespace other {

  /// the pictures of its own a surface may have: each is a texture unit of every pass
  inline constexpr size_t kMostSurfacePictures = 4;
  /// the first of those units, past what a pipeline's passes and the engine keep
  inline constexpr uint32_t kFirstSurfacePictureUnit = 18;

  /// what a `uniform` line of a surface's file declares: a material gives it a value
  ///  under the same name, and where it gives none it has the line's own
  struct surface_param {
    std::string name;
    natural_t name_hash = 0;
    bool picture = false;
    /// a picture's bytes are a colour unless its name ends in `_data`
    bool color = true;
    material_value starting;
  };

  struct surface_shader {
    /// the file's name, for what is said of it
    std::string name;
    /// where it was read from; none for one given as text
    filepath file;
    /// the file as it was written
    std::string text;
    /// where each function is in text, the first character and one past the last. none: 0, 0
    size_t vertex_begin = 0;
    size_t vertex_end = 0;
    size_t surface_begin = 0;
    size_t surface_end = 0;
    size_t light_begin = 0;
    size_t light_end = 0;
    /// what its text names that only some passes have: said once where one has not
    bool sets_mirror = false;
    bool reads_behind = false;
    /// numbers first and then pictures, each in the file's order
    ostd::vector<surface_param> params;
    /// registry identity + revision, stamped by renderer_backend as a material's are
    natural_t key = 0;
    uint32_t revision = 0;

    bool moves_vertices() const { return vertex_end > vertex_begin; }
    bool fills_surface() const { return surface_end > surface_begin; }
    /// it says how each light is sent to the eye
    bool lights() const { return light_end > light_begin; }
    const surface_param* find(natural_t name_hash) const;
    /// the file for one stage: the other stage's functions are taken out and their lines
    ///  are left empty, so a line of the driver's is the file's own line. the light
    ///  function stays only in a fragment stage that lights where it draws
    std::string stage_text(bool vertex_stage, bool with_light) const;
  };

  /// files are data: what is wrong with one is an error with a message, never an assert
  struct surface_parse_result {
    opt<surface_shader> made;
    std::string error;
    ostd::vector<std::string> warnings;

    bool success() const { return made.has_value(); }
  };

  surface_parse_result read_surface_text(const std::string_view text, const std::string_view name);
  surface_parse_result read_surface_file(const filepath& path);

  /// the value a draw gives one of a surface's numbers: the material's where it has one
  ///  of a kind that fits (a whole number for a float, and so on), else the line's own
  material_value surface_value_of(const surface_param& param, const material* mat);

  /// a line of a shader module that a surface's text is put in the place of
  inline constexpr std::string_view kSurfaceTextLine = "#pragma oe_surface_text";
  /// the number the driver's messages have for the surface's file, in place of a name
  inline constexpr uint32_t kSurfaceSourceNumber = 99;
  /// a line of a shader that lights a surface where it draws it: one with it runs a
  ///  surface's own light function
  inline constexpr std::string_view kSurfaceLightLine = "#pragma oe_surface_light";
  /// source with the line above given the stage's text. nothing where it has no such line
  opt<std::string> with_surface_text(const std::string_view source, const surface_shader& surface, bool vertex_stage, bool with_light);

}  // namespace other

#endif  // OTHER_RENDERER_GPU_RESOURCE_SURFACE_SHADER_HPP
