/**
 * \file services/surface_graph.cpp
 **/
#include "services/surface_graph.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>

#include "core/profiler.hpp"

#include "gpu_resource/surface_shader.hpp"

#include "render/animation_graph_declarations.hpp"
#include "render/pipeline_declarations.hpp"
#include "vm/command_files/asset_block.hpp"

namespace other {
  namespace {

    constexpr std::string_view kGraphKind = "surface-graph";
    constexpr std::string_view kNodeKind = "surface-node";
    constexpr std::string_view kInputKind = "surface-input";
    constexpr std::string_view kWrittenMark = "// written from the surface graph";
    constexpr std::string_view kTypes[] = { "float", "float", "vec2", "vec3", "vec4" };

    /// soft noise from a place, 0 to 1: written into a file that has a Noise node
    constexpr std::string_view kNoiseText =
      "float node_hash(vec3 p) {\n"
      "  p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3)) * 17.0;\n"
      "  return fract(p.x * p.y * p.z * (p.x + p.y + p.z));\n"
      "}\n"
      "float node_noise(vec3 p) {\n"
      "  vec3 i = floor(p);\n"
      "  vec3 f = fract(p);\n"
      "  f = f * f * (3.0 - 2.0 * f);\n"
      "  float near = mix(mix(node_hash(i), node_hash(i + vec3(1.0, 0.0, 0.0)), f.x), mix(node_hash(i + vec3(0.0, 1.0, 0.0)), node_hash(i + vec3(1.0, 1.0, 0.0)), f.x), f.y);\n"
      "  float far = mix(mix(node_hash(i + vec3(0.0, 0.0, 1.0)), node_hash(i + vec3(1.0, 0.0, 1.0)), f.x), mix(node_hash(i + vec3(0.0, 1.0, 1.0)), node_hash(i + vec3(1.0, 1.0, 1.0)), f.x), f.y);\n"
      "  return mix(near, far, f.z);\n"
      "}\n\n";

    /// a bumped normal from a height, by how the height changes across the screen
    constexpr std::string_view kBumpLine =
      "normalize(abs(dot(dFdx(at.position), cross(dFdy(at.position), s.normal))) * s.normal - sign(dot(dFdx(at.position), cross(dFdy(at.position), s.normal))) * {strength} * "
      "(dFdx({height}) * cross(dFdy(at.position), s.normal) + dFdy({height}) * cross(s.normal, dFdx(at.position))))";

    /// names a uniform cannot have: what the written text itself says
    constexpr std::string_view kTakenNames[] = {
      "at",
      "s",
      "v",
      "float",
      "int",
      "bool",
      "vec2",
      "vec3",
      "vec4",
      "mat3",
      "mat4",
      "sampler2D",
      "uniform",
      "in",
      "out",
      "inout",
      "void",
      "if",
      "else",
      "for",
      "while",
      "return",
      "true",
      "false",
      "const",
      "texture",
      "mix",
      "clamp",
      "pow",
      "dot",
      "cross",
      "normalize",
      "length",
      "min",
      "max",
      "abs",
      "fract",
      "floor",
      "sin",
      "cos",
      "step",
      "smoothstep",
      "sign",
      "dFdx",
      "dFdy",
    };

    surface_graph_pin any(const std::string_view name, const float unsaid = 0.f) {
      return { .name = name, .unsaid = { unsaid, 0.f, 0.f, 0.f } };
    }

    surface_graph_pin wide(const std::string_view name, const uint8_t width, const glm::vec4& unsaid = { 0.f, 0.f, 0.f, 0.f }) {
      return { .name = name, .width = width, .unsaid = unsaid };
    }

    surface_graph_pin given(const std::string_view name, const uint8_t width, const std::string_view unsaid_is, const bool padded = false) {
      return { .name = name, .width = width, .unsaid_is = unsaid_is, .padded = padded };
    }

    surface_graph_pin out(const std::string_view name = "out", const uint8_t width = 0, const std::string_view text = "") {
      return { .name = name, .width = width, .text = text };
    }

    /// what a point has: one line, no inputs
    surface_node_kind point(const std::string_view word, const std::string_view title, const uint8_t width, const uint8_t stages, const std::string_view line,
                            const std::string_view vertex_line = "") {
      return { .word = word, .title = title, .group = "Point", .stages = stages, .width = width, .line = line, .vertex_line = vertex_line, .outputs = { out() } };
    }

    surface_node_kind sum(const std::string_view word, const std::string_view title, const std::string_view line, ostd::vector<surface_graph_pin> inputs, const uint8_t width = 0) {
      return { .word = word, .title = title, .group = "Sums", .width = width, .line = line, .inputs = std::move(inputs), .outputs = { out() } };
    }

