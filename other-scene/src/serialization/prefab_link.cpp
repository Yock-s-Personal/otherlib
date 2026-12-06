/**
 * \file serialization/prefab_link.cpp
 **/
#include "serialization/prefab_link.hpp"

#include <algorithm>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "serialization/component_codec.hpp"

namespace other {
  namespace serialization {
    namespace {

      const component_record* component_of(const ostd::vector<component_record>& components, natural_t key_hash) {
        const auto found = std::ranges::find(components, key_hash, &component_record::key_hash);
        return found != components.end() ? &*found : nullptr;
      }

      /// a payload with the objects it names passed through ids, for a codec that names any
      ostd::vector<uint8_t> renamed(const component_record& component, const ostd::map<natural_t, natural_t>& ids, bool keep_others) {
        const component_codec* codec = find_component_codec(component.key_hash);
        if (codec == nullptr || codec->remap_objects == nullptr) {
          return component.payload;
        }
        return codec->remap_objects(component.payload, ids, keep_others);
      }

      /// what a component of an instance has that the prefab's does not. empty when nothing
      ostd::vector<uint8_t> differing(const component_record& base, const component_record& mine, const ostd::map<natural_t, natural_t>& to_prefab) {
        const component_codec* codec = find_component_codec(mine.key_hash);
        if (codec == nullptr) {
          return std::ranges::equal(base.payload, mine.payload) ? ostd::vector<uint8_t>{} : mine.payload;
        }
        return payload_differs(*codec, base.payload, mine.payload, &to_prefab);
      }

      /// the components of an instance's object that are not as its prefab's object has
      ///  them: of one both have, what differs; one the prefab's lacks, whole
      ostd::vector<component_record> differing_components(const object_record& base, const object_record& mine, const ostd::map<natural_t, natural_t>& to_prefab) {
        ostd::vector<component_record> out = {};
        for (const component_record& component : mine.components) {
          const component_record* had = component_of(base.components, component.key_hash);
          if (had == nullptr) {
            out.push_back(component);
            continue;
          }
          ostd::vector<uint8_t> partial = differing(*had, component, to_prefab);
          if (!partial.empty()) {
            out.push_back({ .key_hash = component.key_hash, .payload = std::move(partial) });
          }
        }
        return out;
      }

      /// the instance that begins at a record: for each object of the prefab, the record
      ///  that was made from it. a record is of the instance when its parent is, it names
      ///  no prefab of its own, and it was made from an object the prefab still has
      ostd::map<natural_t, const object_record*> members_of(const scene_document& doc, size_t top_index, const scene_document& prefab) {
        ostd::map<natural_t, const object_record*> members = {};
        ostd::set<natural_t> inside = {};
        const object_record& top = doc.objects[top_index];
        members[prefab.objects.front().file_id] = &top;
        inside.insert(top.file_id);
        for (size_t i = top_index + 1; i < doc.objects.size(); ++i) {
          const object_record& record = doc.objects[i];
          if (!inside.contains(record.parent_file_id) || !record.prefab.empty() || record.prefab_object == 0) {
            continue;
          }
          if (find_prefab_object(prefab, record.prefab_object) == nullptr || members.contains(record.prefab_object)) {
            continue;
          }
          members[record.prefab_object] = &record;
          inside.insert(record.file_id);
        }
        return members;
      }

      /// whether the records made from a prefab are still the shape it is: one for each of
      ///  its objects, under the one made from that object's parent, with every component
      ///  the prefab's object has
      bool same_shape(const scene_document& prefab, const ostd::map<natural_t, const object_record*>& members) {
        for (const object_record& of_prefab : prefab.objects) {
          const auto made = members.find(of_prefab.file_id);
          if (made == members.end()) {
            return false;
          }
          if (of_prefab.parent_file_id != 0) {
            const auto parent = members.find(of_prefab.parent_file_id);
            if (parent == members.end() || made->second->parent_file_id != parent->second->file_id) {
              return false;
            }
          }
          for (const component_record& component : of_prefab.components) {
            if (component_of(made->second->components, component.key_hash) == nullptr) {
              return false;
            }
          }
        }
        return true;
      }

    }  // namespace

    const object_record* find_prefab_object(const scene_document& prefab, natural_t prefab_object) {
      const auto found = std::ranges::find(prefab.objects, prefab_object, &object_record::file_id);
      return found != prefab.objects.end() ? &*found : nullptr;
    }

    bool has_linked_instances(const scene_document& doc) {
      return std::ranges::any_of(doc.objects, &object_record::linked);
    }

    ostd::map<natural_t, const object_record*> instance_members(const scene_document& whole, size_t top_index, const scene_document& prefab) {
      return members_of(whole, top_index, prefab);
    }

