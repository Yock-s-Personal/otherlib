/**
 * \file tests/scripting/script_asset_tests.cpp
 *
 * an asset a script loads and holds, asked from C#, from Lua and from a program and put
 * side by side: a load asked until it is done and let go, what is refused, each spelling
 * of a path, a component's asset put from a hold, and a material's value set from each
 * language and read from the others
 **/
#include <array>
#include <deque>
#include <fstream>
#include <iterator>
#include <numeric>

#include <glm/glm.hpp>

#include "core/fnv.hpp"
#include "serialization/animation_serializer.hpp"
#include "serialization/component_codec.hpp"

#include "gpu_resource/gpu_buffer.hpp"
#include "gpu_resource/material.hpp"
#include "gpu_resource/mesh.hpp"
#include "gpu_resource/texture.hpp"
#include "model/model_importer.hpp"
#include "model/model_source.hpp"
#include "model/vertex.hpp"
#include "renderer/pipeline_definition.hpp"
#include "renderer/render_pipeline.hpp"

#include "object/animation_component.hpp"
#include "object/audio_source_component.hpp"
#include "object/camera_component.hpp"
#include "object/render_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_text_component.hpp"
#include "scene/asset_hold_tests.hpp"

#include "render/material_declarations.hpp"
#include "scripting/script_assets.hpp"
#include "scripting/script_audio.hpp"
#include "scripting/script_camera.hpp"
#include "scripting/script_pictures.hpp"
#include "scripting/script_pipelines.hpp"

#include "audio/audio_environment.hpp"
#include "audio/audio_test_fixtures.hpp"
#include "script_api_tests.hpp"

namespace other {
  namespace {

    constexpr std::string_view kWalk = "heldassets://walk.oanim";
    constexpr std::string_view kHull = "heldassets://hull.oass";

    constexpr std::string_view kLuaNames =
      "local a, m, o, T, K = Other:Assets(), Other:Material(), Other:Object(), Other:Tell(), Other.Enums.AssetKind\n"
      "local walker = o:WithTagAt('walker', 0)\n"
      "local parts = __other_native.__components.object(walker.native_id)\n";
    /// a program keeps nothing from one run to the next: it finds what an earlier one loaded
    constexpr std::string_view kProgramNames =
      "let walker = object.with_tag_at(\"walker\", 0)\n"
      "let walk = asset.id(\"heldassets://walk.oanim\")\n"
      "let hull = asset.id(\"heldassets://hull.oass\")\n";

    bool has(const std::string& text, const std::string_view part) {
      return text.find(part) != std::string::npos;
    }

  }  // namespace

  class script_asset_tests : public script_api_test {
   protected:
    void SetUp() override {
      script_api_test::SetUp();
      rig.emplace();
      rig->clip("walk");
      rig->material("hull", 0.35f);
      detail::set_assets_for_bindings(rig->handler.get());
    }

    void TearDown() override {
      detail::set_assets_for_bindings(nullptr);
      rig.reset();
      script_api_test::TearDown();
    }

    /// an object with a component of each kind that has an asset, tagged "walker"
    struct walker_scene : bound_scene {
      natural_t walker = 0;

      walker_scene() {
        scene_object& made = s.create_object("Walker");
        walker = made.id;
        s.add_component<animation_component>(&made);
        s.add_component<render_component>(&made);
        s.add_component<audio_source_component>(&made);
        s.add_component<ui_image_component>(&made);
        s.add_component<ui_text_component>(&made);
        EXPECT_TRUE(s.add_object_tag(walker, "walker"));
      }

      natural_t& clip() { return s.get_component<animation_component>(walker)->animation_asset_id; }
      natural_t& material() { return s.get_component<render_component>(walker)->material_asset_id; }
      natural_t& model() { return s.get_component<render_component>(walker)->model_asset_id; }
      natural_t& sound() { return s.get_component<audio_source_component>(walker)->clip_asset_id; }
      natural_t& texture() { return s.get_component<ui_image_component>(walker)->texture_asset_id; }
      natural_t& font() { return s.get_component<ui_text_component>(walker)->font_asset_id; }

      /// no field has anything but the two a test may have put
      bool nothing_refused_was_put() { return model() == 0 && sound() == 0 && texture() == 0 && font() == 0; }
    };

    std::vector<std::string> lua_says(const std::string_view code) {
      return lua_tells(std::format("{}{}", kLuaNames, code));
    }
    std::vector<std::string> program_says(const std::string_view text) {
      return program_tells(std::format("{}{}", kProgramNames, text));
    }

    /// the asset of a file of the folder, when the handler has one
    natural_t asset_of(const std::string_view file) {
      return rig->handler->get_asset_id_from_path(rig->folder / file);
    }

    opt<asset_rig> rig;
  };