    ostd::vector<surface_node_kind> make_kinds() {
      constexpr uint8_t kBoth = kSurfaceStage | kVertexStage;
      ostd::vector<surface_node_kind> kinds;
      kinds.push_back({
        .word = "surface",
        .title = "Surface",
        .stages = kSurfaceStage,
        .flags = kNodeFixed,
        .inputs = {
          { .name = "color", .width = 3, .text = "s.color = {};" },
          { .name = "alpha", .width = 1, .text = "s.alpha = {};" },
          { .name = "normal", .width = 3, .text = "s.normal = normalize({});" },
          { .name = "roughness", .width = 1, .text = "s.roughness = {};" },
          { .name = "metalness", .width = 1, .text = "s.metalness = {};" },
          { .name = "glow", .width = 3, .text = "s.emission = {};" },
          { .name = "occlusion", .width = 1, .text = "s.occlusion = {};" },
          { .name = "lit", .width = 1, .text = "s.lit = {} > 0.5;" },
          { .name = "mirror", .width = 1, .text = "s.mirror = {};" },
          { .name = "shadowed", .width = 1, .text = "s.shadowed = {} > 0.5;" },
          { .name = "bend", .width = 1, .text = "s.bend = {};" },
          { .name = "through", .width = 3, .text = "s.through = {};" },
        },
      });
      kinds.push_back({
        .word = "vertex",
        .title = "Vertex",
        .stages = kVertexStage,
        .flags = kNodeFixed,
        .inputs = {
          { .name = "position", .width = 3, .text = "v.position = {};" },
          { .name = "normal", .width = 3, .text = "v.normal = {};" },
          { .name = "uv", .width = 2, .text = "v.uv = {};" },
          { .name = "own", .width = 4, .text = "v.own = {};" },
        },
      });

      kinds.push_back(point("uv", "UV", 2, kBoth, "at.uv", "v.uv"));
      kinds.push_back(point("position", "Position", 3, kBoth, "at.position", "(oe_model_matrix() * vec4(v.position, 1.0)).xyz"));
      kinds.push_back(point("normal", "Normal", 3, kBoth, "at.normal", "normalize(mat3(oe_model_matrix()) * v.normal)"));
      kinds.push_back(point("tangent", "Tangent", 3, kSurfaceStage, "at.tangent"));
      kinds.push_back(point("to-eye", "To Eye", 3, kSurfaceStage, "at.eye"));
      kinds.push_back(point("tint", "Tint", 4, kSurfaceStage, "at.tint"));
      kinds.push_back(point("front", "Front", 1, kSurfaceStage, "(at.front ? 1.0 : 0.0)"));
      kinds.push_back(point("depth-behind", "Depth Behind", 1, kSurfaceStage, "at.depth_behind"));
      kinds.push_back(point("time", "Time", 1, kBoth, "OE_time"));
      kinds.push_back(point("own", "Own", 4, kSurfaceStage, "at.own"));
      kinds.push_back(point("model-position", "Model Position", 3, kVertexStage, "v.position"));
      kinds.push_back(point("model-normal", "Model Normal", 3, kVertexStage, "v.normal"));
      kinds.push_back({
        .word = "material",
        .title = "Material",
        .group = "Point",
        .stages = kSurfaceStage,
        .outputs = {
          out("color", 3, "s.color"),
          out("alpha", 1, "s.alpha"),
          out("normal", 3, "s.normal"),
          out("roughness", 1, "s.roughness"),
          out("metalness", 1, "s.metalness"),
          out("glow", 3, "s.emission"),
          out("occlusion", 1, "s.occlusion"),
        },
      });

      kinds.push_back({ .word = "number", .title = "Number", .group = "Values", .flags = kNodeNamed | kNodeValued, .width = 1, .outputs = { out() } });
      kinds.push_back({ .word = "vector-2", .title = "Vector 2", .group = "Values", .flags = kNodeNamed | kNodeValued, .width = 2, .outputs = { out() } });
      kinds.push_back({
        .word = "color",
        .title = "Colour",
        .group = "Values",
        .flags = kNodeNamed | kNodeValued | kNodeSized,
        .least_size = 3,
        .most_size = 4,
        .first_size = 3,
        .outputs = { out() },
      });
      kinds.push_back({
        .word = "picture",
        .title = "Picture",
        .group = "Values",
        .flags = kNodeNamed | kNodePicture,
        .width = 4,
        .inputs = { given("uv", 2, "uv") },
        .outputs = { out("color", 4), out("r", 1, "{n}.r"), out("g", 1, "{n}.g"), out("b", 1, "{n}.b"), out("a", 1, "{n}.a") },
      });

      kinds.push_back(sum("add", "Add", "{a} + {b}", { any("a"), any("b") }));
      kinds.push_back(sum("subtract", "Subtract", "{a} - {b}", { any("a"), any("b") }));
      kinds.push_back(sum("multiply", "Multiply", "{a} * {b}", { any("a"), any("b", 1.f) }));
      kinds.push_back(sum("divide", "Divide", "{a} / {b}", { any("a"), any("b", 1.f) }));
      kinds.push_back(sum("power", "Power", "pow({a}, {b})", { any("a"), any("b", 1.f) }));
      kinds.push_back(sum("min", "Min", "min({a}, {b})", { any("a"), any("b") }));
      kinds.push_back(sum("max", "Max", "max({a}, {b})", { any("a"), any("b") }));
      kinds.push_back(sum("mix", "Mix", "mix({a}, {b}, {by})", { any("a"), any("b", 1.f), wide("by", 1, { 0.5f, 0.f, 0.f, 0.f }) }));
      kinds.push_back(sum("clamp", "Clamp", "clamp({x}, {from}, {to})", { any("x"), wide("from", 1), wide("to", 1, { 1.f, 0.f, 0.f, 0.f }) }));
      kinds.push_back(sum("saturate", "Saturate", "clamp({x}, 0.0, 1.0)", { any("x") }));
      kinds.push_back(sum("one-minus", "One Minus", "1.0 - {x}", { any("x") }));
      kinds.push_back(sum("abs", "Abs", "abs({x})", { any("x") }));
      kinds.push_back(sum("fract", "Fract", "fract({x})", { any("x") }));
      kinds.push_back(sum("floor", "Floor", "floor({x})", { any("x") }));
      kinds.push_back(sum("sin", "Sin", "sin({x})", { any("x") }));
      kinds.push_back(sum("cos", "Cos", "cos({x})", { any("x") }));
      kinds.push_back(sum("step", "Step", "step({edge}, {x})", { wide("edge", 1, { 0.5f, 0.f, 0.f, 0.f }), any("x") }));
      kinds.push_back(sum("smooth-step", "Smooth Step", "smoothstep({from}, {to}, {x})", { wide("from", 1), wide("to", 1, { 1.f, 0.f, 0.f, 0.f }), any("x") }));
      kinds.push_back(sum("dot", "Dot", "dot({a}, {b})", { any("a"), any("b") }, 1));
      kinds.push_back(sum("cross", "Cross", "cross({a}, {b})", { wide("a", 3, { 1.f, 0.f, 0.f, 0.f }), wide("b", 3, { 0.f, 1.f, 0.f, 0.f }) }, 3));
      kinds.push_back(sum("normalize", "Normalize", "normalize({v})", { any("v", 1.f) }));
      kinds.push_back(sum("length", "Length", "length({v})", { any("v") }, 1));

      kinds.push_back({
        .word = "split",
        .title = "Split",
        .group = "Shape",
        .width = 4,
        .line = "{v}",
        .inputs = { { .name = "v", .width = 4, .padded = true } },
        .outputs = { out("x", 1, "{n}.x"), out("y", 1, "{n}.y"), out("z", 1, "{n}.z"), out("w", 1, "{n}.w") },
      });
      kinds.push_back({
        .word = "join",
        .title = "Join",
        .group = "Shape",
        .flags = kNodeSized,
        .least_size = 2,
        .most_size = 4,
        .first_size = 3,
        .inputs = { wide("x", 1), wide("y", 1), wide("z", 1), wide("w", 1, { 1.f, 0.f, 0.f, 0.f }) },
        .outputs = { out() },
      });

      kinds.push_back({
        .word = "fresnel",
        .title = "Fresnel",
        .group = "Ready Made",
        .stages = kSurfaceStage,
        .width = 1,
        .line = "pow(1.0 - clamp(dot(normalize({normal}), at.eye), 0.0, 1.0), {power})",
        .inputs = { given("normal", 3, "normal"), wide("power", 1, { 5.f, 0.f, 0.f, 0.f }) },
        .outputs = { out() },
      });
      kinds.push_back({
        .word = "noise",
        .title = "Noise",
        .group = "Ready Made",
        .width = 1,
        .line = "node_noise({at} * {size})",
        .inputs = { given("at", 3, "uv", true), wide("size", 1, { 8.f, 0.f, 0.f, 0.f }) },
        .outputs = { out() },
      });
      kinds.push_back({
        .word = "scroll",
        .title = "Scroll",
        .group = "Ready Made",
        .width = 2,
        .line = "{uv} + {speed} * OE_time",
        .inputs = { given("uv", 2, "uv"), wide("speed", 2, { 0.1f, 0.f, 0.f, 0.f }) },
        .outputs = { out() },
      });
      kinds.push_back({
        .word = "normal-from-height",
        .title = "Normal From Height",
        .group = "Ready Made",
        .stages = kSurfaceStage,
        .width = 3,
        .line = kBumpLine,
        .inputs = { wide("height", 1), wide("strength", 1, { 1.f, 0.f, 0.f, 0.f }) },
        .outputs = { out() },
      });

      kinds.push_back({
        .word = "code",
        .title = "Code",
        .group = "Code",
        .flags = kNodeCode | kNodeSized,
        .least_size = 1,
        .most_size = 4,
        .first_size = 3,
        .inputs = { any("a"), any("b"), any("c"), any("d") },
        .outputs = { out() },
      });
      return kinds;
    }

