"""Six spot lights, each over a ball: who casts a shadow, and who is given one.

To see in the picture, left to right: Far, a ball's shadow in its pool of light; NoCast,
a ball that casts none; Rug, a shadow that falls on the floor and not on the blue rug,
which is told to receive none; Plain, as Far; LampOff, a lamp told to cast none; Edge, as Far.
"""
from kit.scene import Scene, show


def scene_of():
  scene = Scene()
  scene.thing('Floor', (0, -0.5, -5), scale=(70, 1, 60))
  scene.sun((-0.6, 0.5, 0.3), 0.5)
  scene.sky((0.03, 0.04, 0.06), (0.05, 0.05, 0.06), (0.02, 0.02, 0.02))
  for at, name in enumerate(('Far', 'NoCast', 'Rug', 'Plain', 'LampOff', 'Edge')):
    x = -10.0 + 4.0 * at
    scene.spot_light(f'Lamp{name}', (x, 6, -7), (0, -1, 0.55), 60, 13, angle=38, inner=30, more=['casts_shadows = false'] if name == 'LampOff' else [])
    scene.thing(f'Ball{name}', (x, 1.3, -4.4), 'sphere', scale=(1.6, 1.6, 1.6), more=['casts_shadows = false'] if name == 'NoCast' else [])
  ## the shadow of the ball over it falls across its near edge, half on it and half on the floor
  scene.thing('Rug', (-2.0, 0.04, -4.1), scale=(2.4, 0.08, 1.0), tint=(0.45, 0.65, 1.0, 1.0), more=['receives_shadows = false'])
  scene.camera((1.0, 7.0, 14.0), (0.0, -0.42, -1.0))
  return scene


def run(proof):
  show(proof, scene_of(), select=('LampFar',))