    bool instance_has_shape(const scene_document& prefab, const ostd::map<natural_t, const object_record*>& members) {
      return same_shape(prefab, members);
    }

    scene_document link_instances(const scene_document& whole, const prefab_source_fn& prefab_of, link_report* report, const link_options& options) {
      PROFILE_SECTION("link_instances");
      scene_document out = whole;
      out.objects.clear();

      /// records that are part of a record already written, records whose link is taken
      ///  off, and records of an instance that is left whole with its link
      ostd::set<natural_t> folded = {};
      ostd::set<natural_t> loosened = {};
      ostd::set<natural_t> kept_whole = {};

      for (size_t i = 0; i < whole.objects.size(); ++i) {
        const object_record& record = whole.objects[i];
        if (folded.contains(record.file_id)) {
          continue;
        }
        if (record.prefab.empty() || record.linked) {
          object_record plain = record;
          /// made from a prefab's object and no longer under what that prefab's top made:
          ///  it is an object of its own now
          if (plain.prefab.empty() && !kept_whole.contains(plain.file_id) && (loosened.contains(plain.file_id) || !kept_whole.contains(plain.parent_file_id))) {
            plain.prefab_object = 0;
          }
          if (plain.prefab.empty() && plain.prefab_object != 0) {
            kept_whole.insert(plain.file_id);
          }
          out.objects.push_back(std::move(plain));
          continue;
        }

        if (options.only != nullptr && !options.only->contains(record.file_id)) {
          kept_whole.insert(record.file_id);
          out.objects.push_back(record);
          continue;
        }

        const scene_document* prefab = prefab_of != nullptr ? prefab_of(record.prefab) : nullptr;
        if (prefab == nullptr || prefab->objects.empty()) {
          if (report != nullptr) {
            report->notes.push_back(std::format("'{}' is of the prefab '{}', which cannot be read: it is saved whole, with everything it has.", record.name, record.prefab));
          }
          kept_whole.insert(record.file_id);
          out.objects.push_back(record);
          continue;
        }

        const ostd::map<natural_t, const object_record*> members = members_of(whole, i, *prefab);
        if (options.keep_misshapen && !same_shape(*prefab, members)) {
          kept_whole.insert(record.file_id);
          out.objects.push_back(record);
          continue;
        }
        if (!same_shape(*prefab, members)) {
          if (report != nullptr) {
            report->cut_loose.push_back(record.file_id);
            report->notes.push_back(std::format("'{}' no longer has every object and component its prefab '{}' has, or has them elsewhere: it is cut loose from it.", record.name, record.prefab));
          }
          for (const auto& [of_prefab, made] : members) {
            loosened.insert(made->file_id);
          }
          object_record plain = record;
          plain.prefab.clear();
          plain.prefab_object = 0;
          out.objects.push_back(std::move(plain));
          continue;
        }

        /// compared with the objects it names called as the prefab calls them
        ostd::map<natural_t, natural_t> to_prefab = {};
        for (const auto& [of_prefab, made] : members) {
          to_prefab[made->file_id] = of_prefab;
        }

        object_record top = record;
        top.linked = true;
        top.prefab_object = prefab->objects.front().file_id;
        top.components = differing_components(prefab->objects.front(), record, to_prefab);
        top.differs.clear();
        for (size_t d = 1; d < prefab->objects.size(); ++d) {
          const object_record& of_prefab = prefab->objects[d];
          const object_record& made = *members.at(of_prefab.file_id);
          object_difference differs = { .prefab_object = of_prefab.file_id, .file_id = made.file_id, .kept_id = made.kept_id };
          if (made.name != of_prefab.name) {
            differs.name = made.name;
          }
          if (made.visible != of_prefab.visible) {
            differs.visible = made.visible;
          }
          if (made.active != of_prefab.active) {
            differs.active = made.active;
          }
          if (made.tags != of_prefab.tags) {
            differs.tags = made.tags;
          }
          differs.components = differing_components(of_prefab, made, to_prefab);
          top.differs.push_back(std::move(differs));
          folded.insert(made.file_id);
        }
        out.objects.push_back(std::move(top));
      }
      return out;
    }

