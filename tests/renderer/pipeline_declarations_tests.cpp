/**
 * \file tests/renderer/pipeline_declarations_tests.cpp
 **/
#include <filesystem>
#include <fstream>

#include "renderer/renderer.hpp"
#include "renderer/sky_light.hpp"

#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    /// every field of a definition but the file it was read from, one to a line, so two
    ///  definitions are the same when their lines are and a difference names itself
    ostd::vector<std::string> lines_of(const pipeline_definition& def) {
      ostd::vector<std::string> lines;
      const auto add = [&lines]<typename... Args>(std::format_string<Args...> format, Args&&... args) -> void {
        lines.push_back(std::format(format, std::forward<Args>(args)...));
      };
      const auto number = [](const auto value) -> int64_t {
        return static_cast<int64_t>(value);
      };

      add("name {}", def.name);
      add("version {}", def.version);
      add("display {}", def.display_texture_name);
      for (const pipeline_buffer_definition& buffer : def.buffers) {
        add("buffer {}: type {} usage {} tag {}", buffer.name, number(buffer.type), number(buffer.usage), buffer.tag.value());
      }
      for (const pipeline_texture_definition& texture : def.textures) {
        add("texture {}: window {} size {}x{} depth {} type {} format {} tag {} mips {} generate {} seed '{}' filters {} wraps {}", texture.name, texture.use_window_size, texture.fixed_size.x,
            texture.fixed_size.y, texture.depth, number(texture.type), number(texture.format), texture.tag.value(), texture.mip_levels, texture.generate_mips,
            texture.seed_texture_path.value_or("<none>"), texture.filters.has_value(), texture.wraps.has_value());
      }
      for (const pipeline_shader_definition& shader : def.shaders) {
        add("shader {}: vertex '{}' fragment '{}' geometry '{}' compute '{}' defines {}", shader.name, shader.vertex_path, shader.fragment_path, shader.geometry_path.value_or("<none>"),
            shader.compute_path.value_or("<none>"), shader.defines.size());
      }

      add("materials {}", def.materials.has_value());
      if (def.materials.has_value()) {
        const material_layout& layout = *def.materials;
        add("layout: element {} base colour at {}", layout.element_size, layout.base_color_offset.has_value() ? number(*layout.base_color_offset) : -1);
        for (const material_layout::param& param : layout.params) {
          add("param {}: hash {} kind {} offset {} default kind {} ({}, {}, {}, {})", param.name, param.name_hash, number(param.kind), param.offset, number(param.default_value.value_kind),
              param.default_value.data.x, param.default_value.data.y, param.default_value.data.z, param.default_value.data.w);
        }
        for (const material_layout::texture_slot& slot : layout.texture_slots) {
          add("slot {}: hash {} uniform {} unit {}", slot.name, slot.name_hash, slot.uniform, slot.unit);
        }
      }
      for (const resource_tag& tag : def.required_tags) {
        add("required tag {}", tag.value());
      }

      for (const pipeline_pass_definition& pass : def.passes) {
        add("pass {}: type {} shader {} window {} size {}x{} framebuffer {} samples {} iterations {} clear flags {} override {}", pass.name, number(pass.pass_type), pass.shader_name,
            pass.use_window_size, pass.fixed_size.x, pass.fixed_size.y, pass.create_framebuffer, pass.samples, pass.iterations_per_frame, number(pass.clear_flags), pass.override_fb_clear);
        if (pass.clear_color.has_value()) {
          add("  {} clear colour ({}, {}, {}, {})", pass.name, pass.clear_color->r, pass.clear_color->g, pass.clear_color->b, pass.clear_color->a);
        }
        const auto add_reference = [&](const std::string_view how, const pipeline_resource_reference& reference) -> void {
          add("  {} {} {}: type {} uniform '{}' binding {} attachment {} mip {} access {}", pass.name, how, reference.resource_name, number(reference.type), reference.uniform_name, reference.binding,
              number(reference.attachment), reference.mip_level, number(reference.access));
        };
        for (const pipeline_resource_reference& input : pass.inputs) {
          add_reference("reads", input);
        }
        for (const pipeline_resource_reference& output : pass.outputs) {
          add_reference("writes", output);
        }
        add("  {} runs {}", pass.name, pass.executor.name);
        for (const auto& [name, param] : pass.executor.params) {
          add("  {} with {}: type {} = {}", pass.name, name, number(param.type()), param.to_string());
        }
        for (const std::string& before : pass.depends_on) {
          add("  {} after {}", pass.name, before);
        }
        for (const frame_binding_definition& binding : pass.bindings) {
          add("  {} binds {}: tag {} scope {} type {} at {} set {} array {} element {}", pass.name, binding.name, binding.tag.value(), number(binding.scope), number(binding.type), binding.binding,
              binding.set, binding.array_size, binding.element_size);
        }
        for (const auto& [key, uniform] : pass.uniforms) {
          add("  {} sets {} ({}) of {}: type {} = {}", pass.name, uniform.name, key, uniform.pass_name, number(uniform.val.type()), uniform.val.to_string());
        }
      }
      return lines;
    }

  }  // namespace

  class pipeline_declarations_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-pipeline-declaration-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const std::string_view name, const std::string_view text) const {
      const filepath path = sandbox / name;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      return path;
    }

    /// the default pipeline's declaration with one piece of its text changed, as a file
    filepath changed(const std::string_view name, const std::string_view from, const std::string_view to) const {
      std::ifstream file("resources/editor-assets/default-pipeline.oass", std::ios::binary);
      std::string text{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
      const size_t at = text.find(from);
      EXPECT_NE(at, std::string::npos) << from;
      if (at != std::string::npos) {
        text.replace(at, from.size(), to);
      }
      return write_file(name, text);
    }

    filepath sandbox;
  };

  /// the sky's light is kept as cubes: one with a level a roughness, each made by a pass
  ///  of its own, and one of the light from all round
  TEST_F(pipeline_declarations_tests, the_skys_light_is_kept_as_cubes_a_pass_a_level) {
    const pipeline_definition cubes = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto kept = std::ranges::find_if(cubes.textures, [](const pipeline_texture_definition& made) -> bool { return made.name == "sky_cube"; });
    ASSERT_NE(kept, cubes.textures.end());
    EXPECT_EQ(kept->type, texture::tex_type::TEXTURE_CUBE);
    EXPECT_EQ(kept->mip_levels, 6u);
    EXPECT_EQ(kept->format, texture::format::RGBA16F);
    const auto round = std::ranges::find_if(cubes.textures, [](const pipeline_texture_definition& made) -> bool { return made.name == "sky_round_cube"; });
    ASSERT_NE(round, cubes.textures.end());
    EXPECT_EQ(round->type, texture::tex_type::TEXTURE_CUBE);
    EXPECT_EQ(round->mip_levels, 1u);

    uint32_t makers = 0;
    uint32_t levels_written = 0;
    for (const pipeline_pass_definition& pass : cubes.passes) {
      if (!writes_sky_light(cubes, pass)) {
        continue;
      }
      ++makers;
      ASSERT_EQ(pass.outputs.size(), 1u);
      if (pass.outputs.front().resource_name == "sky_cube") {
        levels_written |= 1u << pass.outputs.front().mip_level;
      }
    }
    EXPECT_EQ(makers, 7u);
    EXPECT_EQ(levels_written, 0b111111u);
  }

  /// a reflection probe's light is the sky's two cubes over again, one of each a probe:
  ///  its faces are taken by one pass, its light made by seven, and the shading reads the
  ///  cubes as they were left, which puts none of those passes before it
  TEST_F(pipeline_declarations_tests, the_probes_light_is_kept_as_cubes_of_an_array) {
    const pipeline_definition cubes = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto kept = std::ranges::find(cubes.textures, "probe_cubes", &pipeline_texture_definition::name);
    ASSERT_NE(kept, cubes.textures.end());
    EXPECT_EQ(kept->type, texture::tex_type::TEXTURE_CUBE_ARRAY);
    EXPECT_EQ(kept->fixed_size, (glm::ivec2{ 256, 256 }));
    EXPECT_EQ(kept->depth, kMostProbes);
    EXPECT_EQ(kept->mip_levels, 6u);
    const auto round = std::ranges::find(cubes.textures, "probe_round_cubes", &pipeline_texture_definition::name);
    ASSERT_NE(round, cubes.textures.end());
    EXPECT_EQ(round->type, texture::tex_type::TEXTURE_CUBE_ARRAY);
    EXPECT_EQ(round->depth, kMostProbes);

    uint32_t takers = 0;
    uint32_t makers = 0;
    uint32_t levels_written = 0;
    for (const pipeline_pass_definition& pass : cubes.passes) {
      takers += writes_probe_capture(cubes, pass) ? 1 : 0;
      if (!writes_probe_light(cubes, pass)) {
        continue;
      }
      ++makers;
      ASSERT_EQ(pass.outputs.size(), 1u);
      if (pass.outputs.front().resource_name == "probe_cubes") {
        levels_written |= 1u << pass.outputs.front().mip_level;
      }
    }
    EXPECT_EQ(takers, 1u);
    EXPECT_EQ(makers, 7u);
    EXPECT_EQ(levels_written, 0b111111u);

    uint32_t readers = 0;
    for (const pipeline_pass_definition& pass : cubes.passes) {
      for (const pipeline_resource_reference& input : pass.inputs) {
        if (input.uniform_name == "OE_probe_cubes" || input.uniform_name == "OE_probe_round_cubes") {
          ++readers;
          EXPECT_EQ(input.access, static_cast<access_flags>(access_flags::SAMPLE | access_flags::KEPT)) << pass.name;
        }
      }
    }
    /// the shading, the pass that lights a solid thing by its own function, the see-through one
    EXPECT_EQ(readers, 6u);
  }

  /// bloom is the bright part of the lit picture at half size, five smaller levels, and
  ///  a read in the tone pass. its two passes run under names of their own, which is
  ///  what has them not begun in a scene with no bloom
  /// a pass that draws with materials has their maps at the units the layout says. what
  ///  the pass reads itself stands clear of them and of the sky's picture, which every
  ///  pass has: two kinds of sampler at one unit and no draw of the pass is made
  TEST_F(pipeline_declarations_tests, a_pass_that_draws_materials_reads_nothing_at_a_unit_of_theirs) {
    const pipeline_definition declared = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    ASSERT_TRUE(declared.materials.has_value());
    uint32_t drawing = 0;
    for (const pipeline_pass_definition& pass : declared.passes) {
      const bool materials = std::ranges::contains(pass.inputs, "material_buffer", &pipeline_resource_reference::resource_name);
      drawing += materials ? 1u : 0u;
      for (const pipeline_resource_reference& input : pass.inputs) {
        if (input.uniform_name.empty()) {
          continue;
        }
        EXPECT_NE(input.binding, kSkyTextureUnit) << pass.name << " reads " << input.resource_name;
        if (materials) {
          EXPECT_FALSE(std::ranges::contains(declared.materials->texture_slots, input.binding, &material_layout::texture_slot::unit)) << pass.name << " reads " << input.resource_name;
        }
      }
    }
    EXPECT_GT(drawing, 0u);
  }

  TEST_F(pipeline_declarations_tests, bloom_is_a_picture_of_levels_two_passes_and_a_read_in_the_tone_pass) {
    const pipeline_definition post = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto levels = std::ranges::find(post.textures, "bloom_texture", &pipeline_texture_definition::name);
    ASSERT_NE(levels, post.textures.end());
    EXPECT_TRUE(levels->use_window_size);
    EXPECT_EQ(levels->divide, 2u);
    EXPECT_EQ(levels->mip_levels, kBloomLevels);

    const auto source = std::ranges::find(post.passes, "bloom-source-pass", &pipeline_pass_definition::name);
    const auto chain = std::ranges::find(post.passes, "bloom-chain-pass", &pipeline_pass_definition::name);
    const auto tone = std::ranges::find(post.passes, "tonemap-pass", &pipeline_pass_definition::name);
    ASSERT_NE(source, post.passes.end());
    ASSERT_NE(chain, post.passes.end());
    ASSERT_NE(tone, post.passes.end());
    EXPECT_EQ(source->executor.name, "bloom_source");
    EXPECT_EQ(chain->executor.name, "bloom_chain");
    ASSERT_EQ(source->outputs.size(), 1u);
    EXPECT_EQ(source->outputs.front().resource_name, "bloom_texture");
    ASSERT_EQ(chain->outputs.size(), 1u);
    EXPECT_EQ(chain->outputs.front().resource_name, "bloom_texture");
    EXPECT_TRUE(std::ranges::contains(tone->inputs, "OE_bloom_texture", &pipeline_resource_reference::uniform_name));
    /// the exposure of a scene with no Post Effects is still the file's
    EXPECT_TRUE(std::ranges::any_of(tone->uniforms, [](const auto& uniform) -> bool { return uniform.second.name == "OE_exposure"; }));
  }

  /// a camera's depth of field is one pass under a name of its own, which is what has it
  ///  not begun for a camera with no lens; the tone pass and the bloom read its picture.
  ///  an exposure taken from the picture is one pass that reads what it kept the frame
  ///  before and writes it again, a place a view
  TEST_F(pipeline_declarations_tests, focus_and_the_pictures_own_exposure_are_a_pass_each_that_the_tone_pass_reads) {
    const pipeline_definition post = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto focus = std::ranges::find(post.passes, "focus-pass", &pipeline_pass_definition::name);
    const auto meter = std::ranges::find(post.passes, "exposure-pass", &pipeline_pass_definition::name);
    const auto source = std::ranges::find(post.passes, "bloom-source-pass", &pipeline_pass_definition::name);
    const auto tone = std::ranges::find(post.passes, "tonemap-pass", &pipeline_pass_definition::name);
    ASSERT_NE(focus, post.passes.end());
    ASSERT_NE(meter, post.passes.end());
    ASSERT_NE(source, post.passes.end());
    ASSERT_NE(tone, post.passes.end());

    EXPECT_EQ(focus->executor.name, "depth_of_field");
    ASSERT_EQ(focus->outputs.size(), 1u);
    EXPECT_EQ(focus->outputs.front().resource_name, "focused_texture");
    EXPECT_TRUE(std::ranges::contains(source->inputs, "focused_texture", &pipeline_resource_reference::resource_name));
    EXPECT_TRUE(std::ranges::contains(tone->inputs, "OE_focused_texture", &pipeline_resource_reference::uniform_name));

    EXPECT_EQ(meter->executor.name, "auto_exposure");
    ASSERT_EQ(meter->outputs.size(), 1u);
    EXPECT_EQ(meter->outputs.front().resource_name, "exposure_texture");
    const auto was = std::ranges::find(meter->inputs, "exposure_texture", &pipeline_resource_reference::resource_name);
    ASSERT_NE(was, meter->inputs.end());
    /// as kept: read before it is written, and not a pass that waits for itself
    EXPECT_EQ(was->access, static_cast<access_flags>(access_flags::SAMPLE | access_flags::KEPT));
    EXPECT_TRUE(std::ranges::contains(tone->inputs, "OE_exposure_texture", &pipeline_resource_reference::uniform_name));

    const auto kept = std::ranges::find(post.textures, "exposure_texture", &pipeline_texture_definition::name);
    ASSERT_NE(kept, post.textures.end());
    EXPECT_FALSE(kept->use_window_size);
    EXPECT_EQ(kept->fixed_size, glm::ivec2(static_cast<int32_t>(kExposureViews), 1));
  }

  /// how far each pixel moved is a sixth target of the geometry pass, which reads where
  ///  each instance and pose was the frame before; the blur is two passes of their own
  ///  names, and the bloom and the tone pass read what it makes
  TEST_F(pipeline_declarations_tests, each_anti_aliasing_has_passes_run_by_its_own_name_and_one_last_pass) {
    const pipeline_definition post = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto edges = std::ranges::find(post.passes, "smaa-edges", &pipeline_pass_definition::name);
    const auto weights = std::ranges::find(post.passes, "smaa-weights", &pipeline_pass_definition::name);
    const auto last = std::ranges::find(post.passes, "smaa-blend", &pipeline_pass_definition::name);
    const auto temporal = std::ranges::find(post.passes, "temporal-pass", &pipeline_pass_definition::name);
    const auto keep = std::ranges::find(post.passes, "temporal-keep-pass", &pipeline_pass_definition::name);
    ASSERT_NE(edges, post.passes.end());
    ASSERT_NE(weights, post.passes.end());
    ASSERT_NE(last, post.passes.end());
    ASSERT_NE(temporal, post.passes.end());
    ASSERT_NE(keep, post.passes.end());

    /// a name of its own is what a pass is left unbegun by, in a view drawn with another
    EXPECT_EQ(edges->executor.name, "smaa_edges");
    EXPECT_EQ(weights->executor.name, "smaa_weights");
    EXPECT_EQ(temporal->executor.name, "temporal_resolve");
    EXPECT_EQ(keep->executor.name, "temporal_keep");
    /// the last pass is run whichever it is: it draws the picture that is shown
    EXPECT_EQ(last->executor.name, "fullscreen_quad");
    ASSERT_EQ(last->outputs.size(), 1u);
    EXPECT_EQ(last->outputs.front().resource_name, post.display_texture_name);
    EXPECT_TRUE(std::ranges::contains(last->inputs, "temporal_texture", &pipeline_resource_reference::resource_name));

    ASSERT_EQ(temporal->outputs.size(), 1u);
    EXPECT_EQ(temporal->outputs.front().resource_name, "temporal_texture");
    EXPECT_TRUE(std::ranges::contains(temporal->inputs, "tonemapped_texture", &pipeline_resource_reference::resource_name));
    EXPECT_TRUE(std::ranges::contains(temporal->inputs, "velocity_texture", &pipeline_resource_reference::resource_name));
    /// the kept picture is read as the frame before left it: the pass that keeps it is
    ///  not put before this one for writing it
    const auto kept = std::ranges::find(temporal->inputs, "history_texture", &pipeline_resource_reference::resource_name);
    ASSERT_NE(kept, temporal->inputs.end());
    EXPECT_EQ(kept->access, static_cast<access_flags>(access_flags::SAMPLE | access_flags::KEPT));
    ASSERT_EQ(keep->outputs.size(), 1u);
    EXPECT_EQ(keep->outputs.front().resource_name, "history_texture");
    EXPECT_TRUE(std::ranges::contains(keep->inputs, "temporal_texture", &pipeline_resource_reference::resource_name));
  }

  TEST_F(pipeline_declarations_tests, what_moved_is_a_target_of_the_geometry_pass_and_its_blur_two_passes) {
    const pipeline_definition post = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto geometry = std::ranges::find(post.passes, "geometry-pass", &pipeline_pass_definition::name);
    const auto glass = std::ranges::find(post.passes, "transparent-pass", &pipeline_pass_definition::name);
    const auto focus = std::ranges::find(post.passes, "focus-pass", &pipeline_pass_definition::name);
    const auto tiles = std::ranges::find(post.passes, "motion-tiles-pass", &pipeline_pass_definition::name);
    const auto blur = std::ranges::find(post.passes, "motion-blur-pass", &pipeline_pass_definition::name);
    const auto source = std::ranges::find(post.passes, "bloom-source-pass", &pipeline_pass_definition::name);
    const auto tone = std::ranges::find(post.passes, "tonemap-pass", &pipeline_pass_definition::name);
    ASSERT_NE(geometry, post.passes.end());
    ASSERT_NE(glass, post.passes.end());
    ASSERT_NE(focus, post.passes.end());
    ASSERT_NE(tiles, post.passes.end());
    ASSERT_NE(blur, post.passes.end());
    ASSERT_NE(source, post.passes.end());
    ASSERT_NE(tone, post.passes.end());

    const auto names = [](const pipeline_pass_definition& pass, const std::string_view resource) -> bool {
      return std::ranges::contains(pass.inputs, resource, &pipeline_resource_reference::resource_name);
    };
    EXPECT_TRUE(std::ranges::contains(geometry->outputs, "velocity_texture", &pipeline_resource_reference::resource_name));
    EXPECT_TRUE(names(*geometry, "instance_before_buffer"));
    EXPECT_TRUE(names(*geometry, "palette_before_buffer"));
    /// glass has no pixel of its own in that target: its vertex stage declares neither block
    EXPECT_FALSE(names(*glass, "instance_before_buffer"));
    EXPECT_NE(glass->shader_name, geometry->shader_name);
    /// the depth of field learns from it where the sky is
    EXPECT_TRUE(names(*focus, "velocity_texture"));

    EXPECT_EQ(tiles->executor.name, "motion_tiles");
    ASSERT_EQ(tiles->outputs.size(), 1u);
    EXPECT_EQ(tiles->outputs.front().resource_name, "velocity_tiles");
    EXPECT_EQ(blur->executor.name, "motion_blur");
    ASSERT_EQ(blur->outputs.size(), 1u);
    EXPECT_EQ(blur->outputs.front().resource_name, "moved_texture");
    /// what the depth of field spread is in what it blurs
    EXPECT_TRUE(names(*blur, "focused_texture"));
    EXPECT_TRUE(names(*blur, "velocity_tiles"));
    EXPECT_TRUE(names(*source, "moved_texture"));
    EXPECT_TRUE(std::ranges::contains(tone->inputs, "OE_moved_texture", &pipeline_resource_reference::uniform_name));

    const auto squares = std::ranges::find(post.textures, "velocity_tiles", &pipeline_texture_definition::name);
    ASSERT_NE(squares, post.textures.end());
    EXPECT_TRUE(squares->use_window_size);
    EXPECT_EQ(squares->divide, 16u);
  }

  /// the grid's probes have their faces taken by the reflection probes' pass and their
  ///  light from all round made by one of their own, which no reflection probe runs
  TEST_F(pipeline_declarations_tests, the_grids_light_is_a_cube_a_probe_made_by_one_pass) {
    const pipeline_definition cubes = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto kept = std::ranges::find(cubes.textures, "grid_cubes", &pipeline_texture_definition::name);
    ASSERT_NE(kept, cubes.textures.end());
    EXPECT_EQ(kept->type, texture::tex_type::TEXTURE_CUBE_ARRAY);
    EXPECT_EQ(kept->fixed_size, (glm::ivec2{ 32, 32 }));
    EXPECT_EQ(kept->depth, kMostGridProbes);
    EXPECT_EQ(kept->mip_levels, 1u);

    uint32_t makers = 0;
    uint32_t readers = 0;
    for (const pipeline_pass_definition& pass : cubes.passes) {
      /// the pass that takes a face reads the view's normals: where there is none the
      ///  face saw the sky, which a probe of the grid keeps
      if (writes_probe_capture(cubes, pass)) {
        EXPECT_TRUE(std::ranges::contains(pass.inputs, "OE_probe_normal", &pipeline_resource_reference::uniform_name));
      }
      if (writes_grid_light(cubes, pass)) {
        ++makers;
        EXPECT_EQ(pass.name, "grid-round-cube-pass");
        EXPECT_FALSE(writes_probe_light(cubes, pass));
        EXPECT_FALSE(writes_probe_capture(cubes, pass));
      }
      for (const pipeline_resource_reference& input : pass.inputs) {
        if (input.uniform_name == "OE_grid_cubes") {
          ++readers;
          EXPECT_EQ(input.access, static_cast<access_flags>(access_flags::SAMPLE | access_flags::KEPT)) << pass.name;
        }
      }
    }
    EXPECT_EQ(makers, 1u);
    EXPECT_EQ(readers, 3u);
  }

  TEST_F(pipeline_declarations_tests, an_array_of_cubes_says_how_many_and_is_square) {
    constexpr std::string_view kDeclared = "texture probe_round_cubes    cube-array rgba16f [32, 32, 8]";
    const opt<pipeline_definition> three = read_pipeline_declarations(changed("three-cubes.oass", kDeclared, "texture probe_round_cubes    cube-array rgba16f [16, 16, 3]"));
    ASSERT_TRUE(three.has_value());
    const auto round = std::ranges::find(three->textures, "probe_round_cubes", &pipeline_texture_definition::name);
    ASSERT_NE(round, three->textures.end());
    EXPECT_EQ(round->fixed_size, (glm::ivec2{ 16, 16 }));
    EXPECT_EQ(round->depth, 3u);

    EXPECT_FALSE(read_pipeline_declarations(changed("no-count.oass", kDeclared, "texture probe_round_cubes    cube-array rgba16f [32, 32]")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("not-square.oass", kDeclared, "texture probe_round_cubes    cube-array rgba16f [32, 16, 8]")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("no-cubes.oass", kDeclared, "texture probe_round_cubes    cube-array rgba16f [32, 32, 0]")).has_value());
  }

  /// the screen's occlusion: found from the depth and the normals, smoothed, and then read
  ///  by the shading, which is told the pipeline makes it
  TEST_F(pipeline_declarations_tests, the_screens_occlusion_is_found_smoothed_and_read_by_the_shading) {
    const pipeline_definition declared = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto pass_named = [&declared](const std::string_view name) -> const pipeline_pass_definition* {
      const auto found = std::ranges::find(declared.passes, name, &pipeline_pass_definition::name);
      return found == declared.passes.end() ? nullptr : &*found;
    };
    const auto read_as = [](const pipeline_pass_definition& pass, const std::string_view name) -> std::string {
      const auto found = std::ranges::find(pass.inputs, name, &pipeline_resource_reference::uniform_name);
      return found == pass.inputs.end() ? std::string{} : found->resource_name;
    };
    const auto format_of = [&declared](const std::string_view name) -> texture::format {
      const auto found = std::ranges::find(declared.textures, name, &pipeline_texture_definition::name);
      return found == declared.textures.end() ? texture::NUM_FORMATS : found->format;
    };

    const pipeline_pass_definition* found = pass_named("screen-occlusion-pass");
    const pipeline_pass_definition* smoothed = pass_named("screen-occlusion-blur-pass");
    const pipeline_pass_definition* shading = pass_named("shading-pass");
    ASSERT_NE(found, nullptr);
    ASSERT_NE(smoothed, nullptr);
    ASSERT_NE(shading, nullptr);

    EXPECT_EQ(read_as(*found, "OE_depth"), "depth_texture");
    EXPECT_EQ(read_as(*found, "OE_normal"), "normal_texture");
    ASSERT_EQ(found->outputs.size(), 1u);
    EXPECT_EQ(found->outputs.front().resource_name, "screen_occlusion_raw");
    /// how far it looks and how strong it is are said on the pass
    EXPECT_EQ(found->uniforms.size(), 2u);

    EXPECT_EQ(read_as(*smoothed, "OE_occlusion"), "screen_occlusion_raw");
    EXPECT_EQ(read_as(*smoothed, "OE_depth"), "depth_texture");
    ASSERT_EQ(smoothed->outputs.size(), 1u);
    EXPECT_EQ(smoothed->outputs.front().resource_name, "screen_occlusion");

    EXPECT_EQ(read_as(*shading, "OE_screen_occlusion"), "screen_occlusion");
    EXPECT_EQ(shading->uniforms.size(), 1u);

    /// the depth a place is found by is kept whole, not as 16-bit floats
    EXPECT_EQ(format_of("depth_texture"), texture::format::R32F);
    EXPECT_EQ(format_of("screen_occlusion"), texture::format::R8);
  }

  TEST_F(pipeline_declarations_tests, what_the_screen_mirrors_is_marched_and_put_into_the_lit_picture) {
    const pipeline_definition declared = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    const auto pass_named = [&declared](const std::string_view name) -> const pipeline_pass_definition* {
      const auto found = std::ranges::find(declared.passes, name, &pipeline_pass_definition::name);
      return found == declared.passes.end() ? nullptr : &*found;
    };
    const auto read_as = [](const pipeline_pass_definition& pass, const std::string_view name) -> std::string {
      const auto found = std::ranges::find(pass.inputs, name, &pipeline_resource_reference::uniform_name);
      return found == pass.inputs.end() ? std::string{} : found->resource_name;
    };

    const pipeline_pass_definition* shading = pass_named("shading-pass");
    const pipeline_pass_definition* marched = pass_named("screen-reflection-pass");
    const pipeline_pass_definition* put = pass_named("screen-reflection-resolve-pass");
    ASSERT_NE(shading, nullptr);
    ASSERT_NE(marched, nullptr);
    ASSERT_NE(put, nullptr);

    /// the shading keeps the part that is the sky's mirror image beside the lit picture
    ASSERT_EQ(shading->outputs.size(), 2u);
    EXPECT_EQ(shading->outputs[0].resource_name, "lit_texture");
    EXPECT_EQ(shading->outputs[1].resource_name, "sky_mirror_texture");

    EXPECT_EQ(read_as(*marched, "OE_depth"), "depth_texture");
    EXPECT_EQ(read_as(*marched, "OE_lit"), "lit_texture");
    ASSERT_EQ(marched->outputs.size(), 1u);
    EXPECT_EQ(marched->outputs.front().resource_name, "screen_reflection");
    /// how far a ray goes, how much is taken and the roughness it ends at are said on the pass
    EXPECT_EQ(marched->uniforms.size(), 3u);

    EXPECT_EQ(read_as(*put, "OE_lit"), "lit_texture");
    EXPECT_EQ(read_as(*put, "OE_sky_mirror"), "sky_mirror_texture");
    EXPECT_EQ(read_as(*put, "OE_reflection"), "screen_reflection");
    /// the roughness it ends at is said to both
    EXPECT_EQ(put->uniforms.size(), 1u);
    /// the passes after it draw onto what it puts together
    ASSERT_EQ(put->outputs.size(), 1u);
    EXPECT_EQ(put->outputs.front().resource_name, "shaded_texture");
  }

  TEST_F(pipeline_declarations_tests, the_skys_light_is_made_again_when_its_picture_or_a_colour_is_another) {
    gpu::simulation_environment_buffer sky;
    const sky_light_source colours = sky_light_source_of(sky, 0);
    EXPECT_EQ(colours, sky_light_source_of(sky, 0));

    /// the sun is not in it: the sun lights by itself
    gpu::simulation_environment_buffer other_sun = sky;
    other_sun.sun_direction = glm::vec4(0.f, 1.f, 0.f, 0.1f);
    other_sun.sun_color = glm::vec4(1.f, 0.f, 0.f, 9.f);
    EXPECT_EQ(colours, sky_light_source_of(other_sun, 0));

    gpu::simulation_environment_buffer other_ground = sky;
    other_ground.ground_color.g += 0.25f;
    EXPECT_NE(colours, sky_light_source_of(other_ground, 0));
    gpu::simulation_environment_buffer other_zenith = sky;
    other_zenith.zenith_color.r += 0.25f;
    EXPECT_NE(colours, sky_light_source_of(other_zenith, 0));
    gpu::simulation_environment_buffer other_horizon = sky;
    other_horizon.horizon_color.b -= 0.25f;
    EXPECT_NE(colours, sky_light_source_of(other_horizon, 0));

    /// a picture is another sky, and so is another picture
    const sky_light_source picture = sky_light_source_of(sky, 7);
    EXPECT_NE(colours, picture);
    EXPECT_NE(picture, sky_light_source_of(sky, 8));
    /// under a picture the colours are not drawn, so one changing makes nothing again
    EXPECT_EQ(picture, sky_light_source_of(other_ground, 7));
  }

  TEST_F(pipeline_declarations_tests, the_default_pipeline_is_read_whole) {
    /// through the renderer's own reader, as the asset handler reads it
    const pipeline_definition declared = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    ASSERT_EQ(declared.name, "default-instancing");
    EXPECT_EQ(declared.source_path.filename(), "default-pipeline.oass");
    EXPECT_TRUE(validate_pipeline_definition(declared).valid);

    EXPECT_EQ(declared.version, kPipelineFormatVersion);
    EXPECT_EQ(declared.display_texture_name, "smaa_texture");
    EXPECT_EQ(declared.buffers.size(), 10u);
    EXPECT_EQ(declared.textures.size(), 41u);
    EXPECT_EQ(declared.shaders.size(), 33u);
    EXPECT_EQ(declared.passes.size(), 46u);
    EXPECT_EQ(declared.required_tags.size(), 10u);
    ASSERT_TRUE(declared.materials.has_value());
    EXPECT_EQ(declared.materials->params.size(), 11u);
    EXPECT_EQ(declared.materials->texture_slots.size(), 5u);
    /// a colour's slot says so: its texture is read as sRGB there, and any other's as it is
    for (const material_layout::texture_slot& slot : declared.materials->texture_slots) {
      EXPECT_EQ(slot.color, slot.name == "base_color" || slot.name == "emissive") << slot.name;
    }
    /// every part of it came to something: none was dropped on the way
    EXPECT_GT(lines_of(declared).size(), 150);

    /// what it leaves unsaid is what the renderer has for it. the textures with levels are
    ///  the sky's light and the probes', a level a roughness and each written by a pass of
    ///  its own, the faces a probe's light is summed from, and the bloom's picture
    for (const pipeline_texture_definition& texture : declared.textures) {
      const uint32_t levels = texture.name == "sky_cube" || texture.name == "probe_cubes" || texture.name == "bloom_texture" ? 6u : texture.name == "probe_capture" ? 9u :
                                                                                                                                                                      1u;
      EXPECT_EQ(texture.mip_levels, levels) << texture.name;
      EXPECT_FALSE(texture.generate_mips) << texture.name;
      EXPECT_EQ(texture.tag, resource_tag::none()) << texture.name;
    }
    for (const pipeline_pass_definition& pass : declared.passes) {
      EXPECT_EQ(pass.samples, 1u) << pass.name;
      for (const pipeline_resource_reference& input : pass.inputs) {
        EXPECT_EQ(input.mip_level, 0u) << pass.name << " reads " << input.resource_name;
      }
      for (const pipeline_resource_reference& output : pass.outputs) {
        if (output.resource_name != "sky_cube" && output.resource_name != "probe_cubes") {
          EXPECT_EQ(output.mip_level, 0u) << pass.name << " writes " << output.resource_name;
        }
      }
    }

    /// two reads of the one file are the one definition
    const pipeline_definition again = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    EXPECT_EQ(lines_of(again), lines_of(declared));
  }

  /// what each view leaves out of its drawing: a pass that draws the scene is tested against
  ///  the camera, the sun's shadow map against what the sun sees, and the voxels (whose
  ///  executor says so) against their own box
  TEST_F(pipeline_declarations_tests, each_pass_that_draws_the_scene_says_what_it_is_tested_against) {
    const pipeline_definition declared = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    ASSERT_EQ(declared.name, "default-instancing");

    size_t tested = 0;
    for (const pipeline_pass_definition& pass : declared.passes) {
      const cull_against by_executor = pass.executor.name == "voxelize" ? cull_against::LIGHTING_VOLUME : cull_against::VIEW;
      const cull_against against = pass_cull_volume(declared, pass, by_executor);
      cull_against expected = cull_against::NOTHING;
      if (pass.name == "geometry-pass" || pass.name == "transparent-pass" || pass.name == "own-light-pass") {
        expected = cull_against::VIEW;
      } else if (pass.name == "shadow-map-pass") {
        expected = cull_against::SUN_SHADOW;
      } else if (pass.name == "light-shadow-pass") {
        expected = cull_against::LIGHT_SHADOW;
      } else if (pass.name == "voxelize-pass") {
        expected = cull_against::LIGHTING_VOLUME;
      }
      EXPECT_EQ(against, expected) << pass.name;
      tested += against != cull_against::NOTHING ? 1 : 0;
      /// the pass that draws the sun's shadow map is run once a cascade, and no other is
      EXPECT_EQ(writes_sun_shadow_map(declared, pass), pass.name == "shadow-map-pass") << pass.name;
      EXPECT_EQ(pass.iterations_per_frame, pass.name == "shadow-map-pass" ? 4u : 1u) << pass.name;
      /// and the one that draws the lamps' maps once a lamp that has one
      EXPECT_EQ(writes_light_shadow_map(declared, pass), pass.name == "light-shadow-pass") << pass.name;
      /// and one makes the sky's light, when the sky is another one
      EXPECT_EQ(writes_sky_light(declared, pass), pass.name.starts_with("sky-cube-pass-") || pass.name == "sky-round-cube-pass") << pass.name;

      /// and every pass that is given the frame's instances is given what its view draws of them
      const auto binds = [&pass](const natural_t tag) -> bool {
        return std::ranges::any_of(pass.bindings, [tag](const frame_binding_definition& bd) -> bool { return bd.tag.value() == tag; });
      };
      EXPECT_EQ(binds(resource_tag::kInstanceTag), binds(resource_tag::kVisibleTag)) << pass.name;
    }
    EXPECT_EQ(tested, 6u);
  }

  /// a file written before the list: its pass draws every instance, as it did
  TEST_F(pipeline_declarations_tests, a_pass_with_no_visible_list_is_tested_against_nothing) {
    const pipeline_definition old = read_pipeline_definition_from_file(changed("no-list.oass", "bind visible  { at = 7 }", ""));
    ASSERT_EQ(old.name, "default-instancing");
    EXPECT_TRUE(validate_pipeline_definition(old).valid);
    for (const pipeline_pass_definition& pass : old.passes) {
      if (pass.name == "geometry-pass") {
        EXPECT_EQ(pass_cull_volume(old, pass), cull_against::NOTHING);
      } else if (pass.name == "shadow-map-pass") {
        EXPECT_EQ(pass_cull_volume(old, pass), cull_against::SUN_SHADOW);
        EXPECT_TRUE(writes_sun_shadow_map(old, pass));
      } else if (pass.name == "transparent-pass") {
        EXPECT_EQ(pass_cull_volume(old, pass), cull_against::VIEW);
      }
    }
  }

  TEST_F(pipeline_declarations_tests, a_texture_says_how_many_mips_it_has) {
    const opt<pipeline_definition> every = read_pipeline_declarations(changed("every.oass", "seed = \"engine://resources/smaa-search-tex.bin\"", "seed = \"engine://resources/smaa-search-tex.bin\"  mips = 0"));
    ASSERT_TRUE(every.has_value());
    const auto search = std::ranges::find(every->textures, "smaa_search_texture", &pipeline_texture_definition::name);
    ASSERT_NE(search, every->textures.end());
    EXPECT_EQ(search->mip_levels, 0u);
    EXPECT_FALSE(search->generate_mips);
    /// and no other texture got them
    EXPECT_EQ(std::ranges::count(every->textures, 1u, &pipeline_texture_definition::mip_levels), 36);

    const opt<pipeline_definition> four = read_pipeline_declarations(changed("four.oass", "texture shaded_texture       flat   rgba16f", "texture shaded_texture { type = flat  format = rgba16f  mips = 4 }"));
    ASSERT_TRUE(four.has_value());
    const auto shaded = std::ranges::find(four->textures, "shaded_texture", &pipeline_texture_definition::name);
    ASSERT_NE(shaded, four->textures.end());
    EXPECT_EQ(shaded->mip_levels, 4u);
    EXPECT_TRUE(shaded->use_window_size);

    EXPECT_FALSE(read_pipeline_declarations(changed("fewer.oass", "seed = \"engine://resources/smaa-search-tex.bin\"", "seed = \"engine://resources/smaa-search-tex.bin\"  mips = -1")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("worded.oass", "seed = \"engine://resources/smaa-search-tex.bin\"", "seed = \"engine://resources/smaa-search-tex.bin\"  mips = \"all\"")).has_value());
  }

  TEST_F(pipeline_declarations_tests, a_texture_says_whether_its_mips_are_made) {
    const opt<pipeline_definition> made = read_pipeline_declarations(changed("made.oass", "seed = \"engine://resources/smaa-area-tex.bin\"", "seed = \"engine://resources/smaa-area-tex.bin\"  make-mips = true"));
    ASSERT_TRUE(made.has_value());
    const auto area = std::ranges::find(made->textures, "smaa_area_texture", &pipeline_texture_definition::name);
    ASSERT_NE(area, made->textures.end());
    EXPECT_TRUE(area->generate_mips);
    EXPECT_EQ(area->mip_levels, 1u);
    EXPECT_EQ(std::ranges::count(made->textures, true, &pipeline_texture_definition::generate_mips), 1);

    const opt<pipeline_definition> said_not = read_pipeline_declarations(changed("not.oass", "seed = \"engine://resources/smaa-area-tex.bin\"", "seed = \"engine://resources/smaa-area-tex.bin\"  make-mips = false"));
    ASSERT_TRUE(said_not.has_value());
    EXPECT_EQ(std::ranges::count(said_not->textures, true, &pipeline_texture_definition::generate_mips), 0);
  }

  TEST_F(pipeline_declarations_tests, a_texture_says_it_stays_the_windows_size) {
    const opt<pipeline_definition> read = read_pipeline_declarations(changed("as-it-is.oass", "pass ui-pass {", "pass ui-pass {"));
    ASSERT_TRUE(read.has_value());
    /// the picture that is shown, and nothing else of the default pipeline
    const auto shown = std::ranges::find(read->textures, "smaa_texture", &pipeline_texture_definition::name);
    ASSERT_NE(shown, read->textures.end());
    EXPECT_TRUE(shown->unscaled);
    EXPECT_TRUE(shown->use_window_size);
    EXPECT_EQ(std::ranges::count(read->textures, true, &pipeline_texture_definition::unscaled), 1);

    /// a texture with a size of its own has no window's size to stay at
    EXPECT_FALSE(read_pipeline_declarations(changed("sized.oass", "seed = \"engine://resources/smaa-area-tex.bin\"", "seed = \"engine://resources/smaa-area-tex.bin\"  unscaled = true")).has_value());
  }

  TEST_F(pipeline_declarations_tests, the_scene_is_drawn_at_a_share_of_the_window) {
    EXPECT_EQ(renderer::scaled_size({ 1280, 720 }, 1.f), (glm::ivec2{ 1280, 720 }));
    EXPECT_EQ(renderer::scaled_size({ 1280, 720 }, 0.5f), (glm::ivec2{ 640, 360 }));
    EXPECT_EQ(renderer::scaled_size({ 1281, 721 }, 0.5f), (glm::ivec2{ 641, 361 }));
    /// held to a quarter and to the whole, and never to nothing
    EXPECT_EQ(renderer::scaled_size({ 1280, 720 }, 0.01f), (glm::ivec2{ 320, 180 }));
    EXPECT_EQ(renderer::scaled_size({ 1280, 720 }, 4.f), (glm::ivec2{ 1280, 720 }));
    EXPECT_EQ(renderer::scaled_size({ 2, 1 }, 0.25f), (glm::ivec2{ 1, 1 }));
    /// a window that is minimised is no size, and stays none
    EXPECT_EQ(renderer::scaled_size({ 0, 0 }, 0.5f), (glm::ivec2{ 0, 0 }));
  }

  TEST_F(pipeline_declarations_tests, a_texture_says_its_tag) {
    const opt<pipeline_definition> tagged = read_pipeline_declarations(changed("tagged.oass", "seed = \"engine://resources/smaa-area-tex.bin\"", "seed = \"engine://resources/smaa-area-tex.bin\"  tag = shadow_atlas"));
    ASSERT_TRUE(tagged.has_value());
    const auto area = std::ranges::find(tagged->textures, "smaa_area_texture", &pipeline_texture_definition::name);
    ASSERT_NE(area, tagged->textures.end());
    EXPECT_EQ(area->tag, resource_tag_from_string("shadow_atlas"));
    EXPECT_NE(area->tag, resource_tag::none());
    /// a texture's tag is one the renderer looks it up by, not one the pipeline cannot be without
    EXPECT_EQ(tagged->required_tags.size(), 10u);
    EXPECT_EQ(std::ranges::count(tagged->textures, resource_tag::none(), &pipeline_texture_definition::tag), 40);
  }

  TEST_F(pipeline_declarations_tests, a_texture_of_the_window_says_what_its_size_is_divided_by) {
    const pipeline_definition declared = read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass");
    /// what the screen mirrors is found at every second pixel each way; the bloom's picture
    ///  and what a camera's depth of field spreads are made as small
    const auto mirrored = std::ranges::find(declared.textures, "screen_reflection", &pipeline_texture_definition::name);
    ASSERT_NE(mirrored, declared.textures.end());
    EXPECT_TRUE(mirrored->use_window_size);
    EXPECT_EQ(mirrored->divide, 2u);
    EXPECT_EQ(std::ranges::count(declared.textures, 1u, &pipeline_texture_definition::divide), 37);

    const opt<pipeline_definition> whole = read_pipeline_declarations(changed("whole.oass", "divide = 2", "divide = 1"));
    ASSERT_TRUE(whole.has_value());
    EXPECT_EQ(std::ranges::count(whole->textures, 1u, &pipeline_texture_definition::divide), 38);

    /// by a whole number that is not nothing, and only a size that is the window's
    EXPECT_FALSE(read_pipeline_declarations(changed("none.oass", "divide = 2", "divide = 0")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("many.oass", "divide = 2", "divide = 17")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("sized.oass", "seed = \"engine://resources/smaa-area-tex.bin\"", "seed = \"engine://resources/smaa-area-tex.bin\"  divide = 2")).has_value());
  }

  TEST_F(pipeline_declarations_tests, a_pass_says_its_samples) {
    const opt<pipeline_definition> sampled = read_pipeline_declarations(changed("sampled.oass", "size = [4096, 4096]", "size = [4096, 4096]  samples = 4"));
    ASSERT_TRUE(sampled.has_value());
    const auto shadows = std::ranges::find(sampled->passes, "shadow-map-pass", &pipeline_pass_definition::name);
    ASSERT_NE(shadows, sampled->passes.end());
    EXPECT_EQ(shadows->samples, 4u);
    EXPECT_EQ(std::ranges::count(sampled->passes, 1u, &pipeline_pass_definition::samples), 45);

    EXPECT_FALSE(read_pipeline_declarations(changed("none.oass", "size = [4096, 4096]", "size = [4096, 4096]  samples = 0")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("half.oass", "size = [4096, 4096]", "size = [4096, 4096]  samples = 2.5")).has_value());
  }

  TEST_F(pipeline_declarations_tests, a_read_and_a_write_say_which_mip) {
    const opt<pipeline_definition> read_at = read_pipeline_declarations(changed("read.oass", "read  tonemapped_texture { as = \"OE_color\"  at = 0 }", "read  tonemapped_texture { as = \"OE_color\"  at = 0  mip = 2 }"));
    ASSERT_TRUE(read_at.has_value());
    const auto edges = std::ranges::find(read_at->passes, "smaa-edges", &pipeline_pass_definition::name);
    ASSERT_NE(edges, read_at->passes.end());
    ASSERT_EQ(edges->inputs.size(), 1u);
    EXPECT_EQ(edges->inputs.front().mip_level, 2u);
    ASSERT_EQ(edges->outputs.size(), 1u);
    EXPECT_EQ(edges->outputs.front().mip_level, 0u);

    const opt<pipeline_definition> written_at = read_pipeline_declarations(changed("write.oass", "write smaa_edge_texture  { attach = color }", "write smaa_edge_texture  { attach = color  mip = 1 }"));
    ASSERT_TRUE(written_at.has_value());
    const auto written = std::ranges::find(written_at->passes, "smaa-edges", &pipeline_pass_definition::name);
    ASSERT_NE(written, written_at->passes.end());
    ASSERT_EQ(written->outputs.size(), 1u);
    EXPECT_EQ(written->outputs.front().mip_level, 1u);
    EXPECT_EQ(written->outputs.front().attachment, framebuffer::COLOR);
    EXPECT_EQ(written->inputs.front().mip_level, 0u);

    /// a buffer has no levels
    EXPECT_FALSE(read_pipeline_declarations(changed("buffer.oass", "read  camera_buffer    { at = 3 }", "read  camera_buffer    { at = 3  mip = 1 }")).has_value());
  }

  TEST_F(pipeline_declarations_tests, the_asset_handler_is_told_what_a_file_of_declarations_declares) {
    EXPECT_EQ(asset::get_type_from_extension(".oass"), asset::ASSET_DECLARATION);
    EXPECT_EQ(asset::get_type_from_declaration("resources/editor-assets/default-pipeline.oass"), asset::RENDERING_PIPELINE);
    EXPECT_EQ(asset::get_name_from_declaration("resources/editor-assets/default-pipeline.oass"), "default-instancing");
    /// a .toml is no asset by its ending: the TOML a pipeline once was is not looked into
    EXPECT_EQ(asset::get_type_from_extension(".toml"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_extension(".omat"), asset::EMPTY);
    EXPECT_EQ(asset::get_type_of_file(write_file("old.toml", "asset-type = \"rendering-pipeline\"\nname = \"old\"\n")), asset::EMPTY);

    const opt<asset::declared> described = describe_declarations("resources/editor-assets/default-pipeline.oass");
    ASSERT_TRUE(described.has_value());
    EXPECT_EQ(described->kind, "pipeline");
    EXPECT_EQ(described->name, "default-instancing");

    /// a file that declares something the engine loads no other way yet, and one that declares nothing
    const filepath paint = write_file("paint.oass", "struct paint { int coats = 1 }\npaint white { }\n");
    EXPECT_EQ(asset::get_type_from_declaration(paint), asset::EMPTY);
    EXPECT_EQ(asset::get_type_from_declaration("resources/ocmd/kinds.oass"), asset::EMPTY);
    EXPECT_FALSE(read_pipeline_declarations(paint).has_value());
    const filepath broken = write_file("broken.oass", "pipeline {\n");
    EXPECT_EQ(asset::get_type_from_declaration(broken), asset::EMPTY);
  }

  TEST_F(pipeline_declarations_tests, a_pipeline_the_renderer_cannot_take_is_refused_whole) {
    /// each of these is a declaration the language accepts: its struct allows it
    EXPECT_FALSE(read_pipeline_declarations(changed("no-stage.oass", "shader voxel_clear_shader { compute = \"engine://resources/voxel-clear.comp\" }", "shader voxel_clear_shader { }")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("one-side.oass", "size = [160, 560]", "size = [160]")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("param.oass", "with voxel_dim 128", "with voxel_dim \"large\"")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("unknown-param.oass", "with voxel_dim 128", "with voxel_size 128")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("uniform.oass", "set OE_gamma 2.2", "set OE_gamma \"bright\"")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("default.oass", "param roughness      { type = float  default = 1.0 }", "param roughness      { type = float  default = [1.0, 2.0] }")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("clear-color.oass", "clear-color = [0.0, 0.0, 0.0, 0.0]", "clear-color = [0.0, 0.0]")).has_value());
    /// a file written before a draw's instances were one list: one that says the old version,
    ///  and one that says none, which is the old version too
    EXPECT_FALSE(read_pipeline_declarations(changed("version-1.oass", "version = 2", "version = 1")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("no-version.oass", "version = 2", "")).has_value());
    EXPECT_FALSE(read_pipeline_declarations(changed("newer.oass", "version = 2", "version = 3")).has_value());
    /// and one that binds what the engine no longer fills for each draw
    EXPECT_FALSE(read_pipeline_declarations(changed("per-draw.oass", "binding instance               per-frame storage", "binding instance               per-draw storage")).has_value());
    /// and through the renderer's reader a refusal is a definition with no name
    const pipeline_definition refused = read_pipeline_definition_from_file(changed("refused.oass", "with voxel_dim 128", "with voxel_size 128"));
    EXPECT_TRUE(refused.name.empty());
    EXPECT_TRUE(refused.source_path.empty());

    /// one that the language itself refuses never reaches the decoder
    EXPECT_FALSE(read_pipeline_declarations(changed("unread.oass", "read  camera_buffer    { at = 3 }", "read  camra_buffer    { at = 3 }")).has_value());

    /// a change the renderer can take is taken
    const opt<pipeline_definition> brighter = read_pipeline_declarations(changed("brighter.oass", "set OE_exposure 0.6", "set OE_exposure 0.75"));
    ASSERT_TRUE(brighter.has_value());
    const auto tonemap = std::ranges::find(brighter->passes, "tonemap-pass", &pipeline_pass_definition::name);
    ASSERT_NE(tonemap, brighter->passes.end());
    const auto exposure = std::ranges::find_if(tonemap->uniforms, [](const auto& uniform) { return uniform.second.name == "OE_exposure"; });
    ASSERT_NE(exposure, tonemap->uniforms.end());
    EXPECT_EQ(exposure->second.val.to_string(), value{ 0.75f }.to_string());
  }

  TEST_F(pipeline_declarations_tests, a_footprint_that_is_no_pipeline_is_no_pipeline) {
    footprint_node other_kind = { .kind = asset_hash("material"), .name = "gold" };
    EXPECT_FALSE(pipeline_from_footprint(other_kind, "gold.oass").has_value());
    footprint_node nameless = { .kind = asset_hash("pipeline") };
    EXPECT_FALSE(pipeline_from_footprint(nameless, "none.oass").has_value());
    /// a pipeline of no passes is none the renderer takes
    footprint_node empty = { .kind = asset_hash("pipeline"), .name = "empty" };
    EXPECT_FALSE(pipeline_from_footprint(empty, "empty.oass").has_value());
  }

  TEST_F(pipeline_declarations_tests, with_no_reader_a_file_of_declarations_is_refused) {
    set_pipeline_declarations_reader(nullptr);
    asset::set_declaration_describer(nullptr);
    EXPECT_TRUE(read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass").name.empty());
    EXPECT_EQ(asset::get_type_from_declaration("resources/editor-assets/default-pipeline.oass"), asset::EMPTY);
    register_declaration_readers();
    EXPECT_EQ(read_pipeline_definition_from_file("resources/editor-assets/default-pipeline.oass").name, "default-instancing");
  }

  TEST_F(pipeline_declarations_tests, a_pipeline_written_as_toml_is_refused) {
    /// what a pipeline once was, and the declaration's own text under that name
    const filepath old = write_file("old-pipeline.toml", "asset-type = \"rendering-pipeline\"\nname = \"old\"\nversion = 1\n");
    const pipeline_definition refused = read_pipeline_definition_from_file(old);
    EXPECT_TRUE(refused.name.empty());
    EXPECT_TRUE(refused.passes.empty());
    const pipeline_definition named_toml = read_pipeline_definition_from_file(changed("declared.toml", "set OE_exposure 0.6", "set OE_exposure 0.6"));
    EXPECT_TRUE(named_toml.name.empty());
  }

}  // namespace other
