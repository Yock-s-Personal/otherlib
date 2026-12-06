/**
 * \file ui/asset_picker.cpp
 **/
#include "ui/asset_picker.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include <imgui/imgui.h>

#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "file/directory.hpp"
#include "file/file_handle.hpp"
#include "file/filesystem.hpp"
#include "file/path_helpers.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "theme/colors.hpp"
#include "ui/inspector_widgets.hpp"
#include "ui/item_probe.hpp"

#include "asset/asset_database.hpp"
#include "asset/asset_handler.hpp"

namespace other {
  namespace ui {
    namespace inspector {

      namespace {

        struct picker_entry {
          std::string name;
          std::string rel_dir;
          filepath abs_path;
        };

        void collect_asset_files(const ref<directory>& dir, const filepath& mount_root, asset::type type, ostd::vector<picker_entry>& out) {
          if (dir == nullptr) {
            return;
          }
          for (const auto& file : dir->files()) {
            const asset::type file_type = asset::get_type_from_extension(file->extension());
            if (file_type == asset::EMPTY || (type != asset::EMPTY && file_type != type)) {
              continue;
            }
            filepath rel = file->absolute_path().lexically_relative(mount_root);
            out.push_back({ file->name(), rel.parent_path().generic_string(), file->absolute_path() });
          }
          for (const auto& child : dir->child_directories()) {
            collect_asset_files(child, mount_root, type, out);
          }
        }

        /// what the picker offers: every file of the kind the database has, the open
        ///  project's and the engine's own. false where the driver keeps no database
        bool collect_from_database(driver* drvr, asset::type type, ostd::vector<picker_entry>& out) {
          if (!drvr->get_kernel().has_core_system<asset_system>()) {
            return false;
          }
          const asset_database* database = drvr->get_kernel().get_core_system<asset_system>().get_asset_database();
          if (database == nullptr) {
            return false;
          }
          const asset_query query = { .recursive = true, .kinds = type != asset::EMPTY ? asset_query::kind_bit(type) : 0u, .folders = false };
          for (const asset_entry* entry : database->list(query)) {
            const std::string_view root = database->roots()[entry->root].name;
            const std::string where = entry->parent().empty() ? std::string{ root } : std::format("{}/{}", root, entry->parent());
            out.push_back({ std::string{ entry->name() }, where, database->file_of(*entry) });
          }
          return true;
        }

        std::string to_lower(const std::string_view s) {
          std::string out{ s };
          std::ranges::transform(out, out.begin(), [](unsigned char c) { return std::tolower(c); });
          return out;
        }

        /// what a slot says of an asset a script made: it is held in memory and has no file to name
        constexpr std::string_view kGenerated = "<generated>";

        std::string name_shown(const asset& held) {
          return held.load_path.empty() ? std::string{ kGenerated } : held.load_path.filename().string();
        }

        std::string display_name_for(natural_t asset_id, asset_handler* handler, asset_slot_state& out_state) {
          if (asset_id == 0) {
            out_state = asset_slot_state::EMPTY;
            return "None";
          }
          if (handler == nullptr) {
            out_state = asset_slot_state::FILLED;
            return std::format("Asset #{}", asset_id);
          }
          if (!handler->asset_exists(asset_id)) {
            out_state = asset_slot_state::INVALID;
            return std::format("Missing #{}", asset_id);
          }
          if (const asset* a = handler->get_loaded_asset(asset_id); a != nullptr) {
            out_state = asset_slot_state::FILLED;
            return name_shown(*a);
          }
          if (handler->get_asset_state(asset_id) == asset_state::ERROR_STATE) {
            out_state = asset_slot_state::INVALID;
            return "Load Error";
          }
          out_state = asset_slot_state::LOADING;
          if (const asset* a = handler->get_asset(asset_id); a != nullptr) {
            return name_shown(*a);
          }
          return "Loading...";
        }

        /// the asset a path a row showed is, so that a row asks once and not every frame
        struct shown_asset {
          natural_t id = 0;
          uint64_t asked_at = 0;
        };

