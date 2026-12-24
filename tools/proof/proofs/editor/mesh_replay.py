"""A scene whose script makes its mesh when it starts, played more than once in the editor.

Shows: each play the script's mesh is made, given to the renderer and drawn; each stop
takes it away again; a later play is as the first (the mesh is not refused as already
there, and the editor is still running at the end).
"""
from kit.paths import from_repo
from kit.scene import FILE, STRESS, Scene

OPTIONS = {
  'plays': 3,
}

## the script's mesh: a spike of four sides and a floor, a corner to each of its 18 vertices
VERTICES = 18
NAME = 'proof-spike'


def scene_of():
  scene = Scene()
  scene.thing('Floor', (0, -0.5, 0), scale=(20, 1, 20))
  scene.sun((0.4, 0.8, 0.3), 1.6)
  ## no render component: the script gives it one, with the mesh it makes
  scene.begin('Made')
  scene.transform((0, 0, 0), scale=(2, 2, 2))
  scene.script('MadeMesh')
  scene.camera((0.0, 3.0, 8.0), (0.0, -0.25, -1.0))
  return scene


def run(proof):
  project = proof.copy_project(STRESS)
  project.write(FILE, project.naming_the_copy(scene_of().text()))
  project.write(['assets', 'scripts', 'MadeMesh.cs'], proof.own('MadeMesh.cs').replace('MATERIAL', f'{from_repo(project.folder)}/assets/materials/steel.oass'))
  editor = proof.editor(project)
  editor.start()
  proof.wait(4.0)
  stopped = proof.picture(editor, 'before the first play')
  proof.check('the object has no mesh before it is played', editor.ask('mesh', 'Made') == 'mesh none')

  for play in range(1, proof.option('plays') + 1):
    editor.ask('play')
    proof.wait(4.0)
    proof.check(f'the scene plays, play {play}', 'playback=Playing' in editor.ask('state'))
    mesh = editor.ask('mesh', 'Made')
    proof.check(f'the script\'s mesh is on the object, play {play}', f'vertices={VERTICES}' in mesh and 'asset=0 ' not in mesh, mesh)
    playing = proof.picture(editor, f'play {play}')
    drawn = playing.share_differing(stopped)
    proof.check(f'the mesh is drawn, play {play}', drawn > 0.005, f'{drawn:.1%} of the picture differs from the stopped one')
    editor.ask('stop')
    proof.wait(2.5)
    proof.check(f'the stop takes the mesh away, play {play}', editor.ask('mesh', 'Made') == 'mesh none')

  said = editor.said()
  given = said.count(f"Uploaded model source '{NAME}'")
  refused = [line for line in said.splitlines() if 'already exists' in line and ('odel' in line or NAME in line)]
  proof.check('the mesh was given to the renderer once a play, and never found already there', given == proof.option('plays') and not refused,
              f'given {given} times in {proof.option("plays")} plays' + ''.join(f'\n      {line[:200]}' for line in refused[:6]))
  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0, f'exit code {code}')
  proof.no_errors(editor)
