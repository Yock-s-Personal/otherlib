"""A scene a proof writes for its copy of the stress project, and the editor shown it.

The scene is written with the tree's own generator (tools/gen_stress_scene.py), and
names the stress project's materials and the engine's meshes as that project does: the
copy makes the text name the copy.
"""
import math
import os
import sys

from kit.paths import REPO, from_repo, must_be_ours

sys.path.insert(0, os.path.join(REPO, 'tools'))
import gen_stress_scene as generator  # noqa: E402

STRESS = 'tests/harness/stress-project'
MATERIALS = f'{STRESS}/assets/materials'
FILE = ['assets', 'scenes', 'stress-arena.oscn']
MESH = generator.MESH
vec = generator.vec
## how long the editor is left before a picture, for the lights' maps to be made
SETTLE = 6.0


def arena_at(project, scale):
  """the stress arena of a copy made again by the tree's generator, at a scale of its
  counts: 1.0 is 5,400 bodies, 1.5 is 8,100"""
  out = must_be_ours(project.path(*FILE))
  made = dict(generator.HEAVY, out=from_repo(out), layers=max(1, round(generator.HEAVY['layers'] * scale)))
  generator.arena(made, scale)
  ## the generator names the project's own files
  project.change(FILE, project.naming_the_copy)


class Scene(generator.Scene):

  def __init__(self):
    super().__init__('stress-arena')

  def thing(self, name, pos, mesh='box', material='clay', scale=(1, 1, 1), tint=(1, 1, 1, 1), more=()):
    """an object that is drawn: a mesh of the engine's (or a model's path) in a material of the stress project (or a path)"""
    self.begin(name)
    self.transform(pos, scale=scale)
    self.render(MESH.get(mesh, mesh), material if '/' in material else f'{MATERIALS}/{material}.oass', tint=tint, more=more)

  def toward(self, way):
    """the object just placed turned so that its +z is along a way"""
    at = len(self.out) - 1 - self.out[::-1].index('local_rotation_quat = [ 0.0, 0.0, 0.0, 0.0 ]')
    self.out[at] = f'local_rotation_quat = {vec(*generator.turn_to(way))}'

  def sun(self, to_sun, intensity, color=(1.0, 1.0, 1.0, 1.0), more=()):
    self.begin('Sun', tags=['sun'])
    self.transform((0, 20, 0))
    self.out += ['[objects.components.direction-light]', '[objects.components.direction-light.light]', f'direction = {vec(*to_sun)}',
                 f'color = {vec(*color)}', f'intensity = {intensity}', *more]

  def sky(self, zenith, horizon, ground, more=()):
    """a sky on the object just begun"""
    self.out += ['[objects.components.sky]', f'zenith_color = {vec(*zenith)}', f'horizon_color = {vec(*horizon)}', f'ground_color = {vec(*ground)}', *more]

  def point_light(self, name, pos, intensity, reach, color=(1.0, 0.9, 0.75), more=()):
    self.begin(name)
    self.transform(pos)
    self.out += ['[objects.components.point-light]', '[objects.components.point-light.light]', 'position = [ 0.0, 0.0, 0.0 ]',
                 f'color = {vec(*color, 1.0)}', f'intensity = {float(intensity)}', f'range = {float(reach)}', *more]

  def spot_light(self, name, pos, way, intensity, reach, angle, inner, color=(1.0, 0.9, 0.75), more=()):
    self.begin(name)
    self.transform(pos)
    self.toward(way)
    self.out += ['[objects.components.spot-light]', f'color = {vec(*color, 1.0)}', f'intensity = {float(intensity)}', f'range = {float(reach)}',
                 f'angle = {float(angle)}', f'inner_angle = {float(inner)}', *more]

  def camera(self, eye, look):
    """the game's camera: every scene of a proof has one, or its Game View is empty"""
    length = math.sqrt(sum(v * v for v in look))
    self.begin('Camera', tags=['main-camera'])
    self.transform(eye)
    self.out += ['[objects.components.camera]', '[objects.components.camera.camera]', f'position = {vec(*eye)}',
                 f'direction = {vec(*(v / length for v in look))}', 'euler_angles = [ 0.0, 0.0, 0.0 ]', 'world_up = [ 0.0, 1.0, 0.0 ]',
                 'defocus_angle = 0.0', 'focus_dist = 10.0', 'image_width = 2.0', 'aspect_ratio = 0.85179853', 'samples_per_pixel = 100',
                 'max_bounce_depth = 50', 'fov = 60.0', 'sensitivity = 10.0', 'constrain_pitch = true',
                 '[objects.components.camera.camera.basis]', 'i = [ -1.0, 0.0, 0.0 ]', 'j = [ 0.0, 1.0, 0.0 ]', 'k = [ 0.0, 0.0, -1.0 ]']

  def text(self):
    return '\n'.join(self.out) + '\n'


def game_view_of(proof, editor, picture):
  """where the Game View is in the editor's picture, as the editor's own layout has it:
  from the Scene View's right edge to the Object Editor's left"""
  place = editor.ask('state').split('scene-view=', 1)[1].split(' ', 1)[0].split(',')
  left, top, width, height = (float(part) for part in place)
  scene_view = proof.in_picture(editor, (int(left), int(top), int(left + width), int(top + height)))
  return scene_view[2] + 24, scene_view[1] + 8, int(picture.width * 0.708), scene_view[3] - 8


def show(proof, scene, select=(), files=None, config_lines=None):
  """the scene put in a copy of the stress project and opened in the editor, stopped: a
  picture with nothing selected, and one with each of the named objects selected (a
  light selected shows its reach). files are {place under the copy: text or bytes} written beside it.
  returns the pictures and where the Game View is in them"""
  project = proof.copy_project(STRESS)
  for place, content in (files or {}).items():
    project.write(place.split('/'), content)
  project.write(FILE, project.naming_the_copy(scene.text()))
  editor = proof.editor(project, config_lines=config_lines)
  editor.start()
  proof.wait(SETTLE)
  pictures = [proof.picture(editor, 'the scene')]
  game_view = game_view_of(proof, editor, pictures[0])
  shown = pictures[0].share_unlike_most(game_view)
  proof.check('the Game View shows the scene and not one colour', shown > 0.05, f'{shown:.0%} of it is not its commonest colour, in {game_view}')
  for name in select:
    proof.check(f'{name} is in the scene', editor.ask('select', name).endswith(' 1'))
    proof.wait(1.5)
    pictures.append(proof.picture(editor, f'{name} selected'))
  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0, f'exit code {code}')
  proof.no_errors(editor)
  return pictures, game_view