    const surface_node_kind& kind_of(const surface_graph_node& node) {
      const ostd::vector<surface_node_kind>& kinds = surface_node_kinds();
      return kinds[std::min(node.kind, kinds.size() - 1)];
    }

    /// with a point always, so that GLSL and a file of declarations read a decimal
    std::string number_text(const float value) {
      if (!std::isfinite(value)) {
        return "0.0";
      }
      std::string text = std::format("{}", value);
      if (text.find_first_of(".e") == std::string::npos) {
        text += ".0";
      }
      return text;
    }

    std::string literal(const glm::vec4& value, const uint8_t width) {
      if (width <= 1) {
        return number_text(value.x);
      }
      std::string text = std::format("{}(", kTypes[width]);
      for (uint8_t i = 0; i < width; ++i) {
        text += std::format("{}{}", i == 0 ? "" : ", ", number_text(value[i]));
      }
      return text + ")";
    }

    std::string variable(const surface_graph_node& node) {
      return std::format("node_{}", node.id);
    }

    std::string replaced(const std::string_view text, const std::string_view what, const std::string_view with) {
      std::string made{ text };
      for (size_t at = made.find(what); at != std::string::npos; at = made.find(what, at + with.size())) {
        made.replace(at, what.size(), with);
      }
      return made;
    }

    uint8_t output_width(const surface_graph& graph, const surface_graph_node& node, uint8_t output, size_t depth);

    /// as many numbers as the widest thing joined to an input that takes any
    uint8_t common_width(const surface_graph& graph, const surface_graph_node& node, const size_t depth) {
      uint8_t widest = 1;
      /// a file may hold links that close a ring: they are said as wrong, not followed
      if (depth > graph.nodes.size()) {
        return widest;
      }
      const surface_node_kind& kind = kind_of(node);
      for (size_t i = 0; i < kind.inputs.size() && i < node.inputs.size(); ++i) {
        if (kind.inputs[i].width != 0 || node.inputs[i].from == 0) {
          continue;
        }
        if (const surface_graph_node* source = graph.find(node.inputs[i].from); source != nullptr) {
          widest = std::max(widest, output_width(graph, *source, node.inputs[i].output, depth + 1));
        }
      }
      return widest;
    }

    uint8_t line_width(const surface_graph& graph, const surface_graph_node& node, const size_t depth) {
      const surface_node_kind& kind = kind_of(node);
      if (kind.is(kNodeSized)) {
        return std::clamp(node.size, kind.least_size, kind.most_size);
      }
      return kind.width != 0 ? kind.width : common_width(graph, node, depth);
    }

    uint8_t output_width(const surface_graph& graph, const surface_graph_node& node, const uint8_t output, const size_t depth) {
      const surface_node_kind& kind = kind_of(node);
      if (output >= kind.outputs.size()) {
        return 0;
      }
      return kind.outputs[output].width != 0 ? kind.outputs[output].width : line_width(graph, node, depth);
    }

    /// how wide what is joined to an input is, or 0 with nothing joined that is there
    uint8_t source_width(const surface_graph& graph, const surface_graph_input& input) {
      const surface_graph_node* source = input.from != 0 ? graph.find(input.from) : nullptr;
      return source != nullptr ? output_width(graph, *source, input.output, 0) : 0;
    }

    uint8_t input_width(const surface_graph& graph, const surface_graph_node& node, const size_t input) {
      const surface_node_kind& kind = kind_of(node);
      if (input >= kind.inputs.size() || input >= node.inputs.size()) {
        return 0;
      }
      /// an expression of its user's takes whatever is joined, as wide as it is
      if (kind.is(kNodeCode)) {
        return std::max<uint8_t>(source_width(graph, node.inputs[input]), 1);
      }
      return kind.inputs[input].width != 0 ? kind.inputs[input].width : common_width(graph, node, 0);
    }

    bool fits(const uint8_t from, const uint8_t to, const bool padded) {
      return from == to || from == 1 || (from == 3 && to == 4) || (from == 4 && to == 3) || (padded && from < to);
    }

    /// an expression that is from numbers as one that is to: a number is spread, 3 gets
    ///  a 1 at its end and 4 loses its last
    std::string fitted(const std::string& text, const uint8_t from, const uint8_t to, const bool padded) {
      if (from == to || to == 0) {
        return text;
      }
      if (padded && from < to) {
        std::string made = std::format("{}({}", kTypes[to], text);
        for (uint8_t i = from; i < to; ++i) {
          made += ", 0.0";
        }
        return made + ")";
      }
      if (from == 1) {
        return std::format("{}({})", kTypes[to], text);
      }
      if (from == 3 && to == 4) {
        return std::format("vec4({}, 1.0)", text);
      }
      return from == 4 && to == 3 ? std::format("{}.xyz", text) : text;
    }

    std::string output_text(const surface_graph_node& node, const uint8_t output) {
      const surface_node_kind& kind = kind_of(node);
      const std::string_view text = output < kind.outputs.size() ? kind.outputs[output].text : std::string_view{};
      return text.empty() ? variable(node) : replaced(text, "{n}", variable(node));
    }

    /// what an input is in a function's text: what is joined to it, made to fit, or what
    ///  it is with nothing joined
    std::string input_text(const surface_graph& graph, const surface_graph_node& node, const size_t input, const uint8_t stage) {
      const surface_graph_pin& pin = kind_of(node).inputs[input];
      const surface_graph_input& given_to = node.inputs[input];
      const uint8_t width = input_width(graph, node, input);
      if (const surface_graph_node* source = given_to.from != 0 ? graph.find(given_to.from) : nullptr; source != nullptr) {
        return fitted(output_text(*source, given_to.output), output_width(graph, *source, given_to.output, 0), width, pin.padded);
      }
      if (pin.unsaid_is == "uv") {
        return fitted(stage == kVertexStage ? "v.uv" : "at.uv", 2, width, pin.padded);
      }
      if (pin.unsaid_is == "normal") {
        return fitted("s.normal", 3, width, pin.padded);
      }
      /// an input that takes any width has one number of its own, spread to all of them
      return pin.width == 0 ? fitted(number_text(given_to.value.x), 1, width, false) : literal(given_to.value, pin.width);
    }

    /// a node's line in one function, or nothing for a node that has none
    std::string node_line(const surface_graph& graph, const surface_graph_node& node, const uint8_t stage) {
      const surface_node_kind& kind = kind_of(node);
      const uint8_t width = line_width(graph, node, 0);
      const std::string_view type = kTypes[width];
      const std::string name = variable(node);
      if (kind.is(kNodeCode)) {
        std::string line = std::format("{} {}; {{ ", type, name);
        for (size_t i = 0; i < kind.inputs.size(); ++i) {
          line += std::format("{} {} = {}; ", kTypes[input_width(graph, node, i)], kind.inputs[i].name, input_text(graph, node, i, stage));
        }
        return line + std::format("{} = {}({}); }}", name, type, node.code);
      }
      if (kind.is(kNodePicture)) {
        return std::format("vec4 {} = texture({}, {});", name, node.name, input_text(graph, node, 0, stage));
      }
      if (kind.is(kNodeValued)) {
        return std::format("{} {} = {};", type, name, node.name.empty() ? literal(node.value, width) : node.name);
      }
      if (kind.word == "join") {
        std::string line = std::format("{} {} = {}(", type, name, type);
        for (uint8_t i = 0; i < width; ++i) {
          line += std::format("{}{}", i == 0 ? "" : ", ", input_text(graph, node, i, stage));
        }
        return line + ");";
      }
      const std::string_view said = stage == kVertexStage && !kind.vertex_line.empty() ? kind.vertex_line : kind.line;
      if (said.empty()) {
        return {};
      }
      std::string line = std::format("{} {} = ", type, name);
      for (size_t at = 0; at < said.size();) {
        const size_t open = said.find('{', at);
        const size_t close = open != std::string_view::npos ? said.find('}', open) : std::string_view::npos;
        if (close == std::string_view::npos) {
          line += said.substr(at);
          break;
        }
        line += said.substr(at, open - at);
        const std::string_view word = said.substr(open + 1, close - open - 1);
        const auto pin = std::ranges::find(kind.inputs, word, &surface_graph_pin::name);
        line += word == "T" ? std::string{ type } : pin != kind.inputs.end() ? input_text(graph, node, static_cast<size_t>(pin - kind.inputs.begin()), stage) :
                                                                               std::string{};
        at = close + 1;
      }
      return line + ";";
    }

    /// the nodes an input's value comes from, each after those it reads. a node that
    ///  was seen is not gone into again, so a ring ends
    void reach(const surface_graph& graph, const natural_t id, ostd::vector<natural_t>& order, ostd::vector<natural_t>& seen) {
      const surface_graph_node* node = graph.find(id);
      if (node == nullptr || std::ranges::contains(seen, id)) {
        return;
      }
      seen.push_back(id);
      for (const surface_graph_input& input : node->inputs) {
        if (input.from != 0) {
          reach(graph, input.from, order, seen);
        }
      }
      order.push_back(id);
    }

