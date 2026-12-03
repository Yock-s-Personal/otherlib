/**
 * \file serialization/prefab_library.hpp
 * the prefabs that have been read, by the file each is. a prefab is read when it is first
 * asked for, and again when its file is not the one that was read
 **/
#ifndef OTHER_SCENE_SERIALIZATION_PREFAB_LIBRARY_HPP
#define OTHER_SCENE_SERIALIZATION_PREFAB_LIBRARY_HPP

#include <filesystem>

#include "core/defines.hpp"
#include "serialization/scene_document.hpp"

namespace other {
  namespace serialization {

    class prefab_library {
     public:
      /// the prefab a file holds. null where the file cannot be read as one, which is
      ///  said in the log once for each time the file is written
      const scene_document* get(const filepath& file);

      /// whether the file is not what was read from it: written since, or gone. false for
      ///  a file that was never read
      bool stale(const filepath& file) const;
      /// the document that was read from a file, whatever the file holds now. null for a
      ///  file never read
      const scene_document* held(const filepath& file) const;

      /// a document in the place of what was read from a file, as what the file now holds:
      ///  for whoever has just written it
      void put(const filepath& file, scene_document doc);
      void forget(const filepath& file);
      void clear();

      /// from here on, a document that another takes the place of is kept until it is
      ///  settled: an editor's open scenes are still made of it, and are made again from
      ///  what differs between the two. a game keeps none
      void keep_replaced(bool keep);
      /// reads again every file that is not what was read from it. true when any was
      bool read_stale();
      /// the files whose document was replaced and not settled since, and for one of
      ///  them the document its scenes are still made of
      ostd::vector<filepath> replaced_files() const;
      const scene_document* replaced(const filepath& file) const;
      void settle(const filepath& file);

     private:
      struct read_prefab {
        opt<scene_document> document = std::nullopt;
        std::filesystem::file_time_type written = {};
        filepath file = {};
        /// the oldest document that was replaced and is not settled
        opt<scene_document> before = std::nullopt;
      };

      /// puts what was read in the place of what was, keeping the one before as asked
      read_prefab& replace(const filepath& file, read_prefab fresh);

      bool keeping = false;

      static std::string key_of(const filepath& file);

      ostd::unordered_map<std::string, read_prefab> read;
    };

    /// the engine's one library, made the first time it is asked for
    prefab_library& prefabs();

  }  // namespace serialization
}  // namespace other

#endif  // OTHER_SCENE_SERIALIZATION_PREFAB_LIBRARY_HPP