    scene_document expand_instances(const scene_document& linked, const prefab_source_fn& prefab_of, ostd::vector<std::string>* warnings) {
      PROFILE_SECTION("expand_instances");
      scene_document out = linked;
      out.objects.clear();

      /// an object a prefab gained since the document was written has no id in it yet
      natural_t next_free = 1;
      for (const object_record& record : linked.objects) {
        next_free = std::max(next_free, record.file_id + 1);
        for (const object_difference& differs : record.differs) {
          next_free = std::max(next_free, differs.file_id + 1);
        }
      }

      for (const object_record& record : linked.objects) {
        if (!record.linked) {
          out.objects.push_back(record);
          continue;
        }

        const scene_document* prefab = prefab_of != nullptr ? prefab_of(record.prefab) : nullptr;
        if (prefab == nullptr || prefab->objects.empty()) {
          if (warnings != nullptr) {
            warnings->push_back(std::format("'{}' is of the prefab '{}', which cannot be read: it is made with only what the scene has for it, and is of no prefab now", record.name, record.prefab));
          }
          object_record alone = record;
          alone.linked = false;
          alone.prefab.clear();
          alone.prefab_object = 0;
          alone.differs.clear();
          out.objects.push_back(std::move(alone));
          continue;
        }

        const natural_t top_of_prefab = prefab->objects.front().file_id;
        ostd::map<natural_t, natural_t> to_document = { { top_of_prefab, record.file_id } };
        for (const object_difference& differs : record.differs) {
          if (differs.file_id != 0 && find_prefab_object(*prefab, differs.prefab_object) != nullptr) {
            to_document[differs.prefab_object] = differs.file_id;
          }
        }
        for (const object_record& of_prefab : prefab->objects) {
          if (!to_document.contains(of_prefab.file_id)) {
            to_document[of_prefab.file_id] = next_free++;
          }
        }

        for (const object_record& of_prefab : prefab->objects) {
          const bool is_top = of_prefab.file_id == top_of_prefab;
          const auto said = std::ranges::find(record.differs, of_prefab.file_id, &object_difference::prefab_object);
          const object_difference* differs = !is_top && said != record.differs.end() ? &*said : nullptr;
          const ostd::vector<component_record>& over = is_top ? record.components : differs != nullptr ? differs->components :
                                                                                                         ostd::vector<component_record>{};

          object_record made = {
            .file_id = to_document.at(of_prefab.file_id),
            .parent_file_id = is_top ? record.parent_file_id : to_document.at(of_prefab.parent_file_id),
            .name = is_top ? record.name : differs != nullptr && differs->name.has_value() ? *differs->name :
                                                                                             of_prefab.name,
            .visible = is_top ? record.visible : differs != nullptr && differs->visible.has_value() ? *differs->visible :
                                                                                                      of_prefab.visible,
            .tags = is_top ? record.tags : differs != nullptr && differs->tags.has_value() ? *differs->tags :
                                                                                             of_prefab.tags,
            .components = {},
            .active = is_top ? record.active : differs != nullptr && differs->active.has_value() ? *differs->active :
                                                                                                   of_prefab.active,
            .prefab = is_top ? record.prefab : std::string{},
            .prefab_object = of_prefab.file_id,
            .kept_id = is_top ? record.kept_id : (differs != nullptr ? differs->kept_id : 0),
          };
          for (const component_record& component : of_prefab.components) {
            /// what the prefab's object names inside the prefab, it names inside the instance
            component_record whole = { .key_hash = component.key_hash, .payload = renamed(component, to_document, /*keep_others=*/false) };
            const component_record* given = component_of(over, component.key_hash);
            const component_codec* codec = find_component_codec(component.key_hash);
            if (given != nullptr) {
              whole.payload = codec != nullptr ? payload_merge(*codec, whole.payload, given->payload) : given->payload;
            }
            made.components.push_back(std::move(whole));
          }
          for (const component_record& given : over) {
            if (component_of(of_prefab.components, given.key_hash) == nullptr) {
              made.components.push_back(given);
            }
          }
          out.objects.push_back(std::move(made));
        }
      }
      return out;
    }

    void strip_prefab_links(scene_document& doc) {
      for (object_record& record : doc.objects) {
        OTHER_ASSERT(!record.linked, "'{}' is written as what differs from a prefab: its link cannot be taken off before it is made whole.", record.name);
        record.prefab.clear();
        record.prefab_object = 0;
      }
    }

    scene_document make_prefab_document(const scene_document& subtree, ostd::map<natural_t, natural_t>* out_ids) {
      PROFILE_SECTION("make_prefab_document");
      scene_document prefab = subtree;
      strip_prefab_links(prefab);

      ostd::map<natural_t, natural_t> ids = {};
      natural_t next = 1;
      for (const object_record& record : prefab.objects) {
        ids[record.file_id] = next++;
      }
      for (object_record& record : prefab.objects) {
        record.file_id = ids.at(record.file_id);
        /// a prefab is a file of its own: none of its objects keeps an id of a scene
        record.kept_id = 0;
        const auto parent = ids.find(record.parent_file_id);
        record.parent_file_id = parent != ids.end() ? parent->second : 0;
        for (component_record& component : record.components) {
          component.payload = renamed(component, ids, /*keep_others=*/false);
        }
      }
      if (out_ids != nullptr) {
        *out_ids = std::move(ids);
      }
      return prefab;
    }

  }  // namespace serialization
}  // namespace other
