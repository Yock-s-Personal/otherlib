/**
 * \file services/editor_scripts.hpp
 * a project's own editor code: every C# file under the folder 'editor' at the project's
 * root. the editor builds them into one assembly and loads it; a game never has it. the
 * C# project they are built from is written here, under the project's obj/, which no
 * build compiles from, no package takes and the asset database does not list
 **/
#ifndef OTHER_EDITOR_SERVICES_EDITOR_SCRIPTS_HPP
#define OTHER_EDITOR_SERVICES_EDITOR_SCRIPTS_HPP

#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"
#include "core/job.hpp"
#include "core/ref.hpp"
#include "data-structures/std_container.hpp"

#include "dotnet/dotnet_assembly.hpp"

namespace other {

  class job_system;

  /// the engine's assemblies that editor code is written against, and how it is built
  struct editor_scripts_engine {
    filepath other_cs;
    filepath bindings;
    filepath editor_api;
    /// the .NET configuration: Debug or Release
    std::string configuration = "Debug";
    /// what a project's path is from when it is not a whole one: the folder the editor
    ///  was started in. kept, because a system dialog moves the process's own while it is shown
    filepath working_folder;
  };

  /// what is asked of the open project, each frame
  struct editor_scripts_project {
    /// the folder its file is in. empty with no project open
    filepath folder;
    /// its own C# project. empty when it has none
    filepath game_project;
    /// the assembly that project built, while it is loaded: empty when there is none, and
    ///  while it is being built again
    filepath game_assembly;
  };

  class editor_scripts {
   public:
    enum class status : uint8_t {
      /// no project, or no scripts in its folder
      NONE,
      /// the project's own assembly is not loaded, which these are written against
      WAITING,
      BUILDING,
      LOADED,
      FAILED,
    };

    static constexpr std::string_view kFolder = "editor";

    /// every .cs under the project's editor folder, at any depth, in the order of their names
    static ostd::vector<filepath> sources_in(const filepath& project_folder);
    /// another text when a source is added, removed or written, or the game's assembly is
    static std::string stamp_of(std::span<const filepath> sources, const filepath& game_assembly);
    /// "<Name>.Editor", where Name is the game's C# project's, and "Project" with none
    static std::string assembly_name(const filepath& game_project);
    static filepath project_file(const filepath& project_folder, const std::string_view assembly_name);
    static filepath built_assembly(const filepath& project_folder, const std::string_view assembly_name, const std::string_view configuration);
    static std::string project_text(const std::string_view assembly_name, const editor_scripts_engine& engine, const filepath& game_assembly);
    /// whether a game's C# project compiles nothing of the editor folder: it removes the
    ///  folder from what it compiles, or lists what it compiles itself
    static bool leaves_the_folder_out(const std::string_view game_project_text);

    void set_engine(editor_scripts_engine engine) { built_against = std::move(engine); }
    /// once a frame, on the main thread
    void tick(job_system& jobs, const editor_scripts_project& open, double seconds);
    /// lets go of what is loaded: the editor is closing
    void close();

    status current() const { return now; }
    /// why nothing is loaded, one line a problem. empty unless FAILED
    const ostd::vector<std::string>& problems() const { return said; }

   private:
    editor_scripts_engine built_against;
    editor_scripts_project followed;
    status now = status::NONE;
    ostd::vector<std::string> said;

    ref<assembly> loaded = nullptr;
    ref<job> build = nullptr;
    /// the folder the running build is for: a build that ends for another is thrown away
    filepath building_for;
    filepath building_project;
    filepath building_assembly;
    /// what the last build was started for. empty for none
    std::string built_stamp;
    double since_look = 0.0;
    bool look_now = true;

    void follow(const editor_scripts_project& asked);
    void look(job_system& jobs);
    void finish_build();
    void unload();
    void fail(ostd::vector<std::string> why);
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_EDITOR_SCRIPTS_HPP
