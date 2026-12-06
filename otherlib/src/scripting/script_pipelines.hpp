/**
 * \file scripting/script_pipelines.hpp
 *
 * the rendering pipelines as a script asks them: their names, their passes, and a value a
 * pass's shader is given, set over what the pipeline's file sets until the play stops
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_PIPELINES_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_PIPELINES_HPP

#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "core/value.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  class render_pipeline;

  namespace detail {

    /// the pipelines are the driver's renderer's. where no driver draws, which is the test
    ///  suite, some can be put in their place; an empty span gives the driver's back
    void set_pipelines_for_bindings(std::span<render_pipeline* const> pipelines);

  }  // namespace detail

  namespace script_pipelines {

    /// in the order of their names. none where nothing draws
    ostd::vector<std::string> names();
    /// in the order the pipeline's file has them. none for a pipeline there is not
    ostd::vector<std::string> passes(const std::string_view pipeline);

    /// a whole number, a number, or two, three or four numbers (INT32, FLOAT, VEC2, VEC3,
    ///  VEC4). false for a pipeline or a pass there is not, and for a value of another kind
    ///  than the pipeline's file sets under the name
    bool set_value(const std::string_view pipeline, const std::string_view pass, const std::string_view name, const value& val);
    /// what a script set, else what the pipeline's file sets
    opt<value> value_of(const std::string_view pipeline, const std::string_view pass, const std::string_view name);
    /// the pass is given what its file sets again. false where a script had set nothing
    bool clear_value(const std::string_view pipeline, const std::string_view pass, const std::string_view name);
    /// of every pipeline: what a play set is not the next one's
    void clear_values();

  }  // namespace script_pipelines
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_PIPELINES_HPP
