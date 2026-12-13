/**
 * \file tests/editor/surface_graph_tests.cpp
 *
 * a surface graph: the `.surface` text written from it, read back by the engine's own
 * reader of such files, what is refused, its file read back as it was written, and the
 * copy the editor changes and saves
 **/
#include <filesystem>
#include <fstream>
#include <sstream>

#include "gpu_resource/surface_shader.hpp"

#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"
#include "services/surface_graph.hpp"
#include "services/surface_graph_editor_service.hpp"

namespace other {
  namespace {

    natural_t add(surface_graph& graph, const std::string_view kind) {
      const natural_t id = graph.free_id();
      graph.nodes.push_back(new_surface_graph_node(*find_surface_node_kind(kind), id, { 0.f, 0.f }));
      return id;
    }

    natural_t end_of(const surface_graph& graph, const std::string_view word) {
      const size_t kind = *find_surface_node_kind(word);
      return std::ranges::find(graph.nodes, kind, &surface_graph_node::kind)->id;
    }

    uint8_t pin(const ostd::vector<surface_graph_pin>& pins, const std::string_view name) {
      return static_cast<uint8_t>(std::ranges::find(pins, name, &surface_graph_pin::name) - pins.begin());
    }

    /// joins an output to an input by their names, when the graph lets it. what it
    ///  answers is why it did not
    std::string join(surface_graph& graph, const natural_t from, const std::string_view output, const natural_t to, const std::string_view input) {
      const ostd::vector<surface_node_kind>& kinds = surface_node_kinds();
      const uint8_t out = pin(kinds[graph.find(from)->kind].outputs, output);
      const uint8_t in = pin(kinds[graph.find(to)->kind].inputs, input);
      std::string refusal = surface_graph_link_refusal(graph, from, out, to, in);
      if (refusal.empty()) {
        graph.find(to)->inputs[in].from = from;
        graph.find(to)->inputs[in].output = out;
      }
      return refusal;
    }

    bool has(const std::string& text, const std::string_view part) {
      return text.find(part) != std::string::npos;
    }

    std::string text_of(const filepath& file) {
      std::ifstream in{ file, std::ios::binary };
      std::ostringstream text;
      text << in.rdbuf();
      return text.str();
    }

  }  // namespace