        /// built on first use: the arena is not there before main
        ostd::unordered_map<std::string, shown_asset>& shown_assets() {
          static ostd::unordered_map<std::string, shown_asset> shown;
          return shown;
        }

        glm::vec4 slot_border_color(asset_slot_state state) {
          switch (state) {
            case asset_slot_state::EMPTY: return colors::scene_object::kAssetSlotEmpty;
            case asset_slot_state::DRAG_HOVER: return colors::scene_object::kAssetSlotDragHover;
            case asset_slot_state::FILLED: return colors::scene_object::kAssetSlotFilled;
            case asset_slot_state::LOADING: return colors::scene_object::kAssetSlotLoading;
            case asset_slot_state::INVALID:
            default:
              return colors::scene_object::kAssetSlotInvalid;
          }
        }

      }  // namespace

      bool asset_drag_source(const std::string_view file, asset::type type) {
        asset_drag_drop_payload payload{};
        if (file.empty() || file.size() >= sizeof(payload.path) || !ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
          return false;
        }

        payload.asset_type = type;
        std::memcpy(payload.path, file.data(), file.size());
        ImGui::SetDragDropPayload(kAssetDragDropPayloadType, &payload, sizeof(payload));

        /// beside the pointer while it is dragged: the file's name
        const size_t slash = file.find_last_of("/\\");
        const std::string_view name = slash == std::string_view::npos ? file : file.substr(slash + 1);
        ImGui::TextUnformatted(name.data(), name.data() + name.size());
        ImGui::EndDragDropSource();
        return true;
      }

      bool asset_drop_target(uint32_t kinds, driver* drvr, std::string& out_file, asset::type& out_type) {
        if (!ImGui::BeginDragDropTarget()) {
          return false;
        }

        bool taken = false;
        /// looked at before it is taken, so that one of another kind falls through
        const ImGuiPayload* held = ImGui::AcceptDragDropPayload(kAssetDragDropPayloadType, ImGuiDragDropFlags_AcceptPeekOnly);
        const auto* peeked = held != nullptr ? static_cast<const asset_drag_drop_payload*>(held->Data) : nullptr;
        if (peeked != nullptr && (kinds == 0 || (kinds & asset_query::kind_bit(peeked->asset_type)) != 0)) {
          if (const ImGuiPayload* dropped = ImGui::AcceptDragDropPayload(kAssetDragDropPayloadType); dropped != nullptr && dropped->Data != nullptr) {
            const auto* data = static_cast<const asset_drag_drop_payload*>(dropped->Data);
            out_file = data->path;
            out_type = data->asset_type;
            /// an asset the engine already holds may be dragged by its id: its path is asked for
            if (out_file.empty() && data->handler_asset_id != 0 && drvr != nullptr) {
              const auto& assets = drvr->get_kernel().get_core_system<asset_system>().get_asset_manager();
              if (const asset* loaded = assets->get_loaded_asset(data->handler_asset_id); loaded != nullptr) {
                out_file = loaded->load_path.generic_string();
              }
            }
            taken = !out_file.empty();
          }
        }
        ImGui::EndDragDropTarget();
        return taken;
      }

      namespace {

        /// missing is what the slot holds when it holds a file there is none of: its name
        ///  is shown as one that is not there, and it can be cleared
        bool asset_slot(const std::string_view label, natural_t& asset_id, asset::type type, asset_handler* handler, driver* drvr, const std::string_view missing);

      }  // namespace

      bool property_asset_field(const std::string_view label, natural_t& asset_id, asset::type type, asset_handler* handler, driver* drvr) {
        return asset_slot(label, asset_id, type, handler, drvr, {});
      }

