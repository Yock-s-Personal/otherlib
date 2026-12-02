"""Builds the two libraries the engine's text is made with, bare, and puts them in extern.

  python tools/build_font_libraries.py <freetype source> <msdf-atlas-gen source> [font file ...]

FreeType was 2.15.0 and msdf-atlas-gen 1.4 when this was written; msdf-atlas-gen's msdfgen
submodule must be at the commit its own tag names. Neither source tree is written to.
What is built is in tools/font-libraries/CMakeLists.txt. Into extern go the two libraries
for the debug and the release family, the msdfgen and msdf-atlas-gen headers the engine's
includes reach, and the licence files. Any font files named are run through the check
program, whose sums should stay as they were when only the compiler changes.
"""
import os
import re
import shutil
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RECIPE = os.path.join(REPO, 'tools', 'font-libraries')
BUILD = os.path.join(REPO, 'build', 'font-libraries')
## the oldest Visual Studio the engine is built with: a library from a newer compiler is
##  not promised to link under an older one
GENERATOR = 'Visual Studio 17 2022'

## FreeType's own options with these taken out, none of which an outline needs and each
##  of which wants a source file left out here, and pair spacing from GPOS put in
OPTIONS_OFF = ['FT_CONFIG_OPTION_USE_ZLIB', 'FT_CONFIG_OPTION_SVG', 'TT_CONFIG_OPTION_EMBEDDED_BITMAPS']
OPTIONS_ON = ['TT_CONFIG_OPTION_GPOS_KERNING']

## the headers the engine names; what they include is found from them
ENTRY_HEADERS = [
  'msdfgen/msdfgen.h', 'msdfgen/ext/import-font.h',
  'msdf-atlas-gen/BitmapAtlasStorage.h', 'msdf-atlas-gen/Charset.h', 'msdf-atlas-gen/FontGeometry.h', 'msdf-atlas-gen/GlyphGeometry.h',
  'msdf-atlas-gen/ImmediateAtlasGenerator.h', 'msdf-atlas-gen/TightAtlasPacker.h', 'msdf-atlas-gen/glyph-generators.h',
]


def write_options(freetype):
  text = open(os.path.join(freetype, 'include', 'freetype', 'config', 'ftoption.h'), encoding='utf-8').read()
  for name in OPTIONS_OFF:
    text, count = re.subn(rf'(?m)^#define {name}\s*$', f'/* #define {name} */', text)
    assert count == 1, f'{name} is not defined once in ftoption.h'
  for name in OPTIONS_ON:
    text, count = re.subn(rf'(?m)^/\* #define {name} \*/\s*$', f'#define {name}', text)
    assert count == 1, f'{name} is not there to be put in'
  os.makedirs(BUILD, exist_ok=True)
  open(os.path.join(BUILD, 'freetype_options.h'), 'w', encoding='utf-8').write(text)


def reached_headers(msdf):
  """every header under the msdf-atlas-gen tree that the entry headers reach"""
  found = []
  waiting = list(ENTRY_HEADERS)
  while waiting:
    header = waiting.pop()
    if header in found:
      continue
    found.append(header)
    for named in re.findall(r'(?m)^\s*#\s*include\s*[<"]([^>"]+)[>"]', open(os.path.join(msdf, header), encoding='utf-8').read()):
      ## beside the file that names it, from the tree's root, or from msdfgen's own folder
      for folder in (os.path.dirname(header), '', 'msdfgen'):
        reached = os.path.normpath(os.path.join(folder, named)).replace('\\', '/')
        if os.path.isfile(os.path.join(msdf, reached)):
          waiting.append(reached)
          break
  return sorted(found)


def copy(source, target):
  os.makedirs(os.path.dirname(target), exist_ok=True)
  shutil.copyfile(source, target)


def main(arguments):
  if len(arguments) < 2:
    print(__doc__)
    return 1
  freetype, msdf = (os.path.abspath(a) for a in arguments[:2])
  write_options(freetype)
  run = lambda *command: subprocess.run(command, check=True)
  run('cmake', '-S', RECIPE, '-B', BUILD, '-G', GENERATOR, '-A', 'x64', f'-DFREETYPE_DIR={freetype.replace(os.sep, "/")}', f'-DMSDF_DIR={msdf.replace(os.sep, "/")}')
  for config in ('Debug', 'Release'):
    run('cmake', '--build', BUILD, '--config', config, '--parallel')
    for library, folder in (('freetype', 'freetype'), ('msdf-atlas-gen', 'msdf-atlas-gen')):
      copy(os.path.join(BUILD, config, f'{library}.lib'), os.path.join(REPO, 'extern', folder, 'lib', config.lower(), f'{library}.lib'))

  target = os.path.join(REPO, 'extern', 'msdf-atlas-gen')
  for folder in ('msdfgen', 'msdf-atlas-gen'):
    shutil.rmtree(os.path.join(target, folder), ignore_errors=True)
  headers = reached_headers(msdf)
  for header in headers:
    copy(os.path.join(msdf, header), os.path.join(target, header))
  copy(os.path.join(RECIPE, 'config', 'msdfgen', 'msdfgen-config.h'), os.path.join(target, 'msdfgen', 'msdfgen-config.h'))
  copy(os.path.join(msdf, 'LICENSE.txt'), os.path.join(target, 'LICENSE.txt'))
  copy(os.path.join(msdf, 'msdfgen', 'LICENSE.txt'), os.path.join(target, 'msdfgen', 'LICENSE.txt'))
  copy(os.path.join(freetype, 'LICENSE.TXT'), os.path.join(REPO, 'extern', 'freetype', 'LICENSE.TXT'))
  copy(os.path.join(freetype, 'docs', 'FTL.TXT'), os.path.join(REPO, 'extern', 'freetype', 'FTL.TXT'))
  print(f'{len(headers)} headers and the libraries are in extern')

  for font in arguments[2:]:
    print(os.path.basename(font), end=': ', flush=True)
    run(os.path.join(BUILD, 'Release', 'font_check.exe'), font)
  return 0


if __name__ == '__main__':
  sys.exit(main(sys.argv[1:]))
