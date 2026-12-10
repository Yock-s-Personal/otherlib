/**
 * \file services/material_editor_service.hpp
 * one material as the editor changes it: a copy of what its file holds. the copy is the
 * editor's own until it is saved, so the scene, the loaded material and the file are as they
 * were while values are tried. it has an undo of its own, and it knows when its file was
 * written by something else. what draws the copy and what gives a loaded material the
 * saved values are whoever starts it: this holds no renderer
 **/
#ifndef OTHER_EDITOR_SERVICES_MATERIAL_EDITOR_SERVICE_HPP
#define OTHER_EDITOR_SERVICES_MATERIAL_EDITOR_SERVICE_HPP

#include <functional>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "gpu_resource/material.hpp"
#include "gpu_resource/surface_shader.hpp"
#include "renderer/material_layout.hpp"

namespace other {

  class material_editor_service {
   public:
    /// one parameter as the editor shows it: of the pipeline's layout, of the material, or both
    struct row {
      std::string name;
      material_value::kind kind = material_value::kind::F32;
      /// the material's own value, or the layout's while the material says nothing
      material_value value = {};
      material_value otherwise = {};
      /// the material says it: unset, the layout decides
      bool set = false;
      bool in_layout = false;
      /// a number of the material's own shader: unset, the shader's file decides it
      bool in_surface = false;
    };

    struct slot {
      std::string name;
      /// as the file writes it, from where the file is. empty for none
      std::string path;
      bool in_layout = false;
      bool in_surface = false;
    };

    /// set by whoever starts it. each may be left unset, which a test does
    /// what the pipeline that draws materials has them say. none while there is no such pipeline
    std::function<const material_layout*()> layout = nullptr;
    /// finds the textures a material names, and its own shader, from where its file is
    std::function<void(material&, const filepath& file)> resolve_textures = nullptr;
    /// the shader a material's surface_hash is held under. none while there is no renderer
    std::function<const surface_shader*(natural_t)> surface_of = nullptr;
    /// the copy is not what it was: it is to be drawn again
    std::function<void(const material&)> show = nullptr;
    /// the file was just written with these values: whatever holds the material loaded
    ///  takes them now, without waiting to notice the file
    std::function<void(const filepath& file, const material&)> apply = nullptr;
    /// when a file was last written, as a number that only tells a change. replaced in a test
    std::function<int64_t(const filepath&)> written_at = file_written_at;

    /// each of these answers empty when it was done, and otherwise why it was not
    std::string open(const filepath& file);
    void close();
    bool is_open() const { return opened; }
    const filepath& file() const { return path; }
    const material& copy() const { return working; }
    /// the copy is not what the file holds
    bool dirty() const { return opened && !same_material_values(working, saved); }
    /// goes up whenever the copy, or what is known of its file, is not what it was
    uint64_t revision() const { return changes; }

    /// the layout's parameters in its order, then what the material has besides
    ostd::vector<row> rows() const;
    ostd::vector<slot> slots() const;

    /// gives a parameter a value. its kind is the layout's when the layout has it
    std::string set_value(const std::string_view name, const material_value& value);
    /// takes the material's own value away: the layout decides it again
    std::string unset_value(const std::string_view name);
    /// a texture for a slot, as a path from where the file is. empty for none
    std::string set_texture(const std::string_view slot_name, const std::string_view texture_path);
    /// the material's own shader, as a path from where the file is. empty for none
    std::string set_surface(const std::string_view shader_path);

    /// what is changed between the two is one step of the undo: a slider dragged
    void begin_step(const std::string_view name);
    void end_step();
    bool can_undo() const { return !undone.empty(); }
    bool can_redo() const { return !redone.empty(); }
    std::string_view undo_name() const { return undone.empty() ? std::string_view{} : std::string_view{ undone.back().name }; }
    void undo();
    void redo();

    /// writes the file in the form it has and hands the values to apply
    std::string save();

    /// looks at when the file was last written. true when it was written by something
    ///  else since it was read or saved: with no changes of the editor's own it is read
    ///  again at once, and with some it is said and the copy kept until reload or keep
    bool check_disk();
    bool changed_on_disk() const { return disk_changed; }
    std::string reload();
    /// the copy stays: the file is written over by the next save
    void keep_copy();

    /// a new file with the layout's own values said in it. refused when one is there
    std::string create(const filepath& file);

    static int64_t file_written_at(const filepath& file);

   private:
    struct step {
      std::string name;
      material before;
    };

    void changed();
    std::string read(const filepath& file, material& into) const;
    ostd::vector<std::string> layout_order() const;

    bool opened = false;
    filepath path;
    material saved;
    material working;
    int64_t saved_at = 0;
    bool disk_changed = false;
    uint64_t changes = 0;

    ostd::vector<step> undone;
    ostd::vector<step> redone;
    opt<step> open_step = std::nullopt;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_MATERIAL_EDITOR_SERVICE_HPP