  TEST_F(script_asset_tests, a_load_is_asked_and_let_go_from_each_language) {
    walker_scene scene;
    using told = std::vector<std::string>;

    /// each takes a hold of its own on the one asset, and none has it loaded yet
    EXPECT_EQ(lua_says("held = a:Load('heldassets://walk.oanim', K.ANIMATION)\nT:Flag(a:Loaded(held))\nT:Flag(a:Failed(held))\nT:Flag(a:State(held) == Other.Enums.AssetState.LOADING)\n"),
              (told{ "false", "false", "true" }));
    EXPECT_EQ(program_tells("let clip = asset.load(\"heldassets://walk.oanim\", AssetKind.ANIMATION)\ntell flag asset.loaded(clip)\ntell flag asset.failed(clip)\n"
                            "tell flag (asset.state(clip) == AssetState.LOADING)\n"),
              (told{ "false", "false", "true" }));
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 0 }), 1);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Loaded", int32_t{ 0 }), 0);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "State", int32_t{ 0 }), static_cast<int32_t>(asset_state::LOADING));

    const natural_t walk = asset_of("walk.oanim");
    ASSERT_NE(walk, 0u);
    EXPECT_EQ(rig->handler->holds_on(walk), 3u);
    ASSERT_TRUE(rig->loaded(walk));
    EXPECT_EQ(script_assets::path(walk), kWalk);

    EXPECT_EQ(lua_says("T:Flag(a:Loaded(held))\nT:Flag(a:Failed(held))\nT:Text(a:Path(held))\nT:Flag(a:Id('heldassets://walk.oanim') == held)\n"),
              (told{ "true", "false", std::string{ kWalk }, "true" }));
    EXPECT_EQ(program_says("tell flag asset.loaded(walk)\ntell flag asset.failed(walk)\ntell text asset.path(walk)\ntell flag (asset.state(walk) == AssetState.LOADED)\n"),
              (told{ "true", "false", std::string{ kWalk }, "true" }));
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Loaded", int32_t{ 0 }), 1);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Failed", int32_t{ 0 }), 0);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "PathIs", int32_t{ 0 }), 1);

    /// it is loaded until the last of the three has let go
    EXPECT_EQ(lua_says("T:Flag(a:Release(held))\n"), (told{ "true" }));
    EXPECT_EQ(program_says("asset release walk\ntell flag asset.loaded(walk)\n"), (told{ "true" }));
    EXPECT_EQ(rig->handler->holds_on(walk), 1u);
    rig->step();
    EXPECT_TRUE(rig->handler->asset_loaded(walk));
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Release", int32_t{ 0 }), 1);
    ASSERT_TRUE(rig->unloaded(walk));

    /// there is nothing left to let go, and each is told so
    EXPECT_EQ(lua_says("T:Flag((a:Release(held)))\nT:Flag(a:Loaded(held))\n"), (told{ "false", "false" }));
    const opt<program_end> again = run_program(std::format("let clip = asset.load(\"{}\", AssetKind.ANIMATION)\nasset release clip\nasset release clip\n", kWalk));
    ASSERT_TRUE(again.has_value()) << said;
    EXPECT_EQ(rig->handler->holds_on(asset_of("walk.oanim")), 0u);
  }

  TEST_F(script_asset_tests, a_file_of_another_kind_and_a_path_to_nothing_are_refused_in_each) {
    walker_scene scene;

    /// the reason has both kinds in it, and is what the log is given
    std::string why;
    EXPECT_EQ(script_assets::load(kWalk, asset::TEXTURE, &why), 0u);
    EXPECT_TRUE(has(why, "an animation") && has(why, "a texture")) << why;
    why.clear();
    EXPECT_EQ(script_assets::load("heldassets://nothing.oanim", asset::ANIMATION, &why), 0u);
    EXPECT_TRUE(has(why, "nothing.oanim")) << why;
    /// a scene is an asset, and none a script loads
    why.clear();
    EXPECT_EQ(script_assets::load(kWalk, asset::SCENE, &why), 0u);
    EXPECT_TRUE(has(why, "no script loads")) << why;

    EXPECT_EQ(lua_says("local got = a:Load('heldassets://walk.oanim', K.TEXTURE)\nT:Flag(got == nil or got == 0)\n"
                       "got = a:Load('heldassets://nothing.oanim', K.ANIMATION)\nT:Flag(got == nil or got == 0)\n"),
              (std::vector<std::string>{ "true", "true" }));
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 2 }), 0);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 3 }), 0);
    /// a program is given no asset, and goes on
    EXPECT_EQ(program_tells(std::format("let wrong = asset.load(\"{}\", AssetKind.TEXTURE)\ntell flag asset.loaded(wrong)\ntell flag asset.failed(wrong)\n", kWalk)), (std::vector<std::string>{ "false", "true" }));

    EXPECT_EQ(rig->handler->get_num_assets_in_flight(), 0u) << "nothing was loaded to find any of it out";
  }

  TEST_F(script_asset_tests, each_spelling_of_a_path_leads_to_the_same_asset) {
    walker_scene scene;
    const std::string whole = (rig->folder / "walk.oanim").generic_string();

    /// through its mount, and as it is on the disk
    const natural_t by_mount = script_assets::load(kWalk, asset::ANIMATION);
    ASSERT_NE(by_mount, 0u);
    EXPECT_EQ(script_assets::load(whole, asset::ANIMATION), by_mount);
    EXPECT_EQ(script_assets::of_path(kWalk), by_mount);
    EXPECT_EQ(script_assets::of_path(whole), by_mount);
    EXPECT_EQ(rig->handler->holds_on(by_mount), 2u);
    /// and it is saved by the one that is the same on every machine
    EXPECT_EQ(script_assets::path(by_mount), kWalk);

    EXPECT_EQ(lua_says(std::format("local one, two = a:Load('{}', K.ANIMATION), a:Load('{}', K.ANIMATION)\nT:Flag(one == two)\nT:Text(a:Path(two))\na:Release(one)\na:Release(two)\n", kWalk, whole)),
              (std::vector<std::string>{ "true", std::string{ kWalk } }));
    EXPECT_EQ(program_tells(std::format("let one = asset.load(\"{}\", AssetKind.ANIMATION)\nlet two = asset.load(\"{}\", AssetKind.ANIMATION)\ntell text asset.path(two)\n"
                                        "asset release one\nasset release two\n",
                                        kWalk, whole)),
              (std::vector<std::string>{ std::string{ kWalk } }));
    EXPECT_EQ(rig->handler->holds_on(by_mount), 2u);

    /// C#'s setters that take a path read it the same way
    ASSERT_TRUE(rig->loaded(by_mount));
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "PutPath", int32_t{ 0 }), 1);
    EXPECT_EQ(scene.clip(), by_mount);
  }

  TEST_F(script_asset_tests, a_component_takes_what_is_held_and_refuses_another_kind) {
    walker_scene scene;
    const natural_t walk = script_assets::load(kWalk, asset::ANIMATION);
    const natural_t hull = script_assets::load(kHull, asset::MATERIAL);
    ASSERT_TRUE(rig->loaded(walk));
    ASSERT_TRUE(rig->loaded(hull));

    /// Lua: a hold, nothing, and a path as before
    EXPECT_EQ(lua_error(std::format("{}parts:Get('animation_component').animation_asset_id = a:Id('{}')\nparts:Get('render_component').material_asset_id = a:Id('{}')\n", kLuaNames, kWalk, kHull)), "");
    EXPECT_EQ(scene.clip(), walk);
    EXPECT_EQ(scene.material(), hull);
    EXPECT_EQ(lua_says("T:Text(parts:Get('animation_component').animation_asset_id)\n"), (std::vector<std::string>{ std::string{ kWalk } }));
    EXPECT_EQ(lua_error(std::format("{}parts:Get('animation_component').animation_asset_id = nil\n", kLuaNames)), "");
    EXPECT_EQ(scene.clip(), 0u);
    EXPECT_EQ(lua_error(std::format("{}parts:Get('animation_component').animation_asset_id = '{}'\n", kLuaNames, kWalk)), "");
    EXPECT_EQ(scene.clip(), walk);
    for (const auto& [component, field, takes] : { std::tuple{ "render_component", "model_asset_id", "a model" },
                                                   std::tuple{ "audio_source_component", "clip_asset_id", "a sound" },
                                                   std::tuple{ "ui_image_component", "texture_asset_id", "a texture" },
                                                   std::tuple{ "ui_text_component", "font_asset_id", "a font" },
                                                   std::tuple{ "render_component", "material_asset_id", "a material" } }) {
      const std::string refused = lua_error(std::format("{}parts:Get('{}').{} = a:Id('{}')\n", kLuaNames, component, field, kWalk));
      EXPECT_TRUE(has(refused, "an animation") && has(refused, takes)) << component << "." << field << ": " << refused;
    }
    /// a path is of the field's kind before anything is loaded for it
    const std::string wrong_path = lua_error(std::format("{}parts:Get('render_component').model_asset_id = '{}'\n", kLuaNames, kWalk));
    EXPECT_TRUE(has(wrong_path, "an animation") && has(wrong_path, "a model")) << wrong_path;
    EXPECT_TRUE(has(lua_error(std::format("{}parts:Get('animation_component').animation_asset_id = 'heldassets://nothing.oanim'\n", kLuaNames)), "nothing.oanim"));
    EXPECT_EQ(scene.clip(), walk);
    EXPECT_TRUE(scene.nothing_refused_was_put());
    EXPECT_EQ(scene.material(), hull);

    /// a program: the compiler knows the value is an asset, and the row what kind of one
    scene.clip() = 0;
    scene.material() = 0;
    ASSERT_TRUE(run_program(std::format("{}walker.animation.animation_asset_id = walk\nwalker.render.material_asset_id = hull\n", kProgramNames)).has_value()) << said;
    EXPECT_EQ(scene.clip(), walk);
    EXPECT_EQ(scene.material(), hull);
    EXPECT_EQ(program_says("tell flag (walker.animation.animation_asset_id == walk)\ntell flag (walker.render.material_asset_id == walk)\n"), (std::vector<std::string>{ "true", "false" }));
    for (const std::string_view field : { "render.model_asset_id", "audio_source.clip_asset_id", "ui_image.texture_asset_id", "ui_text.font_asset_id", "render.material_asset_id" }) {
      ASSERT_TRUE(run_program(std::format("{}walker.{} = walk\n", kProgramNames, field)).has_value()) << field << ": " << said;
    }
    ASSERT_TRUE(run_program(std::format("{}walker.animation.animation_asset_id = hull\n", kProgramNames)).has_value()) << said;
    EXPECT_TRUE(scene.nothing_refused_was_put());
    EXPECT_EQ(scene.clip(), walk);
    EXPECT_EQ(scene.material(), hull);
    /// and that what takes a number is not given an asset
    EXPECT_TRUE(refused(std::format("{}walker.animation.speed = walk\n", kProgramNames), "asset"));

    /// C#, from holds of its own
    scene.clip() = 0;
    scene.material() = 0;
    ASSERT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 0 }), 1);
    ASSERT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 1 }), 1);
    csharp<void>("AssetApiProbe", "Put", int32_t{ 0 });
    csharp<void>("AssetApiProbe", "Put", int32_t{ 1 });
    EXPECT_EQ(scene.clip(), walk);
    EXPECT_EQ(scene.material(), hull);
    for (int32_t refused = 4; refused <= 9; ++refused) {
      csharp<void>("AssetApiProbe", "Put", refused);
    }
    EXPECT_TRUE(scene.nothing_refused_was_put());
    EXPECT_EQ(scene.clip(), walk);
    EXPECT_EQ(scene.material(), hull);
    csharp<void>("AssetApiProbe", "Put", int32_t{ 2 });
    csharp<void>("AssetApiProbe", "Put", int32_t{ 3 });
    EXPECT_EQ(scene.clip(), 0u);
    EXPECT_EQ(scene.material(), 0u);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "PutPath", int32_t{ 1 }), 1);
    EXPECT_EQ(scene.material(), hull);
  }

  TEST_F(script_asset_tests, what_a_script_let_go_stays_while_a_component_has_it) {
    walker_scene scene;
    rig->handler->set_named_check([&scene](natural_t asset_id) -> bool { return serialization::scene_names_asset(scene.s, asset_id); });

    ASSERT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 0 }), 1);
    const natural_t walk = asset_of("walk.oanim");
    ASSERT_TRUE(rig->loaded(walk));
    csharp<void>("AssetApiProbe", "Put", int32_t{ 0 });
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Release", int32_t{ 0 }), 1);
    rig->handler->sweep_released();
    rig->step();
    EXPECT_TRUE(rig->handler->asset_loaded(walk)) << "the walker still has the clip";
    EXPECT_EQ(lua_says("T:Flag(a:Loaded(a:Id('heldassets://walk.oanim')))\n"), (std::vector<std::string>{ "true" }));

    /// the field is cleared, and at the next look the clip goes
    ASSERT_TRUE(run_program(std::format("{}walker.animation.animation_asset_id = asset.id(\"\")\n", kProgramNames)).has_value()) << said;
    EXPECT_EQ(scene.clip(), 0u);
    rig->handler->sweep_released();
    ASSERT_TRUE(rig->unloaded(walk));
    EXPECT_EQ(script_assets::state(walk), asset_state::UNLOADED);
  }

  TEST_F(script_asset_tests, a_materials_value_is_set_from_each_and_read_from_the_others) {
    walker_scene scene;
    using told = std::vector<std::string>;
    const natural_t hull = script_assets::load(kHull, asset::MATERIAL);
    ASSERT_TRUE(rig->loaded(hull));
    scene.material() = hull;

    /// as the file has it, by each
    EXPECT_EQ(lua_says("local hull = m:Of(walker)\nT:Flag(hull == a:Id('heldassets://hull.oass'))\nT:Number(m:Number(hull, 'roughness'))\nT:Flag(m:Has(hull, 'roughness'))\nT:Flag(m:Has(hull, 'shine'))\n"),
              (told{ "true", "0.3500", "true", "false" }));
    EXPECT_EQ(program_says("tell flag (material.of(walker) == hull)\ntell number material.number(hull, \"roughness\")\ntell flag material.has(hull, \"roughness\")\ntell flag material.has(hull, \"shine\")\n"),
              (told{ "true", "0.3500", "true", "false" }));
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "Roughness"), 0.35f, 1e-6f);

    /// set from Lua
    EXPECT_EQ(lua_says("T:Flag(m:SetNumber(m:Of(walker), 'roughness', 0.5))\n"), (told{ "true" }));
    EXPECT_EQ(program_says("tell number material.number(hull, \"roughness\")\n"), (told{ "0.5000" }));
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "Roughness"), 0.5f, 1e-6f);

    /// set from a program
    ASSERT_TRUE(run_program(std::format("{}material set_number hull \"roughness\" 0.25\nmaterial set_vector hull \"base_color\" [1.0, 0.5, 0.25, 1.0]\n", kProgramNames)).has_value()) << said;
    EXPECT_EQ(lua_says("local hull = m:Of(walker)\nT:Number(m:Number(hull, 'roughness'))\nT:Vec4(m:Vector(hull, 'base_color'))\n"), (told{ "0.2500", "[1.0000, 0.5000, 0.2500, 1.0000]" }));
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "Roughness"), 0.25f, 1e-6f);
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "Colour", int32_t{ 1 }), 0.5f, 1e-6f);

    /// set from C#, of the object's material and read of the same one by a hold
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "SetRoughness", 0.75f), 1);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "SetColour", 0.f, 1.f, 0.f, 0.5f), 1);
    ASSERT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 1 }), 1);
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "HeldRoughness"), 0.75f, 1e-6f);
    EXPECT_EQ(lua_says("local hull = m:Of(walker)\nT:Number(m:Number(hull, 'roughness'))\nT:Vec4(m:Vector(hull, 'base_color'))\n"), (told{ "0.7500", "[0.0000, 1.0000, 0.0000, 0.5000]" }));
    EXPECT_EQ(program_says("tell number material.number(hull, \"roughness\")\ntell vec4 material.vector(hull, \"base_color\")\n"), (told{ "0.7500", "[0.0000, 1.0000, 0.0000, 0.5000]" }));

    /// a value the material did not say is one it says from then on
    EXPECT_EQ(lua_says("local hull = m:Of(walker)\nm:SetVector(hull, 'glow', Vec4.new(1, 2, 3, 4))\nT:Flag(m:Has(hull, 'glow'))\nT:Vec4(m:Vector(hull, 'glow'))\n"), (told{ "true", "[1.0000, 2.0000, 3.0000, 4.0000]" }));

    /// an asset that is no material is refused, and so is one that is not loaded
    const natural_t walk = script_assets::load(kWalk, asset::ANIMATION);
    ASSERT_TRUE(rig->loaded(walk));
    EXPECT_EQ(lua_says("T:Flag((m:SetNumber(a:Id('heldassets://walk.oanim'), 'roughness', 1.0)))\n"), (told{ "false" }));
    EXPECT_EQ(program_says("material set_number walk \"roughness\" 1.0\ntell flag material.has(walk, \"roughness\")\n"), (told{ "false" }));
  }

  namespace {

    /// what the rig's renderer was asked of textures
    struct texture_asks {
      int created = 0;
      int destroyed = 0;
      std::vector<glm::ivec4> written;
    };

    texture_asks& asked_of_textures() {
      static texture_asks asks;
      return asks;
    }

    /// the rig's renderer makes nothing; a texture a script makes is one it is asked for
    void let_the_renderer_make_textures() {
      asked_of_textures() = {};

      using ::testing::_;
      mock_rendering_api* api = static_cast<mock_rendering_api*>(subsystem<renderer_backend>::get()->api().get());
      EXPECT_CALL(*api, create_texture_resource(_, _))
        .Times(testing::AnyNumber())
        .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> texture* {
          static std::deque<texture> textures;  /// stable addresses; callers hold the pointer
          ++asked_of_textures().created;
          return &textures.emplace_back(handle);
        }));
      EXPECT_CALL(*api, destroy_texture_resource(_))
        .Times(testing::AnyNumber())
        .WillRepeatedly(testing::Invoke([](const resource_handle&) -> void { ++asked_of_textures().destroyed; }));
      EXPECT_CALL(*api, set_texture_filter(_, _, _)).Times(testing::AnyNumber());
      EXPECT_CALL(*api, set_texture_wrap_mode(_, _, _, _)).Times(testing::AnyNumber());
      EXPECT_CALL(*api, upload_texture(_, _, _, _, _, _, _, _, _)).Times(testing::AnyNumber());
      EXPECT_CALL(*api, update_texture(_, _, _, _, _, _, _))
        .Times(testing::AnyNumber())
        .WillRepeatedly(testing::Invoke([](const resource_handle&, texture::tex_type, texture::format, const glm::ivec4& rect, bool, const void*, size_t) -> void {
          asked_of_textures().written.push_back(rect);
        }));
    }

  }  // namespace

  TEST_F(script_asset_tests, a_texture_is_made_and_a_copy_of_a_material_carries_it) {
    walker_scene scene;
    let_the_renderer_make_textures();
    renderer_backend* renderer = subsystem<renderer_backend>::get();
    const natural_t hull = script_assets::load(kHull, asset::MATERIAL);
    ASSERT_TRUE(rig->loaded(hull));
    scene.material() = hull;
    const natural_t hull_hash = rig->handler->get_asset_hash(hull);

    /// made and applied: an asset with no file, under the path the script is told
    ASSERT_EQ(csharp<int32_t>("TextureApiProbe", "Make", int32_t{ 4 }, int32_t{ 4 }), 1);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "PathIs"), 1);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "ByteCount"), 64);
    const asset* checker = rig->handler->get_asset_by_virtual_path("assets://textures/probe-checker.texture");
    ASSERT_NE(checker, nullptr);
    const natural_t checker_id = checker->id;
    ASSERT_TRUE(rig->loaded(checker_id));
    const natural_t checker_hash = rig->handler->get_asset_hash(checker_id);
    EXPECT_NE(renderer->get_texture(checker_hash).id, 0u);
    EXPECT_EQ(asked_of_textures().created, 1);

    /// a rectangle of it is written where it is, and its pixels are the script's to read
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "ApplyBand", int32_t{ 1 }, int32_t{ 0 }, int32_t{ 2 }, int32_t{ 4 }), 1);
    ASSERT_EQ(asked_of_textures().written.size(), 1u);
    EXPECT_EQ(asked_of_textures().written.back(), glm::ivec4(1, 0, 2, 4));
    EXPECT_NEAR(csharp<float>("TextureApiProbe", "Red", int32_t{ 1 }, int32_t{ 0 }), 1.f, 1e-6f);
    EXPECT_NEAR(csharp<float>("TextureApiProbe", "Red", int32_t{ 3 }, int32_t{ 0 }), 0.f, 1e-6f);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "OutsideIsRefused"), 1);

    /// a copy of the walker's material carries it, and the walker is drawn with the copy
    ASSERT_EQ(csharp<int32_t>("TextureApiProbe", "CopyAndTexture"), 1);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "OwnPathIs"), 1);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "SlotIsTheTexture"), 1);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "WalkerHasOwn"), 1);
    const asset* own = rig->handler->get_asset_by_virtual_path("assets://materials/probe-own.material");
    ASSERT_NE(own, nullptr);
    const natural_t own_id = own->id;
    EXPECT_EQ(scene.material(), own_id);
    ASSERT_TRUE(rig->loaded(own_id));
    const natural_t own_hash = rig->handler->get_asset_hash(own_id);
    ASSERT_NE(renderer->get_material(own_hash), nullptr);
    ASSERT_NE(renderer->get_material(hull_hash), nullptr);
    ASSERT_TRUE(renderer->get_material(own_hash)->texture_hashes.contains(FNV("albedo")));
    EXPECT_EQ(renderer->get_material(own_hash)->texture_hashes.at(FNV("albedo")), checker_hash);
    /// the material every other object has is as it was
    EXPECT_TRUE(renderer->get_material(hull_hash)->texture_hashes.empty());

    /// what the copy is told, the one it was copied from is not
    EXPECT_NEAR(csharp<float>("TextureApiProbe", "OwnRoughness"), 0.35f, 1e-6f);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "SetOwnRoughness", 0.9f), 1);
    EXPECT_NEAR(csharp<float>("TextureApiProbe", "OwnRoughness"), 0.9f, 1e-6f);
    EXPECT_NEAR(renderer->get_material(hull_hash)->params.at(FNV("roughness")).data.x, 0.35f, 1e-6f);

    /// a path that leads to no texture is refused and the slot is as it was; cleared, it has nothing
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "SetSlotToNothing"), 0);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "SlotIsTheTexture"), 1);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "ClearSlot"), 1);
    EXPECT_FALSE(renderer->get_material(own_hash)->texture_hashes.contains(FNV("albedo")));

    /// another size is another texture, under the hash the first had
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "Resize", int32_t{ 8 }, int32_t{ 2 }), 1);
    EXPECT_EQ(asked_of_textures().created, 2);
    EXPECT_EQ(asked_of_textures().destroyed, 1);
    EXPECT_NE(renderer->get_texture(checker_hash).id, 0u);

    /// a material made of nothing says what it is told in the call after
    EXPECT_NEAR(csharp<float>("TextureApiProbe", "MadeNew", 0.6f), 0.6f, 1e-6f);

    /// both let go
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "Release"), 1);
    EXPECT_TRUE(rig->unloaded(checker_id));
    EXPECT_EQ(renderer->get_texture(checker_hash).id, 0u);
    EXPECT_EQ(csharp<int32_t>("TextureApiProbe", "ReleaseOwn"), 1);
    EXPECT_TRUE(rig->unloaded(own_id));
    EXPECT_EQ(renderer->get_material(own_hash), nullptr);
  }

  TEST_F(script_asset_tests, a_camera_is_given_a_texture_a_script_made_to_draw_into) {
    walker_scene scene;
    let_the_renderer_make_textures();
    scene.s.add_component<camera_component>(scene.s.find_object(scene.walker));
    camera_component* camera = scene.s.get_component<camera_component>(scene.walker);
    ASSERT_NE(camera, nullptr);
    EXPECT_TRUE(scene.s.target_cameras().empty());

    /// a texture not yet applied is applied, and is the camera's
    ASSERT_EQ(csharp<int32_t>("RenderApiProbe", "DrawInto"), 1);
    const asset* screen = rig->handler->get_asset_by_virtual_path("assets://textures/probe-screen.texture");
    ASSERT_NE(screen, nullptr);
    const natural_t screen_id = screen->id;
    EXPECT_EQ(camera->target_asset_id, screen_id);
    ASSERT_EQ(scene.s.target_cameras().size(), 1u);
    EXPECT_EQ(scene.s.target_cameras().front(), camera);

    /// an asset of another kind, a file's, and an object with no camera are refused
    const natural_t hull = script_assets::load(kHull, asset::MATERIAL);
    ASSERT_TRUE(rig->loaded(hull));
    EXPECT_FALSE(script_camera::set_target(scene.walker, hull));
    EXPECT_FALSE(script_camera::set_target(scene.s.create_object("Bare").id, screen_id));
    EXPECT_EQ(camera->target_asset_id, screen_id);
    EXPECT_EQ(script_camera::target(scene.walker), screen_id);

    /// given nothing, it draws into nothing
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "DrawIntoNothing"), 1);
    EXPECT_EQ(camera->target_asset_id, 0u);
    EXPECT_TRUE(scene.s.target_cameras().empty());

    /// the texture let go while the camera has it: the camera is left with its id, which
    ///  whatever draws finds no asset under
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "DrawIntoAndLetGo"), 1);
    EXPECT_TRUE(rig->unloaded(screen_id));
    EXPECT_EQ(camera->target_asset_id, screen_id);
  }

  TEST_F(script_asset_tests, a_texture_asked_read_back_waits_for_a_frame_and_is_let_go_when_the_play_ends) {
    walker_scene scene;
    let_the_renderer_make_textures();
    ASSERT_EQ(csharp<int32_t>("TextureApiProbe", "Make", int32_t{ 4 }, int32_t{ 4 }), 1);
    const asset* checker = rig->handler->get_asset_by_virtual_path("assets://textures/probe-checker.texture");
    ASSERT_NE(checker, nullptr);
    const natural_t checker_id = checker->id;
    std::array<uint8_t, 64> pixels{};

    /// nothing is asked of it yet; a file's asset and no asset are never read back
    EXPECT_EQ(script_pictures::take_read(checker_id, pixels, {}), script_pictures::read_state::NONE);
    const natural_t hull = script_assets::load(kHull, asset::MATERIAL);
    ASSERT_TRUE(rig->loaded(hull));
    EXPECT_FALSE(script_pictures::read_back(hull, false));
    EXPECT_FALSE(script_pictures::read_back(0, false));

    /// asked, it is on its way until a frame has been drawn, and the play's end lets it go
    ASSERT_TRUE(script_pictures::read_back(checker_id, true));
    EXPECT_EQ(script_pictures::take_read(checker_id, pixels, {}), script_pictures::read_state::WAITING);
    ASSERT_TRUE(script_pictures::read_back(checker_id, false));
    EXPECT_EQ(script_pictures::take_read(checker_id, pixels, {}), script_pictures::read_state::WAITING);
    script_pictures::end_play();
    EXPECT_EQ(script_pictures::take_read(checker_id, pixels, {}), script_pictures::read_state::NONE);

    /// a picture of the game at a path that leads nowhere is refused as it is asked
    EXPECT_FALSE(script_pictures::capture("").empty());
    EXPECT_EQ(script_pictures::capturing(), 0u);
  }

  TEST_F(script_asset_tests, what_a_script_made_is_written_as_files_the_importers_read_back) {
    walker_scene scene;
    const filepath written = rig->folder / "written";
    ASSERT_FALSE(std::filesystem::exists(written));

    /// a texture and a sound are read back by the probe, through the engine's importers
    EXPECT_EQ(csharp<int32_t>("AssetWriteProbe", "SaveTexture"), 1);
    EXPECT_EQ(csharp<int32_t>("AssetWriteProbe", "SaveSound"), 1);

    /// a mesh is the model it was: its two parts, its points where they were, and a
    ///  texture's first row at the top of it
    ASSERT_EQ(csharp<int32_t>("AssetWriteProbe", "SaveMesh"), 1);
    model_import_result model = import(written / "made.glb");
    ASSERT_TRUE(model.data.has_value()) << model.error;
    EXPECT_EQ(model.data->submeshes.size(), 2u);
    EXPECT_EQ(model.data->indices.size(), 2u);
    EXPECT_FLOAT_EQ(model.data->bounds.max.x, 2.f);
    EXPECT_FLOAT_EQ(model.data->bounds.max.y, 3.f);
    ASSERT_FALSE(model.data->vertices.empty());
    for (const vertex& point : model.data->vertices) {
      EXPECT_FLOAT_EQ(point.tex_coord.x, point.position.x / 2.f);
      EXPECT_FLOAT_EQ(point.tex_coord.y, 1.f - point.position.y / 3.f);
      EXPECT_FLOAT_EQ(point.normal.z, 1.f);
    }

    /// a clip is its keys, with nothing made of it in the engine
    ASSERT_EQ(csharp<int32_t>("AssetWriteProbe", "SaveClip"), 1);
    const serialization::clip_parse_result clip = serialization::load_animation_clip(written / "made.oanim");
    ASSERT_TRUE(clip.success()) << clip.error;
    EXPECT_FLOAT_EQ(clip.clip->duration, 2.f);
    ASSERT_EQ(clip.clip->joint_tracks.size(), 1u);
    EXPECT_EQ(clip.clip->joint_tracks[0].joint_name, "arm");
    ASSERT_EQ(clip.clip->joint_tracks[0].position_keyframes.size(), 2u);
    EXPECT_FLOAT_EQ(clip.clip->joint_tracks[0].position_keyframes[1].value.y, 4.f);

    /// a material is a file of declarations a material is read from, and names its
    ///  texture's file from its own folder, as the loader reads it
    ASSERT_EQ(csharp<int32_t>("AssetWriteProbe", "SaveMaterial"), 1);
    const material_parse_result declared = read_material_declarations(written / "materials" / "made.oass");
    ASSERT_TRUE(declared.success()) << declared.error;
    ASSERT_EQ(declared.mat->texture_paths.size(), 1u);
    EXPECT_EQ(declared.mat->texture_paths.begin()->second, "../made.png");

    EXPECT_EQ(csharp<int32_t>("AssetWriteProbe", "WriteText"), 1);
    EXPECT_EQ(csharp<int32_t>("AssetWriteProbe", "Refused"), 1);
    EXPECT_FALSE(std::filesystem::exists(written / "empty.glb"));
  }

  TEST_F(script_asset_tests, a_pass_is_given_a_value_by_a_script_over_its_files_until_cleared) {
    walker_scene scene;
    pipeline_definition def;
    def.name = "probe-pipeline";
    pipeline_pass_definition light;
    light.name = "probe-light";
    pipeline_pass_definition tone;
    tone.name = "probe-tone";
    tone.uniforms[FNV("probe-tone.OE_exposure")] = pass_uniform_definition{ .pass_name = "probe-tone", .name = "OE_exposure", .val = value{ 0.6f } };
    def.passes.push_back(light);
    def.passes.push_back(tone);
    render_pipeline held{ def };
    render_pipeline* const pipelines[] = { &held };
    detail::set_pipelines_for_bindings(pipelines);

    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "NamesAre"), 1);

    /// what the file sets is read until a script sets another, and again once that is cleared
    EXPECT_NEAR(csharp<float>("RenderApiProbe", "Exposure"), 0.6f, 1e-6f);
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "SetExposure", 1.5f), 1);
    EXPECT_NEAR(csharp<float>("RenderApiProbe", "Exposure"), 1.5f, 1e-6f);
    ASSERT_TRUE(held.pass_value("probe-tone", "OE_exposure").has_value());
    EXPECT_EQ(held.pass_value("probe-tone", "OE_exposure")->type(), value_type::FLOAT);
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "SetExposureOfAnotherKind"), 0);
    EXPECT_NEAR(csharp<float>("RenderApiProbe", "Exposure"), 1.5f, 1e-6f);
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "ClearExposure"), 1);
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "ClearExposure"), 0);
    EXPECT_NEAR(csharp<float>("RenderApiProbe", "Exposure"), 0.6f, 1e-6f);

    /// each kind under a name the file does not set, and nothing where there is no pass
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "SetEachKind"), 1);
    ASSERT_TRUE(held.pass_value("probe-light", "steps").has_value());
    EXPECT_EQ(held.pass_value("probe-light", "steps")->type(), value_type::INT32);
    ASSERT_TRUE(held.pass_value("probe-light", "tint").has_value());
    EXPECT_EQ(held.pass_value("probe-light", "tint")->type(), value_type::VEC3);
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "SetWhereThereIsNone"), 0);
    EXPECT_FALSE(held.pass_value("nothing", "tint").has_value());

    /// all of it cleared at once, as a play's stop does
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "SetExposure", 2.f), 1);
    EXPECT_EQ(csharp<int32_t>("RenderApiProbe", "ClearAll"), 1);
    EXPECT_NEAR(csharp<float>("RenderApiProbe", "Exposure"), 0.6f, 1e-6f);
    EXPECT_FALSE(held.pass_value("probe-light", "tint").has_value());

    detail::set_pipelines_for_bindings({});
  }

  TEST_F(script_asset_tests, a_file_is_read_whole_by_its_path) {
    std::ifstream file{ rig->folder / "hull.oass", std::ios::binary };
    const std::string on_disk{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    ASSERT_FALSE(on_disk.empty());
    const int32_t sum = std::accumulate(on_disk.begin(), on_disk.end(), int32_t{ 0 }, [](int32_t so_far, char one) -> int32_t { return so_far + static_cast<uint8_t>(one); });

    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Read", int32_t{ 0 }, int32_t{ 0 }), static_cast<int32_t>(on_disk.size()));
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Read", int32_t{ 0 }, int32_t{ 1 }), sum);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Read", int32_t{ 0 }, int32_t{ 2 }), 1);
    /// a path that leads to no file, and the file before it is not what is given for it
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Read", int32_t{ 1 }, int32_t{ 0 }), -1);
  }

  TEST_F(script_asset_tests, a_hold_is_read_again_from_its_file) {
    ASSERT_EQ(csharp<int32_t>("AssetApiProbe", "Load", int32_t{ 1 }), 1);
    const natural_t hull = asset_of("hull.oass");
    ASSERT_TRUE(rig->loaded(hull));
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "HeldRoughness"), 0.35f, 1e-6f);

    /// the file is written again: the material is as it was until the hold is told
    rig->material("hull", 0.8f);
    for (int i = 0; i < 20; ++i) {
      rig->step();
    }
    EXPECT_NEAR(csharp<float>("AssetApiProbe", "HeldRoughness"), 0.35f, 1e-6f);

    ASSERT_EQ(csharp<int32_t>("AssetApiProbe", "Reload", int32_t{ 1 }), 1);
    EXPECT_TRUE(rig->pump([this, hull]() -> bool {
      return rig->handler->get_asset_state(hull) == asset_state::LOADED && std::abs(csharp<float>("AssetApiProbe", "HeldRoughness") - 0.8f) < 1e-6f;
    }));

    /// a hold that was let go has nothing to read again
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Release", int32_t{ 1 }), 1);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Reload", int32_t{ 1 }), 0);
  }

  TEST_F(script_asset_tests, a_mesh_a_script_made_is_let_go_by_its_name) {
    /// the rig's renderer makes nothing; a mesh is one it is asked for
    using ::testing::_;
    mock_rendering_api* api = static_cast<mock_rendering_api*>(subsystem<renderer_backend>::get()->api().get());
    EXPECT_CALL(*api, create_mesh_resource(_, _))
      .Times(testing::AnyNumber())
      .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> mesh* {
        static std::deque<mesh> meshes;  /// stable addresses; callers hold the pointer
        return &meshes.emplace_back(handle);
      }));
    EXPECT_CALL(*api, create_buffer_resource(_, _))
      .Times(testing::AnyNumber())
      .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> gpu_buffer* {
        static std::deque<gpu_buffer> buffers;  /// stable addresses; callers hold the pointer
        return &buffers.emplace_back(handle);
      }));
    EXPECT_CALL(*api, destroy_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, bind_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, unbind_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, destroy_buffer_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, bind_buffer_resource(_, _)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, unbind_buffer_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, set_mesh_vertex_attributes(_, _)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, buffer_data(_, _, _, _)).Times(testing::AnyNumber());

    /// as a RenderComponent makes one when it is given a Mesh
    std::vector<vertex> vertices(3);
    vertices[1].position = { 1.f, 0.f, 0.f };
    vertices[2].position = { 0.f, 1.f, 0.f };
    const std::vector<index> indices = { { .v0 = 0, .v1 = 1, .v2 = 2 } };
    const natural_t made = rig->handler->add_model_source_asset("probe-mesh", vertices, indices);
    ASSERT_NE(made, 0u);
    ASSERT_TRUE(rig->loaded(made));
    const natural_t hash = rig->handler->get_asset_hash(made);
    ASSERT_NE(subsystem<renderer_backend>::get()->get_model_source(hash), nullptr);

    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ReleaseMesh", int32_t{ 1 }), 0) << "nothing was made under that name";
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ReleaseMesh", int32_t{ 0 }), 1);
    EXPECT_TRUE(rig->unloaded(made));
    EXPECT_EQ(subsystem<renderer_backend>::get()->get_model_source(hash), nullptr);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ReleaseMesh", int32_t{ 0 }), 0) << "it was let go already";
  }

  /// a mesh made by a script with no component: in parts, its normals and tangents found
  ///  for it, applied, and applied again with what it is drawn as changed at once
  TEST_F(script_asset_tests, a_mesh_a_script_made_in_parts_is_applied_with_no_component_and_again) {
    using ::testing::_;
    mock_rendering_api* api = static_cast<mock_rendering_api*>(subsystem<renderer_backend>::get()->api().get());
    EXPECT_CALL(*api, create_mesh_resource(_, _))
      .Times(testing::AnyNumber())
      .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> mesh* {
        static std::deque<mesh> meshes;  /// stable addresses; callers hold the pointer
        return &meshes.emplace_back(handle);
      }));
    EXPECT_CALL(*api, create_buffer_resource(_, _))
      .Times(testing::AnyNumber())
      .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> gpu_buffer* {
        static std::deque<gpu_buffer> buffers;  /// stable addresses; callers hold the pointer
        return &buffers.emplace_back(handle);
      }));
    EXPECT_CALL(*api, destroy_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, bind_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, unbind_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, destroy_buffer_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, bind_buffer_resource(_, _)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, unbind_buffer_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, set_mesh_vertex_attributes(_, _)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, buffer_data(_, _, _, _)).Times(testing::AnyNumber());

    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "MeshInParts"), 0) << "the number is the step that was not as it should be";

    const asset* made = rig->handler->get_asset_by_virtual_path(filepath{ rig->handler->memory_asset_path(asset::MODEL_SOURCE, "probe-parts") });
    ASSERT_NE(made, nullptr);
    const natural_t id = made->id;
    ASSERT_TRUE(rig->loaded(id));
    const natural_t hash = rig->handler->get_asset_hash(id);
    {
      const ref<model_source> source = subsystem<renderer_backend>::get()->get_model_source(hash);
      ASSERT_NE(source, nullptr);
      const model_data& data = source->source_data();
      EXPECT_EQ(data.vertices.size(), 4u);
      ASSERT_EQ(data.submeshes.size(), 2u);
      EXPECT_EQ(data.submeshes[0].idx_cnt, 3u);
      EXPECT_EQ(data.submeshes[1].base_idx, 3u);
      /// the second part's material is one the script made
      ASSERT_EQ(data.submesh_material_assets.size(), 2u);
      EXPECT_EQ(data.submesh_material_assets[0], 0u);
      EXPECT_NE(data.submesh_material_assets[1], 0u);
      EXPECT_TRUE(rig->handler->asset_exists(data.submesh_material_assets[1]));
      /// as the script found them: the square faces +z, and its texture runs along x
      EXPECT_NEAR(data.vertices[0].normal.z, 1.f, 1e-4f);
      EXPECT_NEAR(data.vertices[0].tangent.x, 1.f, 1e-4f);
    }

    /// one triangle of it, under the same name: there with nothing run between
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "MeshAgain"), 1);
    const ref<model_source> again = subsystem<renderer_backend>::get()->get_model_source(hash);
    ASSERT_NE(again, nullptr);
    EXPECT_EQ(again->source_data().indices.size(), 1u);
    EXPECT_EQ(again->source_data().submeshes.size(), 1u);
    EXPECT_TRUE(rig->handler->asset_loaded(id));
  }

  /// a sound made by a script from samples: applied, measured and played once in the one
  ///  call, made again under its name, and a sound file's samples read. on the audio's
  ///  own clock for tests
  TEST_F(script_asset_tests, a_sound_a_script_made_from_samples_is_played_and_made_again) {
    audio_environment* env = subsystem<audio_environment>::get();
    ASSERT_NE(env, nullptr);
    audio_config config{};
    config.force_pump_mode = true;
    ASSERT_TRUE(env->initialize(config));
    struct env_guard {
      ~env_guard() {
        detail::set_audio_for_bindings(nullptr);
        subsystem<audio_environment>::shutdown();
      }
    } ___env_guard;
    detail::set_audio_for_bindings(env);
    /// a quarter second of two channels, for the script to read
    ASSERT_TRUE(write_test_wav(rig->folder / "tone.wav", 0.25f, 8000, 2));

    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipFromSamples"), 0) << "the number is the step that was not as it should be";

    const asset* made = rig->handler->get_asset_by_virtual_path(filepath{ rig->handler->memory_asset_path(asset::AUDIO, "probe-tone") });
    ASSERT_NE(made, nullptr);
    const natural_t id = made->id;
    ASSERT_TRUE(rig->loaded(id));
    const natural_t hash = rig->handler->get_asset_hash(id);
    {
      const audio_clip* clip = env->get_clip(hash);
      ASSERT_NE(clip, nullptr);
      EXPECT_EQ(clip->channels, 1u);
      EXPECT_EQ(clip->sample_rate, 8000u);
      EXPECT_EQ(clip->frames, 2000u);
      EXPECT_FLOAT_EQ(clip->default_gain, 0.5f);
      EXPECT_EQ(clip->loop.start_frame, 500u);
      EXPECT_EQ(clip->loop.end_frame, 1500u);
      ASSERT_EQ(clip->pcm.size(), 2000u);
      EXPECT_FLOAT_EQ(clip->pcm[3], 0.75f);
    }
    /// the sound the script played once
    EXPECT_EQ(env->live_voice_count(), 1u);

    /// twice as long, under the same name: there with nothing run between, and the voice gone
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipAgain"), 1);
    {
      const audio_clip* clip = env->get_clip(hash);
      ASSERT_NE(clip, nullptr);
      EXPECT_EQ(clip->frames, 4000u);
      EXPECT_FLOAT_EQ(clip->default_gain, 1.f);
      EXPECT_EQ(clip->loop.end_frame, 0u);
    }
    EXPECT_EQ(env->live_voice_count(), 0u);
    EXPECT_TRUE(rig->handler->asset_loaded(id));

    /// let go by the script, and the audio has it no more
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipRelease"), 1);
    EXPECT_TRUE(rig->pump([this, id]() -> bool { return !rig->handler->asset_loaded(id) && !rig->handler->asset_loading(id); }));
    EXPECT_EQ(env->get_clip(hash), nullptr);
  }

  /// a rigged model's bones found, read and held by a script, and a clip the script made
  ///  of keys played on it in the frame it was made, made again with other bones, let go
  TEST_F(script_asset_tests, a_script_holds_a_bone_and_plays_a_clip_it_made_of_keys) {
    using ::testing::_;
    mock_rendering_api* api = static_cast<mock_rendering_api*>(subsystem<renderer_backend>::get()->api().get());
    EXPECT_CALL(*api, create_mesh_resource(_, _))
      .Times(testing::AnyNumber())
      .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> mesh* {
        static std::deque<mesh> meshes;  /// stable addresses; callers hold the pointer
        return &meshes.emplace_back(handle);
      }));
    EXPECT_CALL(*api, create_buffer_resource(_, _))
      .Times(testing::AnyNumber())
      .WillRepeatedly(testing::Invoke([](const resource_handle& handle, resource_type) -> gpu_buffer* {
        static std::deque<gpu_buffer> buffers;  /// stable addresses; callers hold the pointer
        return &buffers.emplace_back(handle);
      }));
    EXPECT_CALL(*api, destroy_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, bind_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, unbind_mesh_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, destroy_buffer_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, bind_buffer_resource(_, _)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, unbind_buffer_resource(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, set_mesh_vertex_attributes(_, _)).Times(testing::AnyNumber());
    EXPECT_CALL(*api, buffer_data(_, _, _, _)).Times(testing::AnyNumber());

    const natural_t model = rig->handler->load_asset(filepath{ "tests/resources/models/bone-test-2-1.glb" });
    ASSERT_NE(model, 0u);
    ASSERT_TRUE(rig->loaded(model));

    bound_scene bound;
    scene& s = bound.s;
    scene_object& made = s.create_object("Walker");
    const natural_t walker = made.id;
    {
      render_component render = {};
      render.model_asset_id = model;
      s.add_component<render_component>(&made, std::move(render));
      s.add_component<animation_component>(&made);
    }
    /// the model is the object's once it has been drawn
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Bones", int32_t{ 0 }), 0);
    s.prepare_render_data(rig->handler);
    s.play();
    s.update(0.1, rig->handler);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Bones", int32_t{ 0 }), 2);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Bones", int32_t{ 1 }), 0) << "the number is the step that was not as it should be";
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "BoneParentOf", int32_t{ 1 }), s.try_get_component<render_component>(walker)->obj_model.source->source_data().skel.joints[1].parent);
    /// a bone's place in the world goes with its object
    s.set_transform(walker, transform{ { 3.f, 0.f, 0.f } });
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "Bones", int32_t{ 2 }), 0);
    s.set_transform(walker, transform{ { 0.f, 0.f, 0.f } });

    /// held with no clip: the pose made next has it
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "HoldBone", int32_t{ 0 }), 0);
    s.update(0.1, rig->handler);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "HoldBone", int32_t{ 1 }), 0);
    animation_component* animation = s.try_get_component<animation_component>(walker);
    ASSERT_NE(animation, nullptr);
    EXPECT_TRUE(animation->held_joints.empty());

    /// a clip of keys, the object's in the call that made it
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipOfKeys"), 0) << "the number is the step that was not as it should be";
    const asset* clip_asset = rig->handler->get_asset_by_virtual_path(filepath{ rig->handler->memory_asset_path(asset::ANIMATION, "probe-wave") });
    ASSERT_NE(clip_asset, nullptr);
    const natural_t id = clip_asset->id;
    const natural_t hash = rig->handler->get_asset_hash(id);
    EXPECT_EQ(animation->animation_asset_id, id);
    {
      const animation_clip* clip = subsystem<renderer_backend>::get()->get_animation(hash);
      ASSERT_NE(clip, nullptr);
      EXPECT_EQ(clip->name, "probe-wave");
      EXPECT_FLOAT_EQ(clip->duration, 1.f);
      ASSERT_EQ(clip->joint_tracks.size(), 1u);
      /// added last first, and kept in time's order
      ASSERT_EQ(clip->joint_tracks[0].rotation_keyframes.size(), 2u);
      EXPECT_FLOAT_EQ(clip->joint_tracks[0].rotation_keyframes[0].t, 0.f);
      EXPECT_FLOAT_EQ(clip->joint_tracks[0].rotation_keyframes[1].t, 1.f);
    }
    /// played before its asset has been through a load
    s.update(0.5, rig->handler);
    ASSERT_NE(animation->clip, nullptr);
    EXPECT_EQ(animation->clip->name, "probe-wave");
    EXPECT_FLOAT_EQ(animation->time, 0.5f);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipPose", int32_t{ 45 }), 0);
    ASSERT_TRUE(rig->loaded(id));

    /// made again with two bones where it had one: the same asset, and the object goes on with it
    animation->playing = false;
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipOfKeysAgain"), 1);
    {
      const animation_clip* clip = subsystem<renderer_backend>::get()->get_animation(hash);
      ASSERT_NE(clip, nullptr);
      EXPECT_EQ(clip->joint_tracks.size(), 2u);
      EXPECT_FLOAT_EQ(clip->duration, 2.f);
    }
    s.update(0.1, rig->handler);
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipPose", int32_t{ 30 }), 0);
    ASSERT_EQ(animation->working_pose.size(), 2u);
    EXPECT_NEAR(animation->working_pose.positions[0].y, 2.f, 1e-4f);
    EXPECT_TRUE(rig->handler->asset_loaded(id));

    /// taken off the object and let go by the script: the renderer has it no more
    EXPECT_EQ(csharp<int32_t>("AssetApiProbe", "ClipOfKeysRelease"), 1);
    EXPECT_EQ(animation->animation_asset_id, 0u);
    EXPECT_TRUE(rig->unloaded(id));
    EXPECT_EQ(subsystem<renderer_backend>::get()->get_animation(hash), nullptr);
    s.update(0.1, rig->handler);
    EXPECT_EQ(animation->clip, nullptr);
    s.stop();
  }

}  // namespace other
