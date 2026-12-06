cmake_minimum_required(VERSION 4.0.2)

include(cmake/add_other_driver.cmake)
include(cmake/configure_version_header.cmake)

## the release version single source of truth; VERSIONING.md has the bump rules
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" OTHER_ENVIRONMENT_VERSION)
string(STRIP "${OTHER_ENVIRONMENT_VERSION}" OTHER_ENVIRONMENT_VERSION)
project(other VERSION ${OTHER_ENVIRONMENT_VERSION} LANGUAGES CXX CSharp)
set(CMAKE_CONFIGURATION_TYPES "Debug;Release;Profile;ProfileD" CACHE STRING "Build types" FORCE)

if (NOT CMAKE_SHARED_LINKER_FLAGS_PROFILE)
  set(CMAKE_SHARED_LINKER_FLAGS_PROFILE "${CMAKE_SHARED_LINKER_FLAGS_RELEASE}" CACHE STRING "Flags used by the linker during all build types." FORCE)
endif()
if (NOT CMAKE_SHARED_LINKER_FLAGS_PROFILED)
  set(CMAKE_SHARED_LINKER_FLAGS_PROFILED "${CMAKE_SHARED_LINKER_FLAGS_DEBUG}" CACHE STRING "Flags used by the linker during all build types." FORCE)
endif()

if (NOT CMAKE_EXE_LINKER_FLAGS_PROFILE)
  set(CMAKE_EXE_LINKER_FLAGS_PROFILE "${CMAKE_EXE_LINKER_FLAGS_RELEASE}" CACHE STRING "Flags used by the linker during all build types." FORCE)
endif()
if (NOT CMAKE_EXE_LINKER_FLAGS_PROFILED)
  set(CMAKE_EXE_LINKER_FLAGS_PROFILED "${CMAKE_EXE_LINKER_FLAGS_DEBUG}" CACHE STRING "Flags used by the linker during all build types." FORCE)
endif()

if (NOT CMAKE_CXX_FLAGS_PROFILE)
  set(CMAKE_CXX_FLAGS_PROFILE "${CMAKE_CXX_FLAGS_RELEASE}" CACHE STRING "C++ flags for Profile builds." FORCE)
endif()
if (NOT CMAKE_CXX_FLAGS_PROFILED)
  set(CMAKE_CXX_FLAGS_PROFILED "${CMAKE_CXX_FLAGS_DEBUG}" CACHE STRING "C++ flags for ProfileD builds." FORCE)
endif()
if (NOT CMAKE_CSharp_FLAGS_PROFILE)
  set(CMAKE_CSharp_FLAGS_PROFILE "${CMAKE_CSharp_FLAGS_RELEASE}" CACHE STRING "C# flags for Profile builds." FORCE)
endif()
if (NOT CMAKE_CSharp_FLAGS_PROFILED)
  set(CMAKE_CSharp_FLAGS_PROFILED "${CMAKE_CSharp_FLAGS_DEBUG}" CACHE STRING "C# flags for ProfileD builds." FORCE)
endif()

