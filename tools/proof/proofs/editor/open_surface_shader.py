"""A double click on a surface shader in the Assets window opens it.

The stress project's copy has both kinds in assets/shaders: made.surface, which the graph
made.oass beside it writes, and wave.surface, written by hand. Shows: a double click on
the first opens its graph in the Surface Graph window; a double click on the second hands
the file to the system. Where the system has no program for a .surface file it asks which
to use, in a window of its own (OpenWith.exe), and that is what the proof looks for and
closes. Where it has one the second double click is not made: the proof would leave that
program open.

The Assets window is given the folder, the list view and the files of no kind before the
editor starts, in the copy's own .other folder. The rows are clicked where they are with
the tree's layout: when that changes, run with --set look=true and read the places from the
picture.
"""
import ctypes
import subprocess
import time
from ctypes import wintypes

from kit.process import running_as
from kit.scene import FILE, STRESS, Scene

POINTER = True
OPTIONS = {
  ## the rows of assets/shaders in the editor's window: where the first is, and how far apart they are
  'row_x': 600.0,
  'first_row_y': 755.0,
  'row_height': 20.0,
  ## the rows are pictured and nothing is clicked
  'look': False,
}

## the folder's files as the list has them, by name
ROWS = ['bands.surface', 'lens.surface', 'made.oass', 'made.surface', 'wave.surface']
STATE = '''folder = "assets/shaders"
other-files = true
sort = "name"
view = "list"
'''
CHOOSER = 'OpenWith.exe'


def program_for(ending):
  """the program the system opens files of an ending with, or '' when it would ask"""
  found = ctypes.create_unicode_buffer(1024)
  size = wintypes.DWORD(1024)
  ## 2: the program's file
  failed = ctypes.WinDLL('shlwapi').AssocQueryStringW(0, 2, ending, None, found, ctypes.byref(size))
  return '' if failed or found.value.lower().endswith(CHOOSER.lower()) else found.value


def run(proof):
  project = proof.copy_project(STRESS)
  scene = Scene()
  scene.thing('floor', (0, -0.5, 0), scale=(20, 1, 20))
  scene.sun((0.4, 0.8, 0.3), 1.6)
  scene.thing('middle', (0, 0.5, 0), 'box')
  scene.camera((0.0, 4.0, 9.0), (0.0, -0.35, -1.0))
  project.write(FILE, project.naming_the_copy(scene.text()))
  project.write(('.other', 'asset-browser.toml'), STATE)
  editor = proof.editor(project)
  editor.start()
  editor.ask('open', 'asset-browser')
  proof.wait(3.0)
  proof.picture(editor, 'the shaders listed')

  def row(name):
    return proof.option('row_x'), proof.option('first_row_y') + ROWS.index(name) * proof.option('row_height')

  if proof.option('look'):
    for name in ROWS:
      proof.say(f'   {name} would be clicked at {row(name)}')
  else:
    ## the shader written by hand first: the Surface Graph window may open over the list
    program = program_for('.surface')
    if program:
      proof.say(f'   NOT TRIED: this system opens a .surface file with {program}, which the proof would leave open')
    else:
      before = set(running_as(CHOOSER))
      proof.double_click(editor, *row('wave.surface'))
      asked = set()
      deadline = time.time() + 10
      while not asked and time.time() < deadline:
        time.sleep(0.5)
        asked = set(running_as(CHOOSER)) - before
      proof.check('a double click on wave.surface hands it to the system, which asks what to open it with', bool(asked), f'{len(asked)} new {CHOOSER}')
      for pid in asked:
        subprocess.run(['taskkill', '/PID', str(pid), '/F'], capture_output=True)
        proof.say(f'   the system\'s window, process {pid}, was closed')
      proof.wait(1.0)
      proof.picture(editor, 'after the double click on wave.surface')

    answered = editor.ask('surface-graph')
    proof.check('no surface graph is open yet', 'open=False' in answered, answered)
    proof.double_click(editor, *row('made.surface'))
    proof.wait(2.0)
    answered = editor.ask('surface-graph')
    proof.check('a double click on made.surface opens its graph', 'open=True file=made.oass' in answered, answered)
    proof.picture(editor, 'after the double click on made.surface')

  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0)
  proof.no_errors(editor)
