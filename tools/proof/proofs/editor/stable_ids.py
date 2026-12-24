"""A scene's file keeps each object's id through a play and a stop, an undo, a redo and a new object.

The scene is saved through the editor's own save after each step, and the files are
compared. Shows: the file saved unchanged is the same file, byte for byte, after a play
and a stop and after an edit and its undo; a redo changes the moved object's lines and
no id; a new object gets an id no other has and every other keeps its own.
"""
from kit.scene import FILE, STRESS, Scene

## where the Scene View looks from: down and to one side
LOOK = '0.3 -0.22 -1'


def scene_of():
  scene = Scene()
  scene.thing('floor', (0, -0.5, 0), scale=(20, 1, 20))
  scene.sun((0.4, 0.8, 0.3), 1.6)
  ## ids that are not the next ones: a scene worked on for a while has gaps
  scene.next_id = 7
  scene.thing('middle', (0, 0.5, 0), 'box')
  scene.next_id = 12
  scene.thing('ball', (-2.5, 0.5, 0), 'sphere', 'steel')
  scene.next_id = 31
  scene.thing('ring', (2.5, 0.5, 0), 'torus')
  scene.next_id = 40
  scene.camera((0.0, 4.0, 9.0), (0.0, -0.35, -1.0))
  return scene


def objects_of(text):
  """the objects of a scene's file: {id: its name, with its parent where it has one}"""
  found, at = {}, None
  for line in text.replace('\r\n', '\n').split('\n'):
    if line.startswith('id = '):
      at = int(line[5:])
      found[at] = ''
    elif line.startswith('parent = ') and at is not None:
      found[at] = f' under {line[9:]}'
    elif line.startswith('name = "') and at is not None and not found[at].startswith('"'):
      found[at] = line[7:] + found[at]
  return found


def differing(one, two):
  """the lines of two texts that are not in both"""
  first, second = one.replace('\r\n', '\n').split('\n'), two.replace('\r\n', '\n').split('\n')
  return [line for line in first if line not in second], [line for line in second if line not in first]


def run(proof):
  project = proof.copy_project(STRESS)
  written = project.naming_the_copy(scene_of().text())
  project.write(FILE, written)
  editor = proof.editor(project)
  editor.start()
  editor.ask('grid', 'off')
  editor.ask('select', 'middle')
  proof.wait(0.5)
  editor.ask('focus')
  proof.wait(1.0)
  editor.ask('look', LOOK)
  editor.ask('select')
  proof.wait(2.0)

  saved = []

  def save(what):
    proof.check(f'the scene is saved, {what}', editor.ask('save').endswith('True'))
    proof.wait(0.5)
    saved.append(project.read(*FILE))
    proof.keep(f'saved-{len(saved) - 1}.oscn', saved[-1])
    proof.say(f'   saved-{len(saved) - 1} ({what}): ' + ', '.join(f'{at} {name}' for at, name in objects_of(saved[-1]).items()))

  def play_and_stop(label):
    editor.ask('play')
    proof.wait(3.0)
    proof.check(f'the scene plays, {label}', 'playback=Playing' in editor.ask('state'))
    proof.picture(editor, f'playing {label}')
    editor.ask('stop')
    proof.wait(2.0)

  save('as it was read')
  proof.check('the editor keeps the ids the file had', objects_of(saved[0]) == objects_of(written), f'the file as written: {objects_of(written)}')
  play_and_stop('the first time')
  save('after a play and a stop')
  proof.check('a play and a stop leave the file the same bytes', saved[1] == saved[0], f'{len(differing(saved[0], saved[1])[1])} lines differ')

  proof.check('the middle is moved', editor.ask('move', 'middle 0 1.5 0').endswith('True'))
  proof.wait(1.0)
  proof.say('   ' + editor.ask('undo'))
  proof.wait(1.0)
  save('after an edit and its undo')
  proof.check('an edit and its undo leave the file the same bytes', saved[2] == saved[0], f'{len(differing(saved[0], saved[2])[1])} lines differ')

  editor.ask('redo')
  proof.wait(1.0)
  save('after the redo')
  gone, come = differing(saved[2], saved[3])
  proof.check('the redo changes the file and no id', saved[3] != saved[2] and objects_of(saved[3]) == objects_of(saved[2]) and not any(line.startswith('id = ') for line in gone + come),
              f'lines gone: {gone}; lines come: {come}')

  proof.check('an object is added under the floor', editor.ask('add', 'Added floor').endswith('True'))
  proof.wait(1.0)
  save('after an object was added')
  before, after = objects_of(saved[3]), objects_of(saved[4])
  new = [at for at in after if at not in before]
  proof.check('the new object has an id no other has, and every other keeps its own', len(new) == 1 and all(after.get(at) == name for at, name in before.items()),
              f'new: {[(at, after[at]) for at in new]}')
  play_and_stop('the second time')
  save('after a second play and stop')
  proof.check('a second play and stop leave the file the same bytes', saved[5] == saved[4], f'{len(differing(saved[4], saved[5])[1])} lines differ')
  proof.picture(editor, 'at the end')

  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0, f'exit code {code}')
  proof.no_errors(editor)
