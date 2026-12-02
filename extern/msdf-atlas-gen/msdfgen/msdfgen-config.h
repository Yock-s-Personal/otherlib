/* what msdfgen's own build writes for a static library with its font import and
   without Skia, PNG and SVG. copied into extern beside msdfgen's headers */
#ifndef OTHER_TOOLS_FONT_LIBRARIES_MSDFGEN_CONFIG_H
#define OTHER_TOOLS_FONT_LIBRARIES_MSDFGEN_CONFIG_H

#define MSDFGEN_PUBLIC
#define MSDFGEN_EXT_PUBLIC

#define MSDFGEN_USE_CPP11
#define MSDFGEN_EXTENSIONS
#define MSDFGEN_DISABLE_SVG
#define MSDFGEN_DISABLE_PNG

#endif /* OTHER_TOOLS_FONT_LIBRARIES_MSDFGEN_CONFIG_H */