      bool property_asset_path(const std::string_view label, std::string& path, asset::type type, driver* drvr) {
        OTHER_ASSERT(drvr != nullptr, "property_asset_path('{}') needs a driver", label);
        PROFILE_SECTION("property_asset_path");
        /// a file that was not there is looked for again after this many frames
        constexpr uint64_t kLookAgainAfter = 120;
        constexpr size_t kMostShown = 256;

        asset_system& assets = drvr->get_kernel().get_core_system<asset_system>();
        asset_handler* handler = assets.get_asset_manager().get();
        auto& shown = shown_assets();

        natural_t id = 0;
        if (!path.empty()) {
          const uint64_t now = drvr->frame_number();
          auto known = shown.find(path);
          /// asked again where the asset has gone since: its project was closed
          const bool gone = known != shown.end() && (known->second.id != 0 ? !handler->asset_exists(known->second.id) : now - known->second.asked_at > kLookAgainAfter);
          if (known == shown.end() || gone) {
            if (shown.size() >= kMostShown) {
              shown.clear();
            }
            const asset_path found = find_asset_path(path);
            natural_t asked = found.found() ? drvr->begin_asset_load(found.resolved) : 0;
            /// made by a script: there is no file to find, and its path is the one it is held under
            if (const asset* made = asked == 0 ? handler->get_asset_by_virtual_path(path) : nullptr; made != nullptr && made->load_path.empty()) {
              asked = made->id;
            }
            known = shown.insert_or_assign(path, shown_asset{ .id = asked, .asked_at = now }).first;
          }
          id = known->second.id;
        }

        if (!asset_slot(label, id, type, handler, drvr, id == 0 ? std::string_view{ path } : std::string_view{})) {
          return false;
        }
        path = id != 0 ? assets.saved_path_of(id) : std::string{};
        return true;
      }

      namespace {

        bool asset_slot(const std::string_view label, natural_t& asset_id, asset::type type, asset_handler* handler, driver* drvr, const std::string_view missing) {
          OTHER_ASSERT(drvr != nullptr, "property_asset_field('{}') needs a driver", label);
          PROFILE_SECTION("property_asset_field");
          bool changed = false;

          ImGui::PushID(label.data());

          asset_slot_state state = asset_slot_state::EMPTY;
          std::string display = display_name_for(asset_id, handler, state);
          if (asset_id == 0 && !missing.empty()) {
            const size_t slash = missing.find_last_of("/\\");
            display = std::format("Missing: {}", slash == std::string_view::npos ? missing : missing.substr(slash + 1));
            state = asset_slot_state::INVALID;
          }

          begin_property_row(label);

          constexpr float kClearWidth = 20.f;
          const bool show_clear = asset_id != 0 || !missing.empty();
          float button_w = ImGui::CalcItemWidth() - (show_clear ? kClearWidth + 2.f : 0.f);

          ImGui::PushStyleColor(ImGuiCol_Button, colors::rgba_to_imvec4(colors::inspector::kFieldBG));
          ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors::rgba_to_imvec4(colors::inspector::kComponentHeaderHover));
          ImGui::PushStyleColor(ImGuiCol_ButtonActive, colors::rgba_to_imvec4(colors::inspector::kComponentHeaderHover));
          ImGui::PushStyleColor(ImGuiCol_Text, colors::rgba_to_imvec4(display == kGenerated ? colors::kTextDisabled : colors::inspector::kPropertyValueText));
          ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.f, 0.5f));
          ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);

          /// OpenPopup must run outside the row's PushID so it matches BeginPopup below
          bool open_picker = ImGui::Button(display.c_str(), ImVec2(button_w, 0.f));
          note_item(std::format("asset-field:{}", label));

