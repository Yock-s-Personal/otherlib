/**
 * \file scripting/script_assets.hpp
 *
 * an asset as a script has one: loaded by a path and the kind it should be, held for as
 * long as the script wants it, asked its state, and let go. every script language asks
 * these and nothing of its own. a path is read as a scene's is: through its mount, from
 * the project's folder, or as a package names what it packed
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_ASSETS_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_ASSETS_HPP

#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "asset/asset.hpp"
#include "asset/asset_handler.hpp"

namespace other {
  namespace detail {

    /// the assets a script asks of are the driver's. where no driver runs, which is the
    ///  test suite, a handler can be put in their place; null gives the driver's back
    void set_assets_for_bindings(asset_handler* handler);

  }  // namespace detail

  namespace script_assets {

    /// null where there is neither a driver with assets nor a handler put in its place
    asset_handler* handler();

    /// the kinds a script loads: a texture, a model, a material, a sound, an animation,
    ///  a font, a prefab
    bool is_script_kind(asset::type kind);

    /// the asset of the file the path leads to, held once more. 0 with why when the path
    ///  leads nowhere, the file is of another kind, or there are no assets to ask
    natural_t load(const std::string_view path, asset::type kind, std::string* why = nullptr);
    /// one hold fewer; false when the script held none
    bool release(natural_t asset_id);
    /// ERROR_STATE for an asset there is none of, and for one whose load failed
    asset_state state(natural_t asset_id);
    /// as a scene saves it. empty for an asset there is none of
    std::string path(natural_t asset_id);
    /// EMPTY for an asset there is none of
    asset::type kind(natural_t asset_id);
    /// whether a component's field of that kind takes the asset: none always goes, and an
    ///  asset of another kind does not, with both kinds in why
    bool fits(natural_t asset_id, asset::type field_kind, std::string* why = nullptr);
    /// what a path written where an asset goes leads to, its load begun. 0 with why, and
    ///  the same in the log, when it leads nowhere or the field is of a kind the file is
    ///  not; any kind goes where none is given. no hold: what names it keeps it
    natural_t of_path(const std::string_view path, asset::type field_kind = asset::EMPTY, std::string* why = nullptr);

    /// the file a path is written as (find_write_path), with its folders made. empty with
    ///  why when the path leads nowhere, names a folder, or a folder could not be made
    filepath file_to_write(const std::string_view path, std::string& why);
    /// the bytes written whole as that file, over one already there. empty when it was
    ///  written, and otherwise why it was not
    std::string write_file(const std::string_view path, std::span<const uint8_t> bytes);

  }  // namespace script_assets
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_ASSETS_HPP