    const surface_graph_node* end_of(const surface_graph& graph, const std::string_view word) {
      const auto found = std::ranges::find_if(graph.nodes, [word](const surface_graph_node& node) -> bool { return kind_of(node).word == word; });
      return found != graph.nodes.end() ? &*found : nullptr;
    }

    /// every node a function is written from, its end last. empty with nothing joined
    ostd::vector<natural_t> written_for(const surface_graph& graph, const surface_graph_node* end) {
      ostd::vector<natural_t> order;
      ostd::vector<natural_t> seen;
      if (end != nullptr && std::ranges::any_of(end->inputs, [](const surface_graph_input& input) -> bool { return input.from != 0; })) {
        reach(graph, end->id, order, seen);
      }
      return order;
    }

    std::string function_body(const surface_graph& graph, const surface_graph_node& end, const uint8_t stage) {
      std::string body;
      const ostd::vector<natural_t> order = written_for(graph, &end);
      for (const natural_t id : order) {
        const surface_graph_node* node = graph.find(id);
        if (node == &end) {
          continue;
        }
        if (const std::string line = node_line(graph, *node, stage); !line.empty()) {
          body += std::format("  {}\n", line);
        }
      }
      const surface_node_kind& kind = kind_of(end);
      for (size_t i = 0; i < kind.inputs.size() && i < end.inputs.size(); ++i) {
        if (end.inputs[i].from != 0 && graph.find(end.inputs[i].from) != nullptr) {
          body += std::format("  {}\n", replaced(kind.inputs[i].text, "{}", input_text(graph, end, i, stage)));
        }
      }
      return body;
    }

    /// whether following what a node reads comes back to a node that is being followed
    bool closes_a_ring(const surface_graph& graph, const natural_t id, ostd::vector<natural_t>& open, ostd::vector<natural_t>& done) {
      if (std::ranges::contains(open, id)) {
        return true;
      }
      const surface_graph_node* node = graph.find(id);
      if (node == nullptr || std::ranges::contains(done, id)) {
        return false;
      }
      open.push_back(id);
      for (const surface_graph_input& input : node->inputs) {
        if (input.from != 0 && closes_a_ring(graph, input.from, open, done)) {
          return true;
        }
      }
      open.pop_back();
      done.push_back(id);
      return false;
    }

    bool has_a_ring(const surface_graph& graph) {
      ostd::vector<natural_t> open;
      ostd::vector<natural_t> done;
      return std::ranges::any_of(graph.nodes, [&](const surface_graph_node& node) -> bool { return closes_a_ring(graph, node.id, open, done); });
    }

    const asset_field* field_of(const asset_node& node, const std::string_view name) {
      const auto found = std::ranges::find(node.fields, name, &asset_field::name);
      return found != node.fields.end() ? &*found : nullptr;
    }

    std::string text_of(const asset_node& node, const std::string_view name) {
      const asset_field* found = field_of(node, name);
      const bool is_text = found != nullptr && (found->value.kind == ASSET_VALUE_TEXT || found->value.kind == ASSET_VALUE_WORD);
      return is_text ? found->value.text : std::string{};
    }

    /// up to four numbers of a list, the rest as they were given
    glm::vec4 numbers_of(const asset_node& node, const std::string_view name, glm::vec4 numbers) {
      const asset_field* found = field_of(node, name);
      if (found == nullptr || found->value.kind != ASSET_VALUE_LIST) {
        return numbers;
      }
      for (size_t i = 0; i < found->value.items.size() && i < 4; ++i) {
        const asset_value& item = found->value.items[i];
        numbers[static_cast<glm::length_t>(i)] = item.kind == ASSET_VALUE_DECIMAL ? static_cast<float>(item.decimal) : static_cast<float>(item.integer);
      }
      return numbers;
    }

    /// 'n12' as 12. nothing for what is no node's name in a file
    opt<natural_t> id_of(const std::string_view name) {
      natural_t id = 0;
      if (name.size() < 2 || name.front() != 'n') {
        return std::nullopt;
      }
      const auto [end, failed] = std::from_chars(name.data() + 1, name.data() + name.size(), id);
      return failed == std::errc{} && end == name.data() + name.size() && id != 0 ? opt<natural_t>{ id } : std::nullopt;
    }

    std::string in_quotes(const std::string_view text) {
      std::string made = "\"";
      for (const char c : text) {
        switch (c) {
          case '\\': made += "\\\\"; break;
          case '"': made += "\\\""; break;
          case '\n': made += "\\n"; break;
          case '\t': made += "\\t"; break;
          default: made += c; break;
        }
      }
      return made + '"';
    }

    std::string list_text(const glm::vec4& value, const uint8_t count) {
      std::string text = "[";
      for (uint8_t i = 0; i < count; ++i) {
        text += std::format("{}{}", i == 0 ? "" : ", ", number_text(value[i]));
      }
      return text + "]";
    }

  }  // namespace

  const ostd::vector<surface_node_kind>& surface_node_kinds() {
    static const ostd::vector<surface_node_kind> kinds = make_kinds();
    return kinds;
  }

  opt<size_t> find_surface_node_kind(const std::string_view word) {
    const ostd::vector<surface_node_kind>& kinds = surface_node_kinds();
    const auto found = std::ranges::find(kinds, word, &surface_node_kind::word);
    return found != kinds.end() ? opt<size_t>{ static_cast<size_t>(found - kinds.begin()) } : std::nullopt;
  }

  const surface_graph_node* surface_graph::find(const natural_t id) const {
    const auto found = std::ranges::find(nodes, id, &surface_graph_node::id);
    return found != nodes.end() ? &*found : nullptr;
  }

  surface_graph_node* surface_graph::find(const natural_t id) {
    const auto found = std::ranges::find(nodes, id, &surface_graph_node::id);
    return found != nodes.end() ? &*found : nullptr;
  }

