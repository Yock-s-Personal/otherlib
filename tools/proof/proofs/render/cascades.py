"""The sun's shadows near and far: two rows of pillars going 130 units from the camera.

To see in the picture: every pillar's shadow lies across the floor between the rows, the
near ones sharp and the far ones still there; no band where one shadow map hands over to
the next; the head and the ball close to the camera have shadows with their shapes.
"""
from kit.scene import Scene, show

HEAD = 'tests/resources/models/suzanne3.fbx'


def scene_of():
  scene = Scene()
  scene.thing('Floor', (0, -0.5, -100), scale=(80, 1, 300))
  ## to one side and a little behind the camera, so each shadow lies between the rows
  scene.sun((0.7, 0.6, 0.2), 1.6, color=(1.0, 0.95, 0.86, 1.0))
  for n in range(16):
    for side, x, tint in (('L', -4, (0.9, 0.6, 0.4, 1.0)), ('R', 4, (0.5, 0.7, 0.9, 1.0))):
      scene.thing(f'Pillar{side}{n}', (x, 3, -4 - 8 * n), scale=(1, 6, 1), tint=tint)
  ## the model is 2.5 cm across, so it is made 40 times larger
  scene.thing('Head', (1.2, 0.9, 1.0), HEAD, scale=(40, 40, 40))
  scene.thing('Ball', (-0.2, 0.5, 2.2), 'sphere', 'steel')
  scene.camera((0.0, 5.0, 8.0), (0.0, -0.2, -1.0))
  return scene


def run(proof):
  show(proof, scene_of())