if (NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

## default SDK location; overridable with -DCMAKE_INSTALL_PREFIX=<path>
if (CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX "C:\\OtherEnvironment" CACHE PATH "Installation directory" FORCE)
endif()
include(GNUInstallDirs)
include(cmake/other_install.cmake)
set(OTHER_INSTALL_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}/other")
set(OTHER_INSTALL_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
set(OTHER_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
## every place is inside the prefix, never a whole path: a whole path is written where it
##  says while a package is made, and is left out of the package
set(OTHER_INSTALL_CMAKEDIR "cmake")
set(OTHER_INSTALL_ASSEMBLIES "dotnet-assemblies")
set(OTHER_INSTALL_RESOURCES "resources")
set(OTHER_INSTALL_LUA "lua")
set(OTHER_INSTALL_PROJECT "project")
set(OTHER_INSTALL_PROJECT_TEMPLATES "project/templates")

message(STATUS "[INSTALL PATHS]\n  Includedir: ${OTHER_INSTALL_INCLUDEDIR}\n  Libdir: ${OTHER_INSTALL_LIBDIR}\n  Bindir: ${OTHER_INSTALL_BINDIR}\n  CMakeDir: ${OTHER_INSTALL_CMAKEDIR}\n  Assemblies: ${OTHER_INSTALL_ASSEMBLIES}\n  Project: ${OTHER_INSTALL_PROJECT}")

### projects to build
option(BUILD_OTHER_TESTS "Build the other tests" OFF)
option(BUILD_SCRATCH_PROGRAMS "Build scratch-work/development brainstorming programs" OFF)
## every build tree produces both cli front ends (oecli dev tools, oecli_user
##  project-only); selects which one ships as the SDK's oecli.exe
option(OTHER_INSTALL_DEV_CLI "Ship the developer oecli (run/build/test/install/package) with the SDK instead of the user cli" OFF)
if (OTHER_INSTALL_DEV_CLI)
  message(STATUS "SDK cli flavor: developer (source-tree workflow tools included)")
else()
  message(STATUS "SDK cli flavor: user (project workflow only)")
endif()
if (DISALLOW_OTHER_PLUGINS)
  message(STATUS "Disallowing other plugins")
  add_compile_definitions("OTHER_DISALLOW_OTHER_PLUGINS")
else()
  message(STATUS "Allowing other plugins")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
## nothing here is a C++ module; without this cmake scans every source for module
##  dependencies before compiling it (its default from C++20 up)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(BUILD_CONFIG_MACRO "$<$<CONFIG:Debug>:OTHER_ENVIRONMENT_DEBUG>$<$<CONFIG:Release>:OTHER_ENVIRONMENT_RELEASE>$<$<CONFIG:Profile>:OTHER_ENVIRONMENT_PROFILE>$<$<CONFIG:ProfileD>:OTHER_ENVIRONMENT_PROFILED>")
set(DLL_CONFIG "$<IF:$<OR:$<CONFIG:Debug>,$<CONFIG:ProfileD>>,debug,release>")
set(ASSEMBLY_CONFIG "$<IF:$<OR:$<CONFIG:Debug>,$<CONFIG:ProfileD>>,Debug,Release>")

## how tracy's own code is compiled in the two profiling configurations, for the two
##  targets that include its headers: other_core, which holds the client, and
##  other_renderer, for the gpu's zones. they have to agree, since these change what the
##  headers declare.
##  - on demand: nothing is recorded until a viewer is connected
##  - delayed init with a manual lifetime: the client is started by the program that asks
##    (profiling::initialize_host_backend) and not when the image loads. a program that
##    only starts another, as `oecli run` starts the editor, would otherwise hold tracy's
##    port, and the viewer would find it in the editor's place with nothing to show
set(OTHER_TRACY_CALLSTACK_DEPTH "0" CACHE STRING "How many frames of the stack every profiling zone records for tracy; 0 for none. Recording them costs several times a zone's own time")
set(OTHER_PROFILING_CONFIG "$<OR:$<CONFIG:Profile>,$<CONFIG:ProfileD>>")
set(OTHER_TRACY_DEFINITIONS
  "$<${OTHER_PROFILING_CONFIG}:TRACY_ENABLE>"
  "$<${OTHER_PROFILING_CONFIG}:TRACY_ON_DEMAND>"
  "$<${OTHER_PROFILING_CONFIG}:TRACY_DELAYED_INIT>"
  "$<${OTHER_PROFILING_CONFIG}:TRACY_MANUAL_LIFETIME>"
)
if (OTHER_TRACY_CALLSTACK_DEPTH GREATER 0)
  list(APPEND OTHER_TRACY_DEFINITIONS "$<${OTHER_PROFILING_CONFIG}:TRACY_CALLSTACK=${OTHER_TRACY_CALLSTACK_DEPTH}>")
endif()

message(STATUS "Build configuration: ${BUILD_CONFIG_MACRO}")
if (NOT CMAKE_BUILD_TYPE)
  message(FATAL_ERROR "CMAKE_BUILD_TYPE is not set. Please specify a build type (Debug, Release).")
endif()

set(BUILD_PLATFORM "")
if (CMAKE_SYSTEM_NAME STREQUAL "Windows")
  set(BUILD_PLATFORM "WINDOWS")
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(BUILD_PLATFORM "LINUX")
else()
  message(FATAL_ERROR "Unsupported platform: ${CMAKE_SYSTEM_NAME}. Please use Windows, Linux")
endif()

set(COMPILE_OPTIONS "")
if(BUILD_PLATFORM STREQUAL "WINDOWS")
  add_compile_definitions("OTHER_ENVIRONMENT_WINDOWS" ${BUILD_CONFIG_MACRO} "HAS_SEH_EXCEPTIONS" "NOMINMAX")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /utf-8 /bigobj")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_WIN32_WINNT=0x0A00") # Windows 10+
  # set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_USE_MATH_DEFINES")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DWIN32_LEAN_AND_MEAN")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_SILENCE_ALL_CXX17_DEPRECATION_WARNINGS")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /MP")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zc:preprocessor")
  ## the debug family inlines what is marked inline (glm, the std and entt accessors) and optimises
  ##  nothing else; the debugger does not step into those
  add_compile_options("$<$<OR:$<CONFIG:Debug>,$<CONFIG:ProfileD>>:/Ob1>")
  add_compile_definitions("_CRT_SECURE_NO_WARNINGS")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<OR:$<CONFIG:Debug>,$<CONFIG:ProfileD>>:Debug>DLL")
else()
  message(FATAL_ERROR "Unix builds are not supported yet. Please use Windows development.")
endif()

add_subdirectory(extern)


set(OTHER_LIB_FAMILY "$<IF:$<OR:$<CONFIG:Debug>,$<CONFIG:ProfileD>>,debug,release>")
set(OTHER_LIBRARIES_PATH
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/sdl/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/glad/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/jolt/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/box3d/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/tinyxml2/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/xxHash/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/freetype/lib/${OTHER_LIB_FAMILY}"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/msdf-atlas-gen/lib/${OTHER_LIB_FAMILY}"
)

set(ASSIMP_NAME "assimp-vc143-mt")
set(OTHER_LIBRARIES_PATH ${OTHER_LIBRARIES_PATH}
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/assimp/lib"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/steam/redistributable_bin/win64"
)
  

set(OTHER_ROOT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
set(OTHER_EXTERN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/extern)
set(OTHER_EXTERN_INSTALL_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}/other/extern")
set(OTHER_EXTERN_INCLUDE_DIRS
  ${OTHER_EXTERN_DIR}/magic_enum
  ${OTHER_EXTERN_DIR}/args
  ${OTHER_EXTERN_DIR}/tomlplusplus
  ${OTHER_EXTERN_DIR}/spdlog
  ${OTHER_EXTERN_DIR}/glm
  ${OTHER_EXTERN_DIR}/refl
  ${OTHER_EXTERN_DIR}/asio
  ${OTHER_EXTERN_DIR}/spdlog
  ${OTHER_EXTERN_DIR}/sdl
  ${OTHER_EXTERN_DIR}/imgui
  ${OTHER_EXTERN_DIR}/glad/include
  ${OTHER_EXTERN_DIR}/assimp
  ${OTHER_EXTERN_DIR}/stb
  ${OTHER_EXTERN_DIR}/miniaudio
  ${OTHER_EXTERN_DIR}/dotnet
  ${OTHER_EXTERN_DIR}/entt
  ${OTHER_EXTERN_DIR}/json
  ${OTHER_EXTERN_DIR}/sol2
  ${OTHER_EXTERN_DIR}/sol2/lua
  ${OTHER_EXTERN_DIR}/sol2/sol
  ${OTHER_EXTERN_DIR}/jolt
  ${OTHER_EXTERN_DIR}/box3d/include
  ${OTHER_EXTERN_DIR}/tinyxml2
  ${OTHER_EXTERN_DIR}/xxHash/include
  ${IMGUI_INCLUDE_DIRS}
)
set(OTHER_EXTERN_INSTALL_INCLUDE_DIRS
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/magic_enum
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/args
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/tomlplusplus
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/spdlog
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/glm
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/refl
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/asio
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/spdlog
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/sdl
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/imgui
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/glad/include
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/assimp
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/stb
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/miniaudio
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/dotnet
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/entt
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/json
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/sol2
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/sol2/lua
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/sol2/sol
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/tinyxml2
  ${OTHER_EXTERN_INSTALL_INCLUDEDIR}/xxHash/include
  ${OTHER_EXTERN_INCLUDE_DIRS}
)

set(DOTNET_INCLUDE_DIRECTORY
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/dotnet"
  "${CMAKE_CURRENT_SOURCE_DIR}/extern/json"
)
set(DOTNET_LIBRARIES_PATH "${CMAKE_CURRENT_SOURCE_DIR}/extern/dotnet/lib")
set(DOTNET_LIBRARIES nethost)

find_package(Threads REQUIRED)

add_compile_definitions(OTHER_PROJECT_FILE_TOML_FORMAT)
## toml++ debug asserts abort on hostile text; force its NDEBUG semantics
add_compile_definitions("TOML_ASSERT=static_cast<void>")

add_subdirectory(other-core)
add_subdirectory(other-network)
add_subdirectory(other-steam)
add_subdirectory(other-renderer)
add_subdirectory(other-ui)
add_subdirectory(other-scripting)
add_subdirectory(other-csharp-interop)
add_subdirectory(other-physics)
add_subdirectory(other-audio)
add_subdirectory(other-scene)
add_subdirectory(other-csharp)
add_subdirectory(other-cli)
add_subdirectory(otherlib)

add_subdirectory(other-editor)
add_subdirectory(other-runtime)
add_subdirectory(other-server)

add_subdirectory(script-testing)
if (BUILD_OTHER_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/scratch)
  add_subdirectory(scratch)
endif()
if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/test-project)
  add_subdirectory(test-project)
endif()
if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/spacesim)
  add_subdirectory(spacesim)
endif()

include(CMakePackageConfigHelpers)
other_install_external_headers("magic_enum" "${OTHER_EXTERN_DIR}/magic_enum")
other_install_external_headers("args" "${OTHER_EXTERN_DIR}/args")
other_install_external_headers("tomlplusplus" "${OTHER_EXTERN_DIR}/tomlplusplus")
other_install_external_headers("spdlog" "${OTHER_EXTERN_DIR}/spdlog")
other_install_external_headers("glm" "${OTHER_EXTERN_DIR}/glm")
other_install_external_headers("refl" "${OTHER_EXTERN_DIR}/refl")
other_install_external_headers("asio" "${OTHER_EXTERN_DIR}/asio")
other_install_external_headers("glad" "${OTHER_EXTERN_DIR}/glad/include")
other_install_external_headers("assimp" "${OTHER_EXTERN_DIR}/assimp")
other_install_external_headers("stb" "${OTHER_EXTERN_DIR}/stb")
other_install_external_headers("miniaudio" "${OTHER_EXTERN_DIR}/miniaudio")
other_install_external_headers("dotnet" "${OTHER_EXTERN_DIR}/dotnet")
other_install_external_headers("entt" "${OTHER_EXTERN_DIR}/entt")
other_install_external_headers("sdl" "${OTHER_EXTERN_DIR}/sdl")
other_install_external_headers("imgui" "${IMGUI_INCLUDE_DIRS}")
other_install_external_headers("json" "${OTHER_EXTERN_DIR}/json")
other_install_external_headers("sol2" "${OTHER_EXTERN_DIR}/sol2")
other_install_external_headers("jolt" "${OTHER_EXTERN_DIR}/jolt/Jolt")
other_install_external_headers("tinyxml2" "${OTHER_EXTERN_DIR}/tinyxml2")
other_install_external_headers("xxHash" "${OTHER_EXTERN_DIR}/xxHash/include")

# ## Install external libraries
other_install_external_library("sdl3" "${OTHER_EXTERN_DIR}/sdl/lib")
other_install_external_library("assimp" "${OTHER_EXTERN_DIR}/assimp/lib")
other_install_external_library("glad" "${OTHER_EXTERN_DIR}/glad/lib")
other_install_external_library("jolt" "${OTHER_EXTERN_DIR}/jolt/lib")
## linked into other_physics beside Jolt: a driver built against the SDK needs it to link
other_install_external_library("box3d" "${OTHER_EXTERN_DIR}/box3d/lib")
other_install_external_library("sol2" "${OTHER_EXTERN_DIR}/sol2/lib")
other_install_external_library("tinyxml2" "${OTHER_EXTERN_DIR}/tinyxml2/lib")
other_install_external_library("xxHash" "${OTHER_EXTERN_DIR}/xxHash/lib")
## the two the renderer's text is made with. their headers stay here: only the renderer's
##  own sources include them
other_install_external_library("freetype" "${OTHER_EXTERN_DIR}/freetype/lib")
other_install_external_library("msdf-atlas-gen" "${OTHER_EXTERN_DIR}/msdf-atlas-gen/lib")
  
install(
  FILES
    "${OTHER_EXTERN_DIR}/sdl/lib/${DLL_CONFIG}/SDL3.dll"
    "${OTHER_EXTERN_DIR}/assimp/lib/assimp-vc143-mt.dll"
    "${OTHER_EXTERN_DIR}/sol2/lib/lua-5.4.4.dll"
    "${OTHER_EXTERN_DIR}/jolt/bin/${DLL_CONFIG}/Jolt.dll"
    "${OTHER_EXTERN_DIR}/xxHash/bin/${DLL_CONFIG}/xxhash.dll"
    "${OTHER_EXTERN_DIR}/steam/redistributable_bin/win64/steam_api64.dll"
  DESTINATION "${OTHER_INSTALL_BINDIR}/${DLL_CONFIG}"
  OPTIONAL
)

## oecli is in bin itself, not in a family's folder, and bin is what is put on PATH: the
##  libraries it will not start without go beside it
install(
  FILES
    "${OTHER_EXTERN_DIR}/sdl/lib/${DLL_CONFIG}/SDL3.dll"
    "${OTHER_EXTERN_DIR}/assimp/lib/assimp-vc143-mt.dll"
    "${OTHER_EXTERN_DIR}/sol2/lib/lua-5.4.4.dll"
  DESTINATION "${OTHER_INSTALL_BINDIR}"
)

install(
  FILES "${CMAKE_CURRENT_SOURCE_DIR}/other-csharp-interop/resources/OtherCsBindings.runtimeconfig.json"
  DESTINATION "${OTHER_INSTALL_ASSEMBLIES}"
)

install(
  DIRECTORY "${CMAKE_BINARY_DIR}/other-csharp/${ASSEMBLY_CONFIG}/"
  DESTINATION "${OTHER_INSTALL_ASSEMBLIES}"
)

install(
  DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/templates/"
  DESTINATION "${OTHER_INSTALL_PROJECT_TEMPLATES}"
)

### install resources (shaders, pipelines, fonts, ui layouts, ...)
## everything under resources/ ships except models (dev-only content) and the boot file
##  that opens this repo's test project in the editor
set(OTHERLIB_RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/resources")
install(
  DIRECTORY "${OTHERLIB_RESOURCES}/"
  DESTINATION "${OTHER_INSTALL_RESOURCES}"
  PATTERN "models" EXCLUDE
  PATTERN "editor-boot.ocmd" EXCLUDE
  PATTERN "editor-config.toml" EXCLUDE
  PATTERN "editor-config.install.toml" EXCLUDE
)
install(
  FILES "${OTHERLIB_RESOURCES}/editor-config.install.toml"
  DESTINATION "${OTHER_INSTALL_RESOURCES}"
  RENAME "editor-config.toml"
)

## the engine's lua runtime (bridge, console, interfaces); the dotnet/lua hosts default
##  scripting.other-lua-directory to <prefix>/lua
install(
  DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/other-lua-interop/"
  DESTINATION "${OTHER_INSTALL_LUA}"
  FILES_MATCHING
  PATTERN "*.lua"
)

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/otherlib-config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/otherlib-config.cmake"
  INSTALL_DESTINATION "${OTHER_INSTALL_CMAKEDIR}"
  PATH_VARS OTHER_INSTALL_INCLUDEDIR OTHER_INSTALL_LIBDIR OTHER_INSTALL_BINDIR
)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/otherlib-config-version.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)

install(
  FILES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/other_driver.cmake"
  DESTINATION "${OTHER_INSTALL_CMAKEDIR}"
)

install(
  FILES
    "${CMAKE_CURRENT_BINARY_DIR}/otherlib-config.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/otherlib-config-version.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/add_other_driver.cmake"
  DESTINATION "${OTHER_INSTALL_CMAKEDIR}"
)

export(
  EXPORT otherlib-targets
  FILE "${CMAKE_CURRENT_BINARY_DIR}/otherlib-targets.cmake"
  NAMESPACE otherlib::
)

install(
  EXPORT otherlib-targets
  FILE otherlib-targets.cmake
  NAMESPACE otherlib::
  DESTINATION "${OTHER_INSTALL_CMAKEDIR}"
)

include(cmake/other_packaging.cmake)