/**
 * \file scene/object_tags.hpp
 * what a tag asks of the object it is put on and of the scene it is in. a tag is a text on
 * an object; one with no rule goes on any object, any number of times. the engine reads
 * two tags and has a rule for each, and code that has tags of its own may give them rules
 **/
#ifndef OTHER_SCENE_SCENE_OBJECT_TAGS_HPP
#define OTHER_SCENE_SCENE_OBJECT_TAGS_HPP

#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  class scene;

  struct tag_rule {
    std::string name;
    /// what it is for, said to one who chooses among tags
    std::string says;
    /// what its object must have, in words that follow "it needs": "a camera". empty
    ///  for a tag any object can have
    std::string needs;
    /// whether an object has what it needs. null for a tag any object can have
    bool (*fits)(const scene& in, natural_t object) = nullptr;
    /// how many objects of a scene can have it. 0 for any number
    uint32_t most = 0;
    /// given by itself: an object that comes to fit it, in a scene where no object has
    ///  it, gets it
    bool given = false;
  };

  /// why a tag cannot be put on an object. YES when it can
  enum class tag_answer : uint32_t {
    YES = 0,
    /// the text is nothing a tag can be
    NOT_A_TAG,
    /// the object has it already
    HAS_IT,
    /// the object does not have what the tag needs
    DOES_NOT_FIT,
    /// as many objects of the scene have it as can
    TOO_MANY,
  };

  namespace object_tags {

    /// the camera the scene is seen through
    inline constexpr std::string_view kMainCamera = "main-camera";
    /// the directional light that lights through the environment and casts the shadow
    inline constexpr std::string_view kSun = "sun";

    /// the longest a tag is, in bytes
    inline constexpr size_t kLongestName = 64;

    /// a tag is some text of one line, with nothing but its own letters at its ends
    bool is_name(const std::string_view text);

    /// every rule there is, the engine's first
    const ostd::vector<tag_rule>& rules();
    /// null for a tag with no rule
    const tag_rule* rule_of(const std::string_view tag);
    /// gives a tag a rule, in place of the one it had: for code with tags of its own
    void set_rule(tag_rule rule);

  }  // namespace object_tags

}  // namespace other

#endif  // OTHER_SCENE_SCENE_OBJECT_TAGS_HPP
