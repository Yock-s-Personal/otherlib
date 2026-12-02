## the bare FreeType and msdf-atlas-gen that the engine's text is made with. run by
##  tools/build_font_libraries.py, which says where the two source trees are and writes
##  freetype_options.h into the build folder
cmake_minimum_required(VERSION 3.20)

## a machine with vcpkg wired into Visual Studio links whatever vcpkg has installed, and
##  hands a library here its own FreeType for anything left out, without a word
set(CMAKE_VS_GLOBALS "VcpkgEnabled=false")

project(other_font_libraries C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
## no debug records: a library built with them names a .pdb that is not beside it
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "")
add_compile_definitions(_CRT_SECURE_NO_WARNINGS)

## FreeType: what reads the outlines and the spacing of TrueType and OpenType fonts, and
##  sets the axes of a variable one
add_library(freetype STATIC
  ${FREETYPE_DIR}/src/base/ftbase.c
  ${FREETYPE_DIR}/src/base/ftinit.c
  ${FREETYPE_DIR}/src/base/ftmm.c
  ${FREETYPE_DIR}/builds/windows/ftsystem.c
  ${FREETYPE_DIR}/src/truetype/truetype.c
  ${FREETYPE_DIR}/src/cff/cff.c
  ${FREETYPE_DIR}/src/sfnt/sfnt.c
  ${FREETYPE_DIR}/src/psnames/psnames.c
  ${FREETYPE_DIR}/src/psaux/psaux.c
)
target_include_directories(freetype PUBLIC ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${FREETYPE_DIR}/include)
target_compile_definitions(freetype
  PUBLIC "FT_CONFIG_MODULES_H=<freetype_modules.h>" "FT_CONFIG_OPTIONS_H=<freetype_options.h>"
  PRIVATE FT2_BUILD_LIBRARY
)

## msdfgen and msdf-atlas-gen: what turns a font into an atlas in memory
add_library(msdf-atlas-gen STATIC
  ${MSDF_DIR}/msdfgen/core/Contour.cpp
  ${MSDF_DIR}/msdfgen/core/DistanceMapping.cpp
  ${MSDF_DIR}/msdfgen/core/EdgeHolder.cpp
  ${MSDF_DIR}/msdfgen/core/MSDFErrorCorrection.cpp
  ${MSDF_DIR}/msdfgen/core/Projection.cpp
  ${MSDF_DIR}/msdfgen/core/Scanline.cpp
  ${MSDF_DIR}/msdfgen/core/Shape.cpp
  ${MSDF_DIR}/msdfgen/core/contour-combiners.cpp
  ${MSDF_DIR}/msdfgen/core/convergent-curve-ordering.cpp
  ${MSDF_DIR}/msdfgen/core/edge-coloring.cpp
  ${MSDF_DIR}/msdfgen/core/edge-segments.cpp
  ${MSDF_DIR}/msdfgen/core/edge-selectors.cpp
  ${MSDF_DIR}/msdfgen/core/equation-solver.cpp
  ${MSDF_DIR}/msdfgen/core/msdf-error-correction.cpp
  ${MSDF_DIR}/msdfgen/core/msdfgen.cpp
  ${MSDF_DIR}/msdfgen/core/rasterization.cpp
  ${MSDF_DIR}/msdfgen/ext/import-font.cpp
  ${MSDF_DIR}/msdf-atlas-gen/Charset.cpp
  ${MSDF_DIR}/msdf-atlas-gen/FontGeometry.cpp
  ${MSDF_DIR}/msdf-atlas-gen/GlyphGeometry.cpp
  ${MSDF_DIR}/msdf-atlas-gen/Padding.cpp
  ${MSDF_DIR}/msdf-atlas-gen/RectanglePacker.cpp
  ${MSDF_DIR}/msdf-atlas-gen/TightAtlasPacker.cpp
  ${MSDF_DIR}/msdf-atlas-gen/Workload.cpp
  ${MSDF_DIR}/msdf-atlas-gen/bitmap-blit.cpp
  ${MSDF_DIR}/msdf-atlas-gen/glyph-generators.cpp
  ${MSDF_DIR}/msdf-atlas-gen/size-selectors.cpp
)
## config holds msdfgen/msdfgen-config.h, which msdfgen's own build would have written
target_include_directories(msdf-atlas-gen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/config ${MSDF_DIR} ${MSDF_DIR}/msdfgen)
target_compile_definitions(msdf-atlas-gen PRIVATE MSDF_ATLAS_NO_ARTERY_FONT)
target_link_libraries(msdf-atlas-gen PRIVATE freetype)

## links both as the engine does: a function left out of either library is an error here
add_executable(font_check check.cpp)
target_link_libraries(font_check PRIVATE msdf-atlas-gen freetype)
