/**
 * \file scripting/script_pipelines.cpp
 **/
#include "scripting/script_pipelines.hpp"

#include <algorithm>

#include "renderer/render_pipeline.hpp"
#include "renderer/renderer.hpp"

#include "driver/driver.hpp"
#include "scripting/other_abi.hpp"

namespace other {
  namespace detail {
    namespace {

      std::span<render_pipeline* const> pipelines_for_bindings = {};

    }  // namespace

    void set_pipelines_for_bindings(const std::span<render_pipeline* const> pipelines) {
      pipelines_for_bindings = pipelines;
    }

  }  // namespace detail

  namespace script_pipelines {
    namespace {

      ostd::vector<render_pipeline*> all() {
        ostd::vector<render_pipeline*> found;
        if (!detail::pipelines_for_bindings.empty()) {
          found.assign(detail::pipelines_for_bindings.begin(), detail::pipelines_for_bindings.end());
        } else if (driver* host = abi::oe_get_registry().get_driver(); host != nullptr) {
          const renderer& drawn_by = host->get_renderer();
          for (const std::string& name : drawn_by.get_pipeline_names()) {
            found.push_back(drawn_by.get_pipeline(name));
          }
        }
        std::ranges::sort(found, {}, [](const render_pipeline* pipeline) -> const std::string& { return pipeline->get_name(); });
        return found;
      }

      render_pipeline* named(const std::string_view pipeline) {
        for (render_pipeline* held : all()) {
          if (held->get_name() == pipeline) {
            return held;
          }
        }
        return nullptr;
      }

    }  // namespace

    ostd::vector<std::string> names() {
      ostd::vector<std::string> found;
      for (const render_pipeline* held : all()) {
        found.push_back(held->get_name());
      }
      return found;
    }

    ostd::vector<std::string> passes(const std::string_view pipeline) {
      const render_pipeline* held = named(pipeline);
      return held != nullptr ? held->get_pass_names() : ostd::vector<std::string>{};
    }

    bool set_value(const std::string_view pipeline, const std::string_view pass, const std::string_view name, const value& val) {
      render_pipeline* held = named(pipeline);
      return held != nullptr && held->set_pass_value(pass, name, val);
    }

    opt<value> value_of(const std::string_view pipeline, const std::string_view pass, const std::string_view name) {
      const render_pipeline* held = named(pipeline);
      return held != nullptr ? held->pass_value(pass, name) : std::nullopt;
    }

    bool clear_value(const std::string_view pipeline, const std::string_view pass, const std::string_view name) {
      render_pipeline* held = named(pipeline);
      return held != nullptr && held->clear_pass_value(pass, name);
    }

    void clear_values() {
      for (render_pipeline* held : all()) {
        held->clear_pass_values();
      }
    }

  }  // namespace script_pipelines
}  // namespace other