  natural_t surface_graph::free_id() const {
    natural_t most = 0;
    for (const surface_graph_node& node : nodes) {
      most = std::max(most, node.id);
    }
    return most + 1;
  }

  surface_graph_node new_surface_graph_node(const size_t kind, const natural_t id, const glm::vec2& at) {
    const surface_node_kind& made_of = surface_node_kinds()[kind];
    surface_graph_node node = { .id = id, .kind = kind, .at = at, .size = made_of.first_size };
    if (made_of.is(kNodeValued)) {
      node.value = made_of.is(kNodeSized) ? glm::vec4{ 1.f, 1.f, 1.f, 1.f } : glm::vec4{ 0.f, 0.f, 0.f, 0.f };
    }
    if (made_of.is(kNodeCode)) {
      node.code = "a";
    }
    for (const surface_graph_pin& pin : made_of.inputs) {
      node.inputs.push_back({ .value = pin.unsaid });
    }
    return node;
  }

  surface_graph new_surface_graph(const std::string_view name) {
    surface_graph graph = { .name = std::string{ name } };
    graph.nodes.push_back(new_surface_graph_node(*find_surface_node_kind("surface"), 1, { 480.f, 0.f }));
    graph.nodes.push_back(new_surface_graph_node(*find_surface_node_kind("vertex"), 2, { 480.f, 360.f }));
    return graph;
  }

  uint8_t surface_graph_width(const surface_graph& graph, const natural_t node, const uint8_t output) {
    const surface_graph_node* found = graph.find(node);
    return found != nullptr ? output_width(graph, *found, output, 0) : 0;
  }

  uint8_t surface_graph_input_width(const surface_graph& graph, const natural_t node, const uint8_t input) {
    const surface_graph_node* found = graph.find(node);
    return found != nullptr ? input_width(graph, *found, input) : 0;
  }

  opt<std::string> surface_graph_name_problem(const std::string_view name) {
    const auto in_a_name = [](const char c) -> bool {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    };
    const bool is_a_name = !name.empty() && !(name.front() >= '0' && name.front() <= '9') && name.front() != '_' && std::ranges::all_of(name, in_a_name);
    if (!is_a_name) {
      return std::format("'{}' cannot be a name: a name is letters, digits and '_', and begins with a letter.", name);
    }
    if (name.starts_with("OE_") || name.starts_with("oe_") || name.starts_with("gl_") || name.starts_with("node_")) {
      return std::format("'{}' begins as the engine's own names do.", name);
    }
    if (std::ranges::contains(kTakenNames, name)) {
      return std::format("'{}' is a word of the shader's own.", name);
    }
    return std::nullopt;
  }

  ostd::vector<surface_graph_problem> surface_graph_problems(const surface_graph& graph) {
    PROFILE_SECTION("surface_graph_problems");
    ostd::vector<surface_graph_problem> wrong;
    const surface_graph_node* surface = end_of(graph, "surface");
    const surface_graph_node* vertex = end_of(graph, "vertex");
    if (surface == nullptr || vertex == nullptr) {
      wrong.push_back({ .text = "The graph has lost one of its two ends, Surface and Vertex." });
      return wrong;
    }
    if (has_a_ring(graph)) {
      wrong.push_back({ .text = "The links close a ring: a node reads what is made from it." });
      return wrong;
    }

    /// each node that is written, with the functions it is written in
    struct reached {
      natural_t id = 0;
      uint8_t stages = 0;
    };
    ostd::vector<reached> written;
    const auto note = [&](const surface_graph_node* end, const uint8_t stage) -> void {
      for (const natural_t id : written_for(graph, end)) {
        const auto found = std::ranges::find(written, id, &reached::id);
        if (found != written.end()) {
          found->stages |= stage;
        } else {
          written.push_back({ .id = id, .stages = stage });
        }
      }
    };
    note(surface, kSurfaceStage);
    note(vertex, kVertexStage);

    size_t pictures = 0;
    ostd::vector<std::string> names;
    for (const reached& one : written) {
      const surface_graph_node& node = *graph.find(one.id);
      const surface_node_kind& kind = kind_of(node);
      if ((one.stages & kVertexStage) != 0 && (kind.stages & kVertexStage) == 0 && !kind.is(kNodeFixed)) {
        wrong.push_back({ .node = node.id, .text = std::format("'{}' is on the way to Vertex, and a vertex has none.", kind.title), .of_a_link = true });
      }
      if ((one.stages & kSurfaceStage) != 0 && (kind.stages & kSurfaceStage) == 0 && !kind.is(kNodeFixed)) {
        wrong.push_back({ .node = node.id, .text = std::format("'{}' is on the way to Surface, and only a vertex has one.", kind.title), .of_a_link = true });
      }
      for (size_t i = 0; i < kind.inputs.size() && i < node.inputs.size(); ++i) {
        const surface_graph_input& input = node.inputs[i];
        if (input.from == 0) {
          continue;
        }
        const uint8_t from = source_width(graph, input);
        if (from == 0) {
          wrong.push_back({ .node = node.id, .text = std::format("'{}': what was joined to '{}' is gone.", kind.title, kind.inputs[i].name), .of_a_link = true });
          continue;
        }
        if (const uint8_t to = input_width(graph, node, i); !fits(from, to, kind.inputs[i].padded)) {
          wrong.push_back({ .node = node.id, .text = std::format("'{}': {} numbers do not go into '{}', which takes {}.", kind.title, from, kind.inputs[i].name, to), .of_a_link = true });
        }
      }
      if (kind.is(kNodePicture)) {
        ++pictures;
        if (node.name.empty()) {
          wrong.push_back({ .node = node.id, .text = "'Picture' has no name: a material gives it its texture by one." });
        }
      }
      if (kind.is(kNodeNamed) && !node.name.empty()) {
        if (const opt<std::string> why = surface_graph_name_problem(node.name); why.has_value()) {
          wrong.push_back({ .node = node.id, .text = *why });
        } else if (std::ranges::contains(names, node.name)) {
          wrong.push_back({ .node = node.id, .text = std::format("Two nodes are called '{}'.", node.name) });
        }
        names.push_back(node.name);
      }
      if (kind.is(kNodeCode)) {
        if (node.code.find_first_not_of(" \t") == std::string::npos) {
          wrong.push_back({ .node = node.id, .text = "'Code' has nothing written in it." });
        } else if (node.code.find_first_of("\r\n") != std::string::npos) {
          wrong.push_back({ .node = node.id, .text = "'Code' is one line." });
        }
      }
    }
    if (pictures > kMostSurfacePictures) {
      wrong.push_back({ .text = std::format("There are {} pictures, and a surface shader has at most {}.", pictures, kMostSurfacePictures) });
    }
    return wrong;
  }