  class surface_graph_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-surface-graph-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
      /// a file's time is what the test says it is: two writes in one moment are two times
      service.written_at = [this](const filepath&) -> int64_t {
        return clock;
      };
    }

    void TearDown() override {
      service.close();
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    surface_graph graph = new_surface_graph("shade");
    surface_graph_editor_service service;
    filepath sandbox;
    int64_t clock = 1;
  };

  TEST_F(surface_graph_tests, a_new_graph_writes_a_surface_function_that_changes_nothing) {
    EXPECT_TRUE(surface_graph_problems(graph).empty());
    const std::string text = surface_graph_text(graph, "shade.oass");
    EXPECT_TRUE(written_from_a_surface_graph(text));
    EXPECT_TRUE(has(text, "void surface(in oe_point at, inout oe_surface s) {\n}\n")) << text;
    EXPECT_FALSE(has(text, "void vertex")) << text;

    const surface_parse_result read = read_surface_text(text, "shade");
    ASSERT_TRUE(read.success()) << read.error;
    EXPECT_TRUE(read.made->fills_surface());
    EXPECT_FALSE(read.made->moves_vertices());
    EXPECT_TRUE(read.made->params.empty());
  }

  TEST_F(surface_graph_tests, nodes_are_written_a_line_each_in_the_order_the_links_say) {
    const natural_t tint = add(graph, "color");
    const natural_t material = add(graph, "material");
    const natural_t product = add(graph, "multiply");
    const natural_t stray = add(graph, "time");
    graph.find(tint)->name = "tint";
    graph.find(tint)->value = { 0.5f, 0.25f, 1.f, 1.f };
    ASSERT_EQ(join(graph, material, "color", product, "a"), "");
    ASSERT_EQ(join(graph, tint, "out", product, "b"), "");
    ASSERT_EQ(join(graph, product, "out", end_of(graph, "surface"), "color"), "");
    ASSERT_TRUE(surface_graph_problems(graph).empty());

    const std::string text = surface_graph_text(graph, "shade.oass");
    EXPECT_TRUE(has(text, "uniform vec3 tint = vec3(0.5, 0.25, 1.0);\n")) << text;
    const std::string value_line = std::format("  vec3 node_{} = tint;\n", tint);
    const std::string product_line = std::format("  vec3 node_{} = s.color * node_{};\n", product, tint);
    const std::string set_line = std::format("  s.color = node_{};\n", product);
    ASSERT_TRUE(has(text, value_line) && has(text, product_line) && has(text, set_line)) << text;
    EXPECT_LT(text.find(value_line), text.find(product_line));
    EXPECT_LT(text.find(product_line), text.find(set_line));
    /// a node no end is reached from is kept in the graph and not written
    EXPECT_FALSE(has(text, std::format("node_{}", stray))) << text;

    const surface_parse_result read = read_surface_text(text, "shade");
    ASSERT_TRUE(read.success()) << read.error;
    ASSERT_EQ(read.made->params.size(), 1u);
    EXPECT_EQ(read.made->params[0].name, "tint");
    EXPECT_FALSE(read.made->params[0].picture);
  }

  TEST_F(surface_graph_tests, a_number_is_spread_and_three_and_four_fit_each_other) {
    const natural_t surface = end_of(graph, "surface");
    const natural_t tint = add(graph, "tint");
    const natural_t number = add(graph, "number");
    const natural_t color = add(graph, "color");
    graph.find(number)->value.x = 0.25f;
    ASSERT_EQ(join(graph, tint, "out", surface, "color"), "");
    ASSERT_EQ(join(graph, number, "out", surface, "glow"), "");
    ASSERT_EQ(join(graph, color, "out", end_of(graph, "vertex"), "own"), "");
    EXPECT_EQ(surface_graph_width(graph, tint, 0), 4);
    EXPECT_EQ(surface_graph_width(graph, color, 0), 3);

    const std::string text = surface_graph_text(graph, "shade.oass");
    EXPECT_TRUE(has(text, std::format("  s.color = node_{}.xyz;\n", tint))) << text;
    EXPECT_TRUE(has(text, std::format("  float node_{} = 0.25;\n", number))) << text;
    EXPECT_TRUE(has(text, std::format("  s.emission = vec3(node_{});\n", number))) << text;
    EXPECT_TRUE(has(text, std::format("  v.own = vec4(node_{}, 1.0);\n", color))) << text;
    /// a sum is as wide as the widest thing joined to it, and its own number is spread
    const natural_t sum = add(graph, "add");
    ASSERT_EQ(join(graph, tint, "out", sum, "a"), "");
    graph.find(sum)->inputs[1].value.x = 2.f;
    ASSERT_EQ(join(graph, sum, "out", surface, "through"), "");
    EXPECT_TRUE(has(surface_graph_text(graph, "shade.oass"), std::format("  vec4 node_{} = node_{} + vec4(2.0);\n", sum, tint)));
  }

  TEST_F(surface_graph_tests, a_link_that_does_not_fit_or_closes_a_ring_is_refused) {
    const natural_t surface = end_of(graph, "surface");
    const natural_t uv = add(graph, "uv");
    EXPECT_NE(join(graph, uv, "out", surface, "color"), "");
    EXPECT_EQ(graph.find(surface)->inputs[0].from, 0u);
    /// three numbers into one: split first
    const natural_t normal = add(graph, "normal");
    EXPECT_NE(join(graph, normal, "out", surface, "roughness"), "");

    const natural_t first = add(graph, "add");
    const natural_t second = add(graph, "add");
    ASSERT_EQ(join(graph, first, "out", second, "a"), "");
    EXPECT_NE(join(graph, second, "out", first, "a"), "");
    EXPECT_NE(join(graph, first, "out", first, "b"), "");

    /// what only a surface has cannot be on the way to a vertex, however far back
    const natural_t depth = add(graph, "depth-behind");
    const natural_t scaled = add(graph, "multiply");
    ASSERT_EQ(join(graph, depth, "out", scaled, "a"), "");
    const std::string refusal = join(graph, scaled, "out", end_of(graph, "vertex"), "position");
    EXPECT_TRUE(has(refusal, "Depth Behind")) << refusal;
    EXPECT_TRUE(surface_graph_problems(graph).empty());
  }

  TEST_F(surface_graph_tests, a_vertex_function_is_written_when_something_is_joined_to_vertex) {
    const natural_t place = add(graph, "model-position");
    const natural_t noise = add(graph, "noise");
    const natural_t moved = add(graph, "add");
    ASSERT_EQ(join(graph, place, "out", noise, "at"), "");
    ASSERT_EQ(join(graph, place, "out", moved, "a"), "");
    ASSERT_EQ(join(graph, noise, "out", moved, "b"), "");
    ASSERT_EQ(join(graph, moved, "out", end_of(graph, "vertex"), "position"), "");
    ASSERT_TRUE(surface_graph_problems(graph).empty());

    const std::string text = surface_graph_text(graph, "shade.oass");
    EXPECT_TRUE(has(text, "void vertex(inout oe_vertex v) {\n")) << text;
    EXPECT_TRUE(has(text, "float node_noise(vec3 p) {\n")) << text;
    EXPECT_TRUE(has(text, std::format("  float node_{} = node_noise(node_{} * 8.0);\n", noise, place))) << text;
    EXPECT_TRUE(has(text, std::format("  vec3 node_{} = node_{} + vec3(node_{});\n", moved, place, noise))) << text;
    EXPECT_TRUE(has(text, std::format("  v.position = node_{};\n", moved))) << text;

    const surface_parse_result read = read_surface_text(text, "shade");
    ASSERT_TRUE(read.success()) << read.error;
    EXPECT_TRUE(read.made->moves_vertices());
    EXPECT_TRUE(read.made->fills_surface());
  }

  TEST_F(surface_graph_tests, a_picture_is_a_uniform_and_needs_a_name) {
    const natural_t picture = add(graph, "picture");
    ASSERT_EQ(join(graph, picture, "color", end_of(graph, "surface"), "color"), "");
    ASSERT_EQ(join(graph, picture, "a", end_of(graph, "surface"), "alpha"), "");
    ASSERT_EQ(surface_graph_problems(graph).size(), 1u);
    EXPECT_EQ(surface_graph_problems(graph)[0].node, picture);

    graph.find(picture)->name = "stripes";
    ASSERT_TRUE(surface_graph_problems(graph).empty());
    const std::string text = surface_graph_text(graph, "shade.oass");
    EXPECT_TRUE(has(text, "uniform sampler2D stripes;\n")) << text;
    EXPECT_TRUE(has(text, std::format("  vec4 node_{} = texture(stripes, at.uv);\n", picture))) << text;
    EXPECT_TRUE(has(text, std::format("  s.color = node_{}.xyz;\n", picture))) << text;
    EXPECT_TRUE(has(text, std::format("  s.alpha = node_{}.a;\n", picture))) << text;

    const surface_parse_result read = read_surface_text(text, "shade");
    ASSERT_TRUE(read.success()) << read.error;
    ASSERT_EQ(read.made->params.size(), 1u);
    EXPECT_TRUE(read.made->params[0].picture);

    /// a name of the engine's, a word of the shader's, and a name two nodes have
    EXPECT_TRUE(surface_graph_name_problem("OE_time").has_value());
    EXPECT_TRUE(surface_graph_name_problem("at").has_value());
    EXPECT_TRUE(surface_graph_name_problem("two words").has_value());
    EXPECT_FALSE(surface_graph_name_problem("wave_height").has_value());
    const natural_t number = add(graph, "number");
    graph.find(number)->name = "stripes";
    ASSERT_EQ(join(graph, number, "out", end_of(graph, "surface"), "roughness"), "");
    EXPECT_FALSE(surface_graph_problems(graph).empty());
  }

  TEST_F(surface_graph_tests, a_code_node_writes_its_users_expression) {
    const natural_t uv = add(graph, "uv");
    const natural_t code = add(graph, "code");
    graph.find(code)->code = "vec3(a, sin(b * 6.0))";
    graph.find(code)->inputs[1].value.x = 2.f;
    ASSERT_EQ(join(graph, uv, "out", code, "a"), "");
    ASSERT_EQ(join(graph, code, "out", end_of(graph, "surface"), "color"), "");
    ASSERT_TRUE(surface_graph_problems(graph).empty());
    const std::string text = surface_graph_text(graph, "shade.oass");
    EXPECT_TRUE(has(text, std::format("  vec3 node_{0}; {{ vec2 a = node_{1}; float b = 2.0; float c = 0.0; float d = 0.0; node_{0} = vec3(vec3(a, sin(b * 6.0))); }}\n", code, uv))) << text;

    graph.find(code)->code = "  ";
    EXPECT_EQ(surface_graph_problems(graph).size(), 1u);
  }

  TEST_F(surface_graph_tests, a_graph_is_read_back_from_its_file_as_it_was_written) {
    const natural_t picture = add(graph, "picture");
    const natural_t scroll = add(graph, "scroll");
    const natural_t code = add(graph, "code");
    const natural_t join_node = add(graph, "join");
    graph.find(picture)->name = "stripes";
    graph.find(picture)->at = { -320.5f, 48.f };
    graph.find(scroll)->inputs[1].value = { 0.5f, -0.25f, 0.f, 0.f };
    graph.find(code)->code = "a * \"b\"";
    graph.find(join_node)->size = 4;
    ASSERT_EQ(join(graph, scroll, "out", picture, "uv"), "");
    ASSERT_EQ(join(graph, picture, "g", code, "a"), "");
    ASSERT_EQ(join(graph, code, "out", end_of(graph, "surface"), "color"), "");

    const filepath file = sandbox / "shade.oass";
    ASSERT_EQ(write_surface_graph_file(file, graph), "");
    const surface_graph_parse_result read = read_surface_graph_file(file);
    ASSERT_TRUE(read.success()) << read.error;
    EXPECT_TRUE(*read.graph == graph) << surface_graph_declaration_text(*read.graph);

    /// a file that names what there is not is said as wrong, and is no graph
    std::ofstream{ sandbox / "wrong.oass", std::ios::binary } << "surface-graph wrong {\n  surface-node n1 { type = \"sprocket\" }\n  surface-node n2 {\n    type = \"add\"\n    surface-input { of = \"a\"  from = \"n9\" }\n  }\n}\n";
    const surface_graph_parse_result wrong = read_surface_graph_file(sandbox / "wrong.oass");
    EXPECT_FALSE(wrong.success());
    EXPECT_TRUE(has(wrong.error, "sprocket") && has(wrong.error, "n9")) << wrong.error;
  }

  TEST_F(surface_graph_tests, a_save_writes_the_graph_and_the_surface_file_beside_it) {
    const filepath file = sandbox / "glow.oass";
    ASSERT_EQ(service.create(file), "");
    EXPECT_TRUE(written_from_a_surface_graph(text_of(sandbox / "glow.surface")));
    EXPECT_NE(service.create(file), "");

    ASSERT_EQ(service.open(file), "");
    EXPECT_FALSE(service.dirty());
    natural_t number = 0;
    ASSERT_EQ(service.add_node("number", { 10.f, 20.f }, &number), "");
    ASSERT_EQ(service.set_name(number, "strength"), "");
    ASSERT_EQ(service.set_value(number, { 0.75f, 0.f, 0.f, 0.f }), "");
    const natural_t surface = end_of(service.copy(), "surface");
    ASSERT_EQ(service.link(number, 0, surface, 3), "");
    EXPECT_TRUE(service.dirty());
    EXPECT_NE(service.remove_node(surface), "");
    EXPECT_NE(service.add_node("surface", { 0.f, 0.f }), "");

    ++clock;
    ASSERT_EQ(service.save(), "");
    EXPECT_FALSE(service.dirty());
    const std::string written = text_of(sandbox / "glow.surface");
    EXPECT_TRUE(has(written, "uniform float strength = 0.75;\n")) << written;
    EXPECT_TRUE(has(written, std::format("  s.roughness = node_{};\n", number))) << written;
    ASSERT_TRUE(read_surface_text(written, "glow").success());

    surface_graph_editor_service again;
    ASSERT_EQ(again.open(file), "");
    EXPECT_TRUE(again.copy() == service.copy());
  }

  TEST_F(surface_graph_tests, a_surface_file_no_graph_wrote_is_not_written_over) {
    std::ofstream{ sandbox / "mine.surface", std::ios::binary } << "void surface(in oe_point at, inout oe_surface s) {\n}\n";
    EXPECT_NE(service.create(sandbox / "mine.oass"), "");
    EXPECT_FALSE(std::filesystem::exists(sandbox / "mine.oass"));

    /// and one put there after the graph was made stops a save
    ASSERT_EQ(service.create(sandbox / "ours.oass"), "");
    ASSERT_EQ(service.open(sandbox / "ours.oass"), "");
    std::ofstream{ sandbox / "ours.surface", std::ios::binary | std::ios::trunc } << "// by hand\nvoid surface(in oe_point at, inout oe_surface s) {\n}\n";
    ASSERT_EQ(service.add_node("time", { 0.f, 0.f }), "");
    EXPECT_NE(service.save(), "");
    EXPECT_TRUE(has(text_of(sandbox / "ours.surface"), "// by hand"));
  }

  TEST_F(surface_graph_tests, a_change_is_undone_and_done_again) {
    ASSERT_EQ(service.create(sandbox / "steps.oass"), "");
    ASSERT_EQ(service.open(sandbox / "steps.oass"), "");
    const surface_graph first = service.copy();
    natural_t time = 0;
    ASSERT_EQ(service.add_node("time", { 0.f, 0.f }, &time), "");
    /// several changes between the two are one step
    service.begin_step("Move Nodes");
    ASSERT_EQ(service.move_node(time, { 40.f, 40.f }), "");
    ASSERT_EQ(service.move_node(1, { 500.f, 40.f }), "");
    service.end_step();
    const surface_graph moved = service.copy();
    EXPECT_EQ(service.undo_name(), "Move Nodes");

    service.undo();
    EXPECT_EQ(service.copy().find(time)->at, glm::vec2(0.f, 0.f));
    service.undo();
    EXPECT_TRUE(service.copy() == first);
    EXPECT_FALSE(service.can_undo());
    service.redo();
    service.redo();
    EXPECT_TRUE(service.copy() == moved);
    /// a refused change is no step
    EXPECT_NE(service.link(time, 0, time, 0), "");
    EXPECT_NE(service.set_name(time, "x"), "");
    EXPECT_EQ(service.undo_name(), "Move Nodes");
  }

}  // namespace other