          /// accept drops from the asset browser
          if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* peek = ImGui::AcceptDragDropPayload(kAssetDragDropPayloadType, ImGuiDragDropFlags_AcceptPeekOnly); peek != nullptr) {
              const auto* data = static_cast<const asset_drag_drop_payload*>(peek->Data);
              if (data != nullptr && (type == asset::EMPTY || data->asset_type == type)) {
                state = asset_slot_state::DRAG_HOVER;
              }
            }
            if (const ImGuiPayload* dropped = ImGui::AcceptDragDropPayload(kAssetDragDropPayloadType); dropped != nullptr) {
              const auto* data = static_cast<const asset_drag_drop_payload*>(dropped->Data);
              if (data != nullptr && (type == asset::EMPTY || data->asset_type == type)) {
                natural_t new_id = data->handler_asset_id;
                if (new_id == 0 && data->path[0] != '\0') {
                  new_id = drvr->begin_asset_load(filepath{ data->path });
                }
                if (new_id != 0 && new_id != asset_id) {
                  asset_id = new_id;
                  changed = true;
                }
              }
            }
            ImGui::EndDragDropTarget();
          }

          {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), colors::to_im_col(slot_border_color(state)), 3.f, 0, 1.5f);
          }

          if (show_clear) {
            ImGui::SameLine(0.f, 2.f);
            if (ImGui::Button("x", ImVec2(kClearWidth, 0.f))) {
              asset_id = 0;
              changed = true;
            }
          }

          ImGui::PopStyleVar(2);
          ImGui::PopStyleColor(4);

          end_property_row();

          if (open_picker) {
            ImGui::OpenPopup("##asset_pick");
          }

          ImGui::SetNextWindowSize(ImVec2(420.f, 340.f), ImGuiCond_Appearing);
          if (ImGui::BeginPopup("##asset_pick")) {
            /// one picker popup is open at a time, so a single shared cache is safe
            static char search_buf[128] = {};
            static ostd::vector<picker_entry> entries;

            if (ImGui::IsWindowAppearing()) {
              PROFILE_SECTION("property_asset_field--scan_assets");
              search_buf[0] = '\0';
              entries.clear();
              /// a driver with no database offers what the engine has registered, as before
              if (!collect_from_database(drvr, type, entries)) {
                if (auto* fs = subsystem<file_system>::get(); fs != nullptr) {
                  if (ref<directory> mount = fs->get_mount("assets"); mount != nullptr) {
                    collect_asset_files(mount, mount->absolute_path(), type, entries);
                  }
                }
              }
              std::ranges::sort(entries, [](const picker_entry& a, const picker_entry& b) { return a.name < b.name; });
              ImGui::SetKeyboardFocusHere();
            }

            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##asset_pick_search", "search assets...", search_buf, sizeof(search_buf));
            ImGui::Separator();

            if (ImGui::BeginChild("##asset_pick_list")) {
              PROFILE_SECTION("property_asset_field--list_body");
              if (ImGui::Selectable("<None>")) {
                if (asset_id != 0) {
                  asset_id = 0;
                  changed = true;
                }
                ImGui::CloseCurrentPopup();
              }

              const std::string needle = to_lower(search_buf);
              uint32_t shown = 0;
              for (const auto& entry : entries) {
                if (!needle.empty() &&
                    to_lower(entry.name).find(needle) == std::string::npos &&
                    to_lower(entry.rel_dir).find(needle) == std::string::npos) {
                  continue;
                }
                ++shown;

                std::string row = entry.rel_dir.empty() ? entry.name : std::format("{}  ({})", entry.name, entry.rel_dir);
                const bool picked = ImGui::Selectable(row.c_str());
                note_item(std::format("asset-pick:{}", entry.name));
                if (picked) {
                  const natural_t new_id = drvr->begin_asset_load(entry.abs_path);
                  if (new_id != 0 && new_id != asset_id) {
                    asset_id = new_id;
                    changed = true;
                  }
                  ImGui::CloseCurrentPopup();
                }
              }

              if (shown == 0) {
                const std::string_view type_name = type != asset::EMPTY ? kAssetTypeNames[static_cast<size_t>(type)].display_name : "matching";
                ImGui::TextDisabled("no %.*s assets found", static_cast<int>(type_name.size()), type_name.data());
              }
            }
            ImGui::EndChild();
            ImGui::EndPopup();
          }

          ImGui::PopID();
          return changed;
        }

      }  // namespace

    }  // namespace inspector
  }  // namespace ui
}  // namespace other