  std::string surface_graph_link_refusal(const surface_graph& graph, const natural_t from, const uint8_t output, const natural_t to, const uint8_t input) {
    const surface_graph_node* source = graph.find(from);
    const surface_graph_node* taker = graph.find(to);
    if (source == nullptr || taker == nullptr || output >= kind_of(*source).outputs.size() || input >= taker->inputs.size()) {
      return "The graph has no such thing: it changed since it was drawn.";
    }
    if (from == to) {
      return "A node is not joined to itself.";
    }
    surface_graph joined = graph;
    joined.find(to)->inputs[input] = { .from = from, .output = output, .value = taker->inputs[input].value };
    if (has_a_ring(joined)) {
      return "That would close a ring: the node would read what is made from it.";
    }
    /// what the join would make wrong that is not wrong now. what a node it brings in
    ///  still lacks (a picture's name, a code's line) is mended after, and is not the link's
    const ostd::vector<surface_graph_problem> before = surface_graph_problems(graph);
    for (const surface_graph_problem& after : surface_graph_problems(joined)) {
      if (after.of_a_link && !std::ranges::contains(before, after.text, &surface_graph_problem::text)) {
        return after.text;
      }
    }
    return {};
  }

  bool written_from_a_surface_graph(const std::string_view surface_text) {
    return surface_text.starts_with(kWrittenMark);
  }

  std::string surface_graph_text(const surface_graph& graph, const std::string_view graph_file) {
    PROFILE_SECTION("surface_graph_text");
    const surface_graph_node* surface = end_of(graph, "surface");
    const surface_graph_node* vertex = end_of(graph, "vertex");
    std::string text = std::format("{} '{}' by the editor. a change made here is lost when the\n// graph is next saved\n", kWrittenMark, graph_file);

    ostd::vector<natural_t> written = written_for(graph, surface);
    for (const natural_t id : written_for(graph, vertex)) {
      if (!std::ranges::contains(written, id)) {
        written.push_back(id);
      }
    }
    std::ranges::sort(written);
    bool noise = false;
    for (const natural_t id : written) {
      const surface_graph_node& node = *graph.find(id);
      const surface_node_kind& kind = kind_of(node);
      noise |= kind.word == "noise";
      if (kind.is(kNodePicture)) {
        text += std::format("uniform sampler2D {};\n", node.name);
      } else if (kind.is(kNodeValued) && !node.name.empty()) {
        const uint8_t width = line_width(graph, node, 0);
        text += std::format("uniform {} {} = {};\n", kTypes[width], node.name, literal(node.value, width));
      }
    }
    text += "\n";
    if (noise) {
      text += kNoiseText;
    }
    if (vertex != nullptr && !written_for(graph, vertex).empty()) {
      text += std::format("void vertex(inout oe_vertex v) {{\n{}}}\n\n", function_body(graph, *vertex, kVertexStage));
    }
    /// always there, so that a graph with nothing joined yet is a shader that changes nothing
    text += std::format("void surface(in oe_point at, inout oe_surface s) {{\n{}}}\n", surface != nullptr ? function_body(graph, *surface, kSurfaceStage) : std::string{});
    return text;
  }

