/**
 * \file tests/scene/scene_serializer_tests.cpp
 *
 * live scene <-> document conversions and the snapshot store/restore primitive that
 * play/stop restore and editor undo/redo ride on.
 **/
#include <algorithm>
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "serialization/component_codec.hpp"
#include "serialization/scene_serializer.hpp"

#include "dotnet/dotnet_object.hpp"
#include "script/script_object.hpp"
#include "script/scripting_environment.hpp"

#include "object/animation_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/camera_component.hpp"
#include "object/grid_component.hpp"
#include "object/light_component.hpp"
#include "object/render_component.hpp"
#include "object/script_component.hpp"
#include "object/transform.hpp"
#include "scene/scene.hpp"

#include "other_test.hpp"

namespace other {

  class scene_serializer_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }
  };

  using namespace serialization;

  namespace {

    script_object* script_object_of(scene& s, natural_t object_id) {
      const script_component* script = s.try_get_component<script_component>(object_id);
      if (script == nullptr || script->script_object_id < 0) {
        return nullptr;
      }
      return subsystem<scripting_environment>::get()->get_object(script->script_object_id);
    }

    dotnet_object* managed_object_of(scene& s, natural_t object_id) {
      script_object* obj = script_object_of(s, object_id);
      return obj != nullptr ? obj->dotnet_object : nullptr;
    }

    /// a small scene with hierarchy, tags, and a spread of component types
    void populate_test_scene(scene& s) {
      scene_object& parent = s.create_object("Parent");
      s.set_transform(parent.id, transform(glm::vec3(1.f, 2.f, 3.f), glm::quat(1.f, 0.f, 0.f, 0.f), glm::vec3(2.f, 2.f, 2.f)));
      /// as a file has it: the object is no light, and a rule would refuse it the sun
      s.restore_object_tag(parent.id, "sun");

      grid_component grid = {};
      grid.coordinate_system = GRID_COORDINATES_POLAR;
      grid.extent = 33;
      grid.sector_count = 9;
      s.add_component<grid_component>(&parent, std::move(grid));

      scene_object& child = s.create_object("Child", &parent);
      s.set_transform(child.id, transform(glm::vec3(0.f, -1.f, 0.f)));
      child.visible = false;

      point_light_component light = {};
      light.light.position = glm::vec3(2.f, 4.f, 2.f);
      light.light.color = glm::vec4(1.f, 0.44f, 0.77f, 1.f);
      light.light.range = 6.5f;
      s.add_component<point_light_component>(&child, std::move(light));

      spot_light_component spot = {};
      spot.color = glm::vec4(0.25f, 0.5f, 1.f, 1.f);
      spot.intensity = 3.f;
      spot.range = 12.f;
      spot.angle = 70.f;
      spot.inner_angle = 20.f;
      s.add_component<spot_light_component>(&child, std::move(spot));

      s.get_storage().clear_color = glm::vec4(0.5f, 0.25f, 0.125f, 1.f);
    }

    constexpr std::string_view kMadeModel = "assets://models/ground.modelsource";

    /// a file whose ids have gaps and are not in the order its objects are in
    constexpr std::string_view kNumbered = R"(
[scene]
schema-version = 4
name = "Numbered"

[[objects]]
id = 10
name = "Ground"

[[objects]]
id = 35
parent = 10
name = "Lamp"

[[objects]]
id = 20
name = "Box"
)";

    /// what the editor writes at a save: a capture, numbered by the ids its objects keep
    std::string text_for_a_file(scene& s) {
      scene_document doc = capture_scene(s, default_codec_services());
      EXPECT_FALSE(number_by_kept_ids(doc).empty());
      return write_scene_toml(doc);
    }

    natural_t file_id_of(scene& s, const std::string_view name) {
      const scene_object* object = s.find_object(name);
      return object != nullptr ? object->file_id : 0;
    }
    constexpr std::string_view kMadeMaterial = "assets://materials/own.material";
    constexpr std::string_view kFileModel = "resources/meshes/box.glb";

    /// two objects that are drawn: one with what a script made, one with a file's model
    std::string made_asset_scene_text() {
      return std::format(
        "[scene]\n"
        "name = \"made\"\n"
        "\n[[objects]]\n"
        "id = 1\n"
        "name = \"Ground\"\n"
        "\n[objects.components.render]\n"
        "model_asset_id = \"{}\"\n"
        "material_asset_id = \"{}\"\n"
        "\n[[objects]]\n"
        "id = 2\n"
        "name = \"Box\"\n"
        "\n[objects.components.render]\n"
        "model_asset_id = \"{}\"\n",
        kMadeModel, kMadeMaterial, kFileModel);
    }

    /// the paths a document names, each once, in the order it names them
    ostd::vector<std::string> paths_of(const serialization::scene_document& doc) {
      ostd::vector<std::string> paths = {};
      for (const serialization::component_asset_ref& ref : serialization::collect_scene_asset_refs(doc)) {
        paths.push_back(ref.path);
      }
      return paths;
    }

    bool names(const serialization::scene_document& doc, const std::string_view path) {
      const ostd::vector<std::string> paths = paths_of(doc);
      return std::ranges::find(paths, path) != paths.end();
    }

    filepath made_asset_folder() {
      const filepath folder = std::filesystem::temp_directory_path() / "other-scene-made-asset-tests";
      std::filesystem::remove_all(folder);
      std::filesystem::create_directories(folder);
      return folder;
    }

    std::string text_of(const filepath& file) {
      std::ifstream in(file, std::ios::binary);
      return std::string{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    void expect_test_scene_state(scene& s) {
      scene_object* parent = s.find_object(std::string_view{ "Parent" });
      ASSERT_NE(parent, nullptr);
      scene_object* child = s.find_object(std::string_view{ "Child" });
      ASSERT_NE(child, nullptr);

      /// hierarchy
      const scene_object* childs_parent = s.get_parent(child->id);
      ASSERT_NE(childs_parent, nullptr);
      EXPECT_EQ(childs_parent->id, parent->id);

      /// object fields + tags
      EXPECT_FALSE(child->visible);
      EXPECT_TRUE(s.object_has_tag(parent->id, "sun"));

      /// transforms
      const transform& parent_transform = s.get_transform(parent->id);
      EXPECT_EQ(parent_transform.local_position, glm::vec3(1.f, 2.f, 3.f));
      EXPECT_EQ(parent_transform.local_scale, glm::vec3(2.f, 2.f, 2.f));
      const transform& child_transform = s.get_transform(child->id);
      EXPECT_EQ(child_transform.local_position, glm::vec3(0.f, -1.f, 0.f));

      /// components
      grid_component* grid = s.try_get_component<grid_component>(parent->id);
      ASSERT_NE(grid, nullptr);
      EXPECT_EQ(grid->coordinate_system, (uint32_t)GRID_COORDINATES_POLAR);
      EXPECT_EQ(grid->extent, 33u);
      EXPECT_EQ(grid->sector_count, 9u);

      point_light_component* light = s.try_get_component<point_light_component>(child->id);
      ASSERT_NE(light, nullptr);
      EXPECT_EQ(light->light.position, glm::vec3(2.f, 4.f, 2.f));
      EXPECT_EQ(light->light.color, glm::vec4(1.f, 0.44f, 0.77f, 1.f));
      EXPECT_EQ(light->light.range, 6.5f);

      spot_light_component* spot = s.try_get_component<spot_light_component>(child->id);
      ASSERT_NE(spot, nullptr);
      EXPECT_EQ(spot->color, glm::vec4(0.25f, 0.5f, 1.f, 1.f));
      EXPECT_EQ(spot->intensity, 3.f);
      EXPECT_EQ(spot->range, 12.f);
      EXPECT_EQ(spot->angle, 70.f);
      EXPECT_EQ(spot->inner_angle, 20.f);

      /// scene-level state
      EXPECT_EQ(s.get_storage().clear_color, glm::vec4(0.5f, 0.25f, 0.125f, 1.f));
    }

  }  // namespace

  TEST_F(scene_serializer_tests, capture_then_instantiate_reproduces_the_scene) {
    /// the source stays alive on purpose: both scenes then hold the same object names at once
    scene source("Source Scene");
    populate_test_scene(source);
    const scene_document doc = capture_scene(source, default_codec_services());

    EXPECT_EQ(doc.objects.size(), 2u);
    /// parents precede children in the document
    EXPECT_EQ(doc.objects[0].name, "Parent");
    EXPECT_EQ(doc.objects[1].name, "Child");
    EXPECT_EQ(doc.objects[1].parent_file_id, doc.objects[0].file_id);

    scene target("Target Scene");
    instantiate_scene(target, doc, default_codec_services());
    expect_test_scene_state(target);
    expect_test_scene_state(source);

    for (const std::string_view name : { std::string_view{ "Parent" }, std::string_view{ "Child" } }) {
      scene_object* object = target.find_object(name);
      ASSERT_NE(object, nullptr);
      EXPECT_NE(managed_object_of(target, object->id), nullptr) << "'" << name << "' in the target lost its managed object to the source";
    }
  }

  TEST_F(scene_serializer_tests, capture_is_stable_across_a_roundtrip) {
    scene_document doc = {};
    {
      scene source("Source Scene");
      populate_test_scene(source);
      doc = capture_scene(source, default_codec_services());
    }

    scene target("Target Scene");
    instantiate_scene(target, doc, default_codec_services());

    /// a second capture from the instantiated scene must byte-match the first document's
    ///  payloads (ids may differ, so compare component payloads + structure)
    const scene_document doc2 = capture_scene(target, default_codec_services());
    ASSERT_EQ(doc.objects.size(), doc2.objects.size());
    for (size_t i = 0; i < doc.objects.size(); ++i) {
      EXPECT_EQ(doc.objects[i].name, doc2.objects[i].name);
      EXPECT_EQ(doc.objects[i].visible, doc2.objects[i].visible);
      EXPECT_EQ(doc.objects[i].tags, doc2.objects[i].tags);
      ASSERT_EQ(doc.objects[i].components.size(), doc2.objects[i].components.size()) << doc.objects[i].name;
      for (size_t c = 0; c < doc.objects[i].components.size(); ++c) {
        EXPECT_EQ(doc.objects[i].components[c].key_hash, doc2.objects[i].components[c].key_hash);
        EXPECT_EQ(doc.objects[i].components[c].payload, doc2.objects[i].components[c].payload) << doc.objects[i].name;
      }
    }
  }

  TEST_F(scene_serializer_tests, a_camera_read_and_written_again_and_again_is_written_the_same) {
    scene_document doc = {};
    {
      scene source("Camera Source");
      scene_object& eye = source.create_object("Eye");
      source.add_component<camera_component>(&eye);
      camera& made = source.get_component<camera_component>(&eye)->camera;
      made.position = { 0.f, 2.2f, 7.5f };
      made.direction = { 0.f, -0.20791028f, -0.978148f };
      /// angles as a file has them that no look made
      made.euler_angles = { 12.f, 0.f, 0.f };
      doc = capture_scene(source, default_codec_services());
    }

    /// each read is a look the same way: after the first, nothing of the camera changes
    for (int32_t round = 0; round < 4; ++round) {
      scene target(std::format("Camera Target {}", round));
      instantiate_scene(target, doc, default_codec_services());
      scene_object* eye = target.find_object("Eye");
      ASSERT_NE(eye, nullptr);
      const camera& read = target.get_component<camera_component>(eye)->camera;
      EXPECT_NEAR(read.yaw(), -90.f, 1e-3f);
      EXPECT_NEAR(read.pitch(), -12.f, 1e-3f);

      const scene_document next = capture_scene(target, default_codec_services());
      ASSERT_EQ(next.objects.size(), 1u);
      ASSERT_EQ(next.objects[0].components.size(), doc.objects[0].components.size());
      if (round > 0) {
        for (size_t c = 0; c < next.objects[0].components.size(); ++c) {
          EXPECT_EQ(next.objects[0].components[c].payload, doc.objects[0].components[c].payload) << "round " << round;
        }
      }
      doc = next;
    }
  }

  TEST_F(scene_serializer_tests, snapshot_restore_undoes_mutations) {
    scene s("Snapshot Scene");
    populate_test_scene(s);

    const ostd::vector<uint8_t> snapshot = s.capture_snapshot();
    EXPECT_FALSE(snapshot.empty());

    /// mutate everything restorable: move, retag, delete, create
    scene_object* parent = s.find_object(std::string_view{ "Parent" });
    ASSERT_NE(parent, nullptr);
    s.set_transform(parent->id, transform(glm::vec3(9.f, 9.f, 9.f)));
    s.remove_object_tag(parent->id, "sun");
    scene_object* child = s.find_object(std::string_view{ "Child" });
    ASSERT_NE(child, nullptr);
    s.destroy_object(child->id);
    scene_object& imposter = s.create_object("Imposter");
    (void)imposter;
    s.get_storage().clear_color = glm::vec4(0.f);

    s.restore_snapshot(snapshot);

    expect_test_scene_state(s);
    EXPECT_EQ(s.find_object(std::string_view{ "Imposter" }), nullptr);
    /// root + Parent + Child
    EXPECT_EQ(s.get_object_count(), 3u);
  }

  TEST_F(scene_serializer_tests, play_stop_restores_pre_play_state) {
    scene s("Play Scene");
    populate_test_scene(s);

    /// an id held across the play/stop cycle, editor-selection style
    scene_object* pre_play_parent = s.find_object(std::string_view{ "Parent" });
    ASSERT_NE(pre_play_parent, nullptr);
    const natural_t pre_play_parent_id = pre_play_parent->id;
    script_component* pre_play_script = s.try_get_component<script_component>(pre_play_parent_id);
    ASSERT_NE(pre_play_script, nullptr);
    const integer_t pre_play_script_id = pre_play_script->script_object_id;

    s.play();
    EXPECT_TRUE(s.is_playing());

    /// gameplay-style mutations while playing
    scene_object* parent = s.find_object(std::string_view{ "Parent" });
    ASSERT_NE(parent, nullptr);
    s.set_transform(parent->id, transform(glm::vec3(-5.f, 0.f, 12.f)));
    scene_object* child = s.find_object(std::string_view{ "Child" });
    ASSERT_NE(child, nullptr);
    s.destroy_object(child->id);

    s.stop();
    EXPECT_FALSE(s.is_playing());

    expect_test_scene_state(s);

    /// stop's restore reassigns runtime ids: a pre-play id must resolve to null (not live, not
    ///  UB); the object's name is its stable identity, which editor selection re-resolves on
    EXPECT_EQ(s.find_object(pre_play_parent_id), nullptr);
    scene_object* restored_parent = s.find_object(std::string_view{ "Parent" });
    ASSERT_NE(restored_parent, nullptr);
    EXPECT_NE(restored_parent->id, pre_play_parent_id);

    /// stop is a disable, not a remove: the script object survives and rebinds to the
    ///  re-created scene object; Awake/Remove stay reserved for load/unload/reload
    script_component* restored_script = s.try_get_component<script_component>(restored_parent->id);
    ASSERT_NE(restored_script, nullptr);
    EXPECT_EQ(restored_script->script_object_id, pre_play_script_id);
  }

  /// stop hands each managed instance back to the object it belonged to, matched on the
  ///  snapshot's object id; names can repeat, and can change during play
  TEST_F(scene_serializer_tests, play_stop_returns_managed_instances_to_same_named_objects) {
    scene s("Twin Play Scene");
    /// position tells the objects apart: stop reassigns every runtime id
    const auto add_twin = [&s](float x) -> natural_t {
      scene_object& object = s.create_object("Twin");
      s.set_transform(object.id, transform(glm::vec3(x, 0.f, 0.f)));
      return object.id;
    };
    const natural_t left_id = add_twin(-1.f);
    const natural_t right_id = add_twin(1.f);
    const natural_t doomed_id = add_twin(5.f);

    ASSERT_NE(managed_object_of(s, left_id), nullptr);
    ASSERT_NE(managed_object_of(s, right_id), nullptr);
    ASSERT_NE(managed_object_of(s, doomed_id), nullptr);
    const natural_t left_handle = managed_object_of(s, left_id)->handle;
    const natural_t right_handle = managed_object_of(s, right_id)->handle;
    const natural_t doomed_handle = managed_object_of(s, doomed_id)->handle;

    s.play();

    /// renamed during play: still the same object, and the restored name wins
    s.rename_object(right_id, "Renamed");

    /// destroyed during play, and a new object with the same name created. matching by name
    ///  would hand the new object's instance to the restored twin
    s.destroy_object(doomed_id);
    scene_object& spawned = s.create_object("Twin");
    s.set_transform(spawned.id, transform(glm::vec3(9.f, 0.f, 0.f)));
    ASSERT_NE(managed_object_of(s, spawned.id), nullptr);
    const natural_t spawned_handle = managed_object_of(s, spawned.id)->handle;

    s.stop();

    const auto object_at = [&s](float x) -> scene_object* {
      for (const natural_t id : s.get_children_ids(s.root_object().id)) {
        if (s.get_transform(id).local_position.x == x) {
          return s.find_object(id);
        }
      }
      return nullptr;
    };

    /// root + the three twins that existed when play began
    EXPECT_EQ(s.get_object_count(), 4u);
    EXPECT_EQ(object_at(9.f), nullptr);

    scene_object* left = object_at(-1.f);
    ASSERT_NE(left, nullptr);
    ASSERT_NE(managed_object_of(s, left->id), nullptr);
    EXPECT_EQ(managed_object_of(s, left->id)->handle, left_handle);

    scene_object* right = object_at(1.f);
    ASSERT_NE(right, nullptr);
    EXPECT_EQ(right->name, "Twin");
    script_object* right_script = script_object_of(s, right->id);
    ASSERT_NE(right_script, nullptr);
    ASSERT_NE(right_script->dotnet_object, nullptr);
    EXPECT_EQ(right_script->dotnet_object->handle, right_handle);
    EXPECT_EQ(right_script->name, "Twin");

    /// the destroyed twin comes back with a fresh instance: its own died with it, and the
    ///  same-named one created during play is not part of the restored state
    scene_object* restored = object_at(5.f);
    ASSERT_NE(restored, nullptr);
    ASSERT_NE(managed_object_of(s, restored->id), nullptr);
    EXPECT_NE(managed_object_of(s, restored->id)->handle, doomed_handle);
    EXPECT_NE(managed_object_of(s, restored->id)->handle, spawned_handle);
  }

  TEST_F(scene_serializer_tests, animation_component_play_serialize) {
    scene s("Anim Scene");
    scene_object& dancer = s.create_object("Dancer");

    animation_component anim = {};
    anim.clip_name = "walk";
    anim.playing = true;
    anim.looping = false;
    anim.speed = 2.f;
    anim.time = 0.75f;
    s.add_component<animation_component>(&dancer, std::move(anim));

    const ostd::vector<uint8_t> snapshot = s.capture_snapshot();

    /// gameplay-style mutations while "playing"
    animation_component* live = s.try_get_component<animation_component>(dancer.id);
    ASSERT_NE(live, nullptr);
    live->clip_name = "idle";
    live->playing = false;
    live->looping = true;
    live->speed = 1.f;
    live->time = 0.f;
    /// fake resolved runtime state; a restore must never resurrect it
    live->working_pose.positions.push_back(glm::vec3(1.f));

    s.restore_snapshot(snapshot);

    scene_object* restored = s.find_object(std::string_view{ "Dancer" });
    ASSERT_NE(restored, nullptr);
    animation_component* comp = s.try_get_component<animation_component>(restored->id);
    ASSERT_NE(comp, nullptr);

    EXPECT_EQ(comp->clip_name, "walk");
    EXPECT_TRUE(comp->playing);
    EXPECT_FALSE(comp->looping);
    EXPECT_FLOAT_EQ(comp->speed, 2.f);
    /// mid-clip time round-trips - play/stop resumes the pre-play pose
    EXPECT_FLOAT_EQ(comp->time, 0.75f);

    /// runtime state never serializes; the next tick rebuilds it from the resolved clip
    EXPECT_EQ(comp->clip, nullptr);
    EXPECT_EQ(comp->bound_skeleton, nullptr);
    EXPECT_TRUE(comp->working_pose.positions.empty());
    EXPECT_TRUE(comp->binding.joint_of_track.empty());
  }

  TEST_F(scene_serializer_tests, audio_source_component_play_serialize) {
    scene s("Audio Scene");
    scene_object& emitter = s.create_object("Thruster");

    audio_source_component source = {};
    source.playing = true;
    source.looping = true;
    source.volume = 0.75f;
    source.pitch = 1.25f;
    source.bus = 1;
    source.spatial = true;
    source.min_distance = 2.f;
    source.max_distance = 300.f;
    source.doppler_factor = 0.5f;
    s.add_component<audio_source_component>(&emitter, std::move(source));

    const ostd::vector<uint8_t> snapshot = s.capture_snapshot();

    /// gameplay-style mutations while "playing"
    audio_source_component* live = s.try_get_component<audio_source_component>(emitter.id);
    ASSERT_NE(live, nullptr);
    live->playing = false;
    live->looping = false;
    live->volume = 0.1f;
    /// fake bound runtime state; a restore must never resurrect it
    live->voice = 42;
    live->bound_clip_id = 7;
    live->bound_clip_revision = 3;

    s.restore_snapshot(snapshot);

    scene_object* restored = s.find_object(std::string_view{ "Thruster" });
    ASSERT_NE(restored, nullptr);
    audio_source_component* comp = s.try_get_component<audio_source_component>(restored->id);
    ASSERT_NE(comp, nullptr);

    EXPECT_TRUE(comp->playing);
    EXPECT_TRUE(comp->looping);
    EXPECT_FLOAT_EQ(comp->volume, 0.75f);
    EXPECT_FLOAT_EQ(comp->pitch, 1.25f);
    EXPECT_EQ(comp->bus, 1u);
    EXPECT_FLOAT_EQ(comp->min_distance, 2.f);
    EXPECT_FLOAT_EQ(comp->max_distance, 300.f);
    EXPECT_FLOAT_EQ(comp->doppler_factor, 0.5f);

    /// runtime voice state never serializes; the reconciler rebinds next tick
    EXPECT_EQ(comp->voice, 0u);
    EXPECT_EQ(comp->bound_clip_id, 0u);
    EXPECT_EQ(comp->bound_clip_revision, 0u);
  }

  TEST_F(scene_serializer_tests, snapshot_restore_is_repeatable) {
    scene s("Repeat Scene");
    populate_test_scene(s);

    const ostd::vector<uint8_t> snapshot = s.capture_snapshot();
    for (int i = 0; i < 3; ++i) {
      scene_object& junk = s.create_object(std::format("Junk{}", i));
      (void)junk;
      s.restore_snapshot(snapshot);
      expect_test_scene_state(s);
      EXPECT_EQ(s.get_object_count(), 3u) << "iteration " << i;
    }
  }

  /// a file never names what is not a file. the copy a scene keeps over a play is no file,
  ///  and names what a script made so that the scene has it again at the stop
  TEST_F(scene_serializer_tests, an_asset_made_in_memory_is_kept_out_of_a_file_and_in_a_snapshot) {
    const scene_parse_result parsed = parse_scene_toml(made_asset_scene_text());
    ASSERT_TRUE(parsed.document.has_value()) << parsed.error;
    const scene_document& doc = *parsed.document;
    ASSERT_TRUE(names(doc, kMadeModel));
    ASSERT_TRUE(names(doc, kMadeMaterial));

    /// what a snapshot is: the document as bytes, and read again
    const scene_parse_result snapshot = parse_scene_binary(write_scene_binary(doc));
    ASSERT_TRUE(snapshot.document.has_value()) << snapshot.error;
    EXPECT_TRUE(names(*snapshot.document, kMadeModel));
    EXPECT_TRUE(names(*snapshot.document, kMadeMaterial));
    EXPECT_TRUE(names(*snapshot.document, kFileModel));

    const filepath folder = made_asset_folder();
    for (const std::string_view extension : { kSceneTomlExtension, kSceneBinaryExtension }) {
      const filepath file = folder / std::format("made{}", extension);
      ASSERT_TRUE(save_scene_document(doc, file));
      const std::string written = text_of(file);
      EXPECT_EQ(written.find(".modelsource"), std::string::npos) << file;
      EXPECT_EQ(written.find(".material"), std::string::npos) << file;
      EXPECT_NE(written.find(kFileModel), std::string::npos) << file;

      const scene_parse_result read = load_scene_document(file);
      ASSERT_TRUE(read.document.has_value()) << read.error;
      EXPECT_EQ(read.document->objects.size(), 2u);
      EXPECT_EQ(paths_of(*read.document), ostd::vector<std::string>{ std::string{ kFileModel } }) << file;
    }
    /// the document that was saved is as it was: only the file is without them
    EXPECT_TRUE(names(doc, kMadeModel));
    EXPECT_TRUE(names(doc, kMadeMaterial));
    std::filesystem::remove_all(folder);
  }

  /// a file written before these were kept out names one. nothing is looked for by that
  ///  path, by the scene's resolver or the compiler or the component: it is no asset
  TEST_F(scene_serializer_tests, a_file_that_names_an_asset_made_in_memory_is_read_as_naming_none) {
    const filepath folder = made_asset_folder();
    const filepath file = folder / std::format("old{}", kSceneTomlExtension);
    {
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      out << made_asset_scene_text();
    }
    const scene_parse_result read = load_scene_document(file);
    ASSERT_TRUE(read.document.has_value()) << read.error;
    EXPECT_EQ(paths_of(*read.document), ostd::vector<std::string>{ std::string{ kFileModel } });

    /// made of the document, a scene asks for the file's model and for nothing else
    ostd::vector<std::string> asked = {};
    codec_services services = {};
    services.resolve_asset = [&asked](const std::string& path, const filepath&) -> natural_t {
      asked.push_back(path);
      return 77;
    };
    scene s("old");
    instantiate_scene(s, *read.document, services);
    EXPECT_EQ(asked, ostd::vector<std::string>{ std::string{ kFileModel } });
    scene_object* ground = s.find_object(std::string_view{ "Ground" });
    ASSERT_NE(ground, nullptr);
    const render_component* drawn = s.try_get_component<render_component>(ground->id);
    ASSERT_NE(drawn, nullptr);
    EXPECT_EQ(drawn->model_asset_id, 0u);
    EXPECT_EQ(drawn->material_asset_id, 0u);
    scene_object* box = s.find_object(std::string_view{ "Box" });
    ASSERT_NE(box, nullptr);
    ASSERT_NE(s.try_get_component<render_component>(box->id), nullptr);
    EXPECT_EQ(s.try_get_component<render_component>(box->id)->model_asset_id, 77u);
    std::filesystem::remove_all(folder);
  }

  TEST_F(scene_serializer_tests, a_files_ids_are_kept_through_an_undo_a_play_and_a_save) {
    const scene_parse_result parsed = parse_scene_toml(kNumbered);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    /// two scenes of one name are not alive at once: the first is gone before the second
    std::string text = {};
    {
      scene s("Numbered");
      instantiate_scene(s, *parsed.document, default_codec_services());
      EXPECT_EQ(file_id_of(s, "Ground"), 10u);
      EXPECT_EQ(file_id_of(s, "Lamp"), 35u);
      EXPECT_EQ(file_id_of(s, "Box"), 20u);
      EXPECT_EQ(s.root_object().file_id, 0u);
      ASSERT_NE(s.find_object_by_file_id(35), nullptr);
      EXPECT_EQ(s.find_object_by_file_id(35)->name, "Lamp");
      EXPECT_EQ(s.find_object_by_file_id(11), nullptr);

      text = text_for_a_file(s);
      EXPECT_NE(text.find("id = 35\nparent = 10\n"), std::string::npos) << text;
      EXPECT_NE(text.find("id = 20\n"), std::string::npos) << text;

      /// an undo and a redo put a snapshot back: every object is made again, in another slot
      const natural_t lamp_was = s.find_object(std::string_view{ "Lamp" })->id;
      s.restore_snapshot(s.capture_snapshot());
      ASSERT_NE(s.find_object(std::string_view{ "Lamp" }), nullptr);
      EXPECT_NE(s.find_object(std::string_view{ "Lamp" })->id, lamp_was);
      EXPECT_EQ(text_for_a_file(s), text);

      /// and so does a stop, which also takes away what the game made
      s.play();
      EXPECT_EQ(s.create_object("Made In Play").file_id, 36u);
      s.stop();
      EXPECT_EQ(s.find_object(std::string_view{ "Made In Play" }), nullptr);
      EXPECT_EQ(text_for_a_file(s), text);
    }

    /// read from what was written, it is written the same again
    const scene_parse_result again = parse_scene_toml(text);
    ASSERT_TRUE(again.success()) << again.error;
    scene read("Numbered");
    instantiate_scene(read, *again.document, default_codec_services());
    EXPECT_EQ(text_for_a_file(read), text);
  }

  TEST_F(scene_serializer_tests, a_new_object_and_a_copy_get_file_ids_no_object_has) {
    const scene_parse_result parsed = parse_scene_toml(kNumbered);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    scene s("Numbered");
    instantiate_scene(s, *parsed.document, default_codec_services());

    /// one more than the highest the scene has
    EXPECT_EQ(s.create_object("New").file_id, 36u);

    /// an object taken out and put back from what was captured of it has the id it had
    const natural_t lamp = s.find_object(std::string_view{ "Lamp" })->id;
    const scene_document taken = capture_object_subtree(s, lamp, default_codec_services());
    s.destroy_object(lamp);
    EXPECT_EQ(s.find_object_by_file_id(35), nullptr);
    instantiate_subtree(s, taken, s.find_object(std::string_view{ "Ground" }), default_codec_services());
    EXPECT_EQ(file_id_of(s, "Lamp"), 35u);

    /// a copy is beside what it was made from, which has its ids: the copy's are new
    const natural_t ground = s.find_object(std::string_view{ "Ground" })->id;
    const scene_object* copy = s.duplicate_object(ground);
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(s.find_object(ground)->file_id, 10u);
    EXPECT_EQ(copy->file_id, 37u);
    const ostd::vector<uint64_t> under = s.get_children_ids(copy->id);
    ASSERT_EQ(under.size(), 1u);
    EXPECT_EQ(s.find_object(under[0])->file_id, 38u);
    EXPECT_EQ(s.find_object_by_file_id(38), s.find_object(under[0]));

    /// an id is one object's: it is not given to a second that asks for it
    EXPECT_FALSE(s.keep_object_file_id(copy->id, 10));
    EXPECT_EQ(copy->file_id, 37u);
    EXPECT_TRUE(s.keep_object_file_id(copy->id, 90));
    EXPECT_EQ(s.find_object_by_file_id(37), nullptr);
    EXPECT_EQ(s.create_object("Last").file_id, 91u);
  }

  TEST_F(scene_serializer_tests, a_document_that_is_no_capture_of_a_scene_is_not_numbered_again) {
    const scene_parse_result parsed = parse_scene_toml(kNumbered);
    ASSERT_TRUE(parsed.success()) << parsed.error;
    /// what a file says is already the ids its objects keep
    scene_document of_a_file = *parsed.document;
    EXPECT_TRUE(number_by_kept_ids(of_a_file).empty());
    EXPECT_EQ(of_a_file.objects[1].file_id, 35u);
    EXPECT_EQ(of_a_file.objects[1].parent_file_id, 10u);

    /// a snapshot's bytes say both ids of an object, and its parent by the one it had
    scene s("Numbered");
    instantiate_scene(s, *parsed.document, default_codec_services());
    s.restore_snapshot(s.capture_snapshot());
    const scene_parse_result bytes = parse_scene_binary(s.capture_snapshot());
    ASSERT_TRUE(bytes.success()) << bytes.error;
    ASSERT_EQ(bytes.document->objects.size(), 3u);
    const object_record& lamp = bytes.document->objects[1];
    EXPECT_EQ(lamp.name, "Lamp");
    EXPECT_EQ(lamp.kept_id, 35u);
    EXPECT_EQ(lamp.file_id, s.find_object(std::string_view{ "Lamp" })->id);
    EXPECT_EQ(lamp.parent_file_id, s.find_object(std::string_view{ "Ground" })->id);
  }

}  // namespace other
