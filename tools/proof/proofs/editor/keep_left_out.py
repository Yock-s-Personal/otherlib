"""Files picked in the Compile window's Left Out list are kept, and the project file says so.

The stress project's copy is given five textures that nothing uses, in assets/extras, which
are the first five rows of the list. Shows: a click picks one row, a click with Shift
picks the rows from the last one clicked, a click with Ctrl adds a row and takes one away;
Keep Selected writes the picked files into [package] keep of the project file, one a line,
and they leave the list; the x beside a kept file takes it out of the file again; and a
folder's plain name written into the file by hand keeps everything under it.

The rows and buttons are clicked where they are with the tree's layout: when that changes,
run with --set look=true and read the places from the picture. A look has one kept name in
the project file, so that the Kept list is in the picture too.
"""
import os
import re
import shutil

from kit.scene import FILE, STRESS, Scene

POINTER = True
OPTIONS = {
  ## the rows of the Left Out list in the editor's window: where the first is, and how far apart they are
  'row_x': 700.0,
  'first_row_y': 491.0,
  'row_height': 20.0,
  ## the Keep Selected and Refresh buttons under the list
  'keep_x': 542.0,
  'refresh_x': 651.0,
  'buttons_y': 597.0,
  ## the x of the first kept file
  'kept_x': 491.0,
  'first_kept_y': 671.0,
  ## the window is pictured and nothing is clicked
  'look': False,
}

EXTRAS = ['a-crate.png', 'b-door.png', 'c-lamp.png', 'd-rug.png', 'e-sign.png']
KEEP = re.compile(r'keep = \[[^\]]*\]')


def named(names):
  return [f'assets/extras/{name}' for name in names]


def shown(answered):
  """what the tool says the Compile window shows: the first files left out, and what is kept"""
  found = re.search(r'left-out=(\d+) first=(\S*) keep=(\S*) problems=(\d+)', answered)
  if found is None:
    return 0, [], [], -1
  return int(found[1]), [name for name in found[2].split('|') if name], [name for name in found[3].split('|') if name], int(found[4])


def run(proof):
  project = proof.copy_project(STRESS)
  scene = Scene()
  scene.thing('floor', (0, -0.5, 0), scale=(20, 1, 20))
  scene.sun((0.4, 0.8, 0.3), 1.6)
  scene.thing('middle', (0, 0.5, 0), 'box')
  scene.camera((0.0, 4.0, 9.0), (0.0, -0.35, -1.0))
  project.write(FILE, project.naming_the_copy(scene.text()))
  ## a compile finds the project's files from the folder that holds the project's, not from the tree
  project.named_from_beside()
  os.makedirs(project.path('assets', 'extras'))
  for name in EXTRAS:
    shutil.copyfile(project.path('assets', 'textures', 'dots-glow.png'), project.path('assets', 'extras', name))
  file = os.path.basename(project.file)
  look = proof.option('look')
  if look:
    project.change(file, lambda text: text + '\n[package]\nkeep = [ "assets/extras/none.png" ]\n')

  editor = proof.editor(project)
  editor.start()
  editor.ask('open', 'project-compiler')
  proof.wait(6.0)
  count, first, kept, problems = shown(editor.ask('compile'))
  proof.check('the five unused textures are the first rows of the Left Out list', first[:5] == named(EXTRAS) and problems == 0, f'{count} left out, first {first[:5]}, {problems} problem(s)')
  proof.picture(editor, 'the files that would be left out')

  def row(index):
    return proof.option('row_x'), proof.option('first_row_y') + index * proof.option('row_height')

  buttons = proof.option('buttons_y')
  if look:
    for index, name in enumerate(EXTRAS):
      proof.say(f'   {name} would be clicked at {row(index)}')
    proof.say(f'   Keep Selected at {(proof.option("keep_x"), buttons)}, Refresh at {(proof.option("refresh_x"), buttons)}')
    proof.say(f'   the x of the first kept file at {(proof.option("kept_x"), proof.option("first_kept_y"))}')
  else:
    ## a, then a to c with Shift, e added and b taken away with Ctrl: a, c and e
    proof.click(editor, *row(0))
    proof.click(editor, *row(2), held=('SHIFT',))
    proof.click(editor, *row(4), held=('CTRL',))
    proof.click(editor, *row(1), held=('CTRL',))
    proof.wait(0.5)
    proof.picture(editor, 'three rows picked')
    proof.check('nothing is kept until the button is pressed', 'keep' not in project.read(file) and shown(editor.ask('compile'))[2] == [])

    proof.click(editor, proof.option('keep_x'), buttons)
    proof.wait(4.0)
    count_after, first, kept, problems = shown(editor.ask('compile'))
    picked = named(['a-crate.png', 'c-lamp.png', 'e-sign.png'])
    proof.check('the window keeps the three picked files', kept == picked, f'kept {kept}')
    proof.check('they have left the list and the two others are still in it', count_after == count - 3 and first[:2] == named(['b-door.png', 'd-rug.png']) and problems == 0, f'{count_after} left out, first {first[:2]}')
    text = project.read(file).replace('\r\n', '\n')
    written = '[package]\nkeep = [\n' + ''.join(f'  "{name}",\n' for name in picked) + ']\n'
    proof.check('the project file names them in [package] keep, one a line', written in text, text[text.find('[package]'):][:300] if '[package]' in text else 'no [package] in the file')
    proof.picture(editor, 'three files kept')

    ## the x of the second kept file, c
    proof.click(editor, proof.option('kept_x'), proof.option('first_kept_y') + proof.option('row_height'))
    proof.wait(4.0)
    count_after, first, kept, problems = shown(editor.ask('compile'))
    left = named(['a-crate.png', 'e-sign.png'])
    proof.check('the x beside a kept file takes it out of what is kept', kept == left and count_after == count - 2, f'kept {kept}, {count_after} left out')
    text = project.read(file).replace('\r\n', '\n')
    proof.check('and out of the project file', '[package]\nkeep = [\n' + ''.join(f'  "{name}",\n' for name in left) + ']\n' in text and 'c-lamp' not in text)

    ## the folder by its plain name, written by hand, and the window told to read again
    project.change(file, lambda text: KEEP.sub('keep = [ "assets/extras" ]', text))
    proof.click(editor, proof.option('refresh_x'), buttons)
    proof.wait(4.0)
    count_after, first, kept, problems = shown(editor.ask('compile'))
    proof.check('a folder named in keep keeps every file under it', kept == ['assets/extras'] and count_after == count - 5 and not [name for name in first if 'extras' in name] and problems == 0,
                f'kept {kept}, {count_after} left out, first {first[:2]}')
    proof.picture(editor, 'the folder kept')

  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0)
  proof.no_errors(editor)