  surface_graph_parse_result surface_graph_from_asset(const asset_node& declared, const filepath& source) {
    PROFILE_SECTION("surface_graph_from_asset");
    if (declared.kind != kGraphKind) {
      return { .error = std::format("the asset '{}' of '{}' is not a surface graph", declared.name, source.string()) };
    }
    const ostd::vector<surface_node_kind>& kinds = surface_node_kinds();
    surface_graph made = { .name = declared.name.empty() ? source.stem().string() : declared.name };
    ostd::vector<std::string> wrong;

    /// a link names a node that may be written after it: joined once all are read
    struct asked_link {
      natural_t to = 0;
      size_t input = 0;
      std::string from;
      std::string output;
    };
    ostd::vector<asked_link> links;
    for (const asset_node& part : declared.parts) {
      if (part.kind != kNodeKind) {
        continue;
      }
      const opt<natural_t> id = id_of(part.name);
      const std::string word = text_of(part, "type");
      const opt<size_t> kind = find_surface_node_kind(word);
      if (!id.has_value() || made.find(*id) != nullptr) {
        wrong.push_back(std::format("a node is called '{}': a node's name is 'n' and a number of its own", part.name));
        continue;
      }
      if (!kind.has_value()) {
        wrong.push_back(std::format("the node '{}' is a '{}', which is no kind of node", part.name, word));
        continue;
      }
      const surface_node_kind& made_of = kinds[*kind];
      if (made_of.is(kNodeFixed) && std::ranges::contains(made.nodes, *kind, &surface_graph_node::kind)) {
        wrong.push_back(std::format("there are two '{}' nodes: a graph has one", word));
        continue;
      }
      const glm::vec4 at = numbers_of(part, "at", { 0.f, 0.f, 0.f, 0.f });
      surface_graph_node node = new_surface_graph_node(*kind, *id, { at.x, at.y });
      node.name = made_of.is(kNodeNamed) ? text_of(part, "called") : std::string{};
      node.code = made_of.is(kNodeCode) ? text_of(part, "code") : std::string{};
      node.value = made_of.is(kNodeValued) ? numbers_of(part, "value", node.value) : node.value;
      if (const asset_field* size = field_of(part, "size"); made_of.is(kNodeSized) && size != nullptr && size->value.kind == ASSET_VALUE_INTEGER) {
        node.size = static_cast<uint8_t>(std::clamp<int64_t>(size->value.integer, made_of.least_size, made_of.most_size));
      }
      for (const asset_node& input : part.parts) {
        if (input.kind != kInputKind) {
          continue;
        }
        const std::string of = text_of(input, "of");
        const auto pin = std::ranges::find(made_of.inputs, of, &surface_graph_pin::name);
        if (pin == made_of.inputs.end()) {
          wrong.push_back(std::format("the node '{}' is given '{}', which a '{}' does not take", part.name, of, word));
          continue;
        }
        const size_t index = static_cast<size_t>(pin - made_of.inputs.begin());
        node.inputs[index].value = numbers_of(input, "value", node.inputs[index].value);
        if (std::string from = text_of(input, "from"); !from.empty()) {
          links.push_back({ .to = *id, .input = index, .from = std::move(from), .output = text_of(input, "output") });
        }
      }
      made.nodes.push_back(std::move(node));
    }

    for (const asked_link& link : links) {
      const opt<natural_t> from = id_of(link.from);
      const surface_graph_node* source = from.has_value() ? made.find(*from) : nullptr;
      if (source == nullptr) {
        wrong.push_back(std::format("'n{}' is joined to '{}', which is no node of the graph", link.to, link.from));
        continue;
      }
      const ostd::vector<surface_graph_pin>& outputs = kind_of(*source).outputs;
      const auto output = std::ranges::find(outputs, link.output.empty() ? std::string_view{ "out" } : std::string_view{ link.output }, &surface_graph_pin::name);
      if (output == outputs.end()) {
        wrong.push_back(std::format("'n{}' is joined to '{}' of '{}', which has none", link.to, link.output, link.from));
        continue;
      }
      surface_graph_input& input = made.find(link.to)->inputs[link.input];
      input.from = *from;
      input.output = static_cast<uint8_t>(output - outputs.begin());
    }

    if (!wrong.empty()) {
      std::string error = std::format("the surface graph '{}' of '{}' is not read. {} wrong with it:", made.name, source.string(), wrong.size());
      for (const std::string& line : wrong) {
        error += std::format("\n  {}", line);
      }
      return { .error = std::move(error) };
    }
    /// a file that leaves an end out has it all the same: every graph has both
    for (const std::string_view end : { std::string_view{ "surface" }, std::string_view{ "vertex" } }) {
      if (end_of(made, end) == nullptr) {
        made.nodes.push_back(new_surface_graph_node(*find_surface_node_kind(end), made.free_id(), { 480.f, end == "surface" ? 0.f : 360.f }));
      }
    }
    return { .graph = std::move(made) };
  }

  surface_graph_parse_result read_surface_graph_file(const filepath& path) {
    PROFILE_SECTION("read_surface_graph_file");
    const opt<ostd::vector<asset_node>> assets = read_declared_assets(path);
    if (!assets.has_value()) {
      return { .error = std::format("failed to read surface graph '{}' as a file of declarations; the errors are in the log", path.string()) };
    }
    const auto declared = std::ranges::find(*assets, std::string{ kGraphKind }, &asset_node::kind);
    if (declared == assets->end()) {
      return { .error = std::format("'{}' declares no surface graph", path.string()) };
    }
    return surface_graph_from_asset(*declared, path);
  }

  std::string surface_graph_declaration_text(const surface_graph& graph) {
    std::string text = "# a surface graph. the editor's Surface Graph window writes it, and from it the .surface\n# file of the same name beside it, which is the file a material names\n";
    text += std::format("surface-graph {} {{\n", graph.name);
    for (const surface_graph_node& node : graph.nodes) {
      const surface_node_kind& kind = kind_of(node);
      text += std::format("  surface-node n{} {{\n    type = {}\n    at = {}\n", node.id, in_quotes(kind.word), list_text({ node.at.x, node.at.y, 0.f, 0.f }, 2));
      if (kind.is(kNodeNamed) && !node.name.empty()) {
        text += std::format("    called = {}\n", in_quotes(node.name));
      }
      if (kind.is(kNodeCode)) {
        text += std::format("    code = {}\n", in_quotes(node.code));
      }
      if (kind.is(kNodeValued)) {
        text += std::format("    value = {}\n", list_text(node.value, 4));
      }
      if (kind.is(kNodeSized)) {
        text += std::format("    size = {}\n", node.size);
      }
      for (size_t i = 0; i < kind.inputs.size() && i < node.inputs.size(); ++i) {
        const surface_graph_input& input = node.inputs[i];
        const surface_graph_node* source = input.from != 0 ? graph.find(input.from) : nullptr;
        if (source != nullptr && input.output < kind_of(*source).outputs.size()) {
          text += std::format("    surface-input {{ of = {}  from = \"n{}\"  output = {} }}\n", in_quotes(kind.inputs[i].name), source->id, in_quotes(kind_of(*source).outputs[input.output].name));
        } else if (input.value != kind.inputs[i].unsaid) {
          text += std::format("    surface-input {{ of = {}  value = {} }}\n", in_quotes(kind.inputs[i].name), list_text(input.value, 4));
        }
      }
      text += "  }\n";
    }
    return text + "}\n";
  }

  std::string write_surface_graph_file(const filepath& path, const surface_graph& graph) {
    if (const opt<std::string> why = animation_graph_name_problem(graph.name); why.has_value()) {
      return *why;
    }
    std::ofstream file{ path, std::ios::binary | std::ios::trunc };
    if (!file.is_open()) {
      return std::format("'{}' could not be opened to be written.", path.generic_string());
    }
    file << surface_graph_declaration_text(graph);
    file.close();
    return file.fail() ? std::format("'{}' could not be written.", path.generic_string()) : std::string{};
  }

}  // namespace other
