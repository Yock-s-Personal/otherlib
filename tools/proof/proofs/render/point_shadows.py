"""Lamps that cast shadows all round: four with pillars about them, one low by a wall.

To see in the picture: about each of Far, Ring and Edge four pillar shadows lie on the
floor like a cross, out to 5.4 from under the lamp, with no break 3 from under it where
two of the lamp's six maps meet; NoCast's pillars have none; the low lamp throws the
bar's shadow 5.5 up the wall; the spot light at the right still gives its ball a shadow.
"""
from kit.scene import Scene, show


def scene_of():
  scene = Scene()
  scene.thing('Floor', (0, -0.5, -5), scale=(70, 1, 60))
  ## its near side is at z = -8.5
  scene.thing('Wall', (0, 4, -9), scale=(50, 8, 1))
  scene.sun((-0.6, 0.5, 0.3), 0.15, more=['casts_shadows = false'])
  scene.sky((0.03, 0.04, 0.06), (0.05, 0.05, 0.06), (0.02, 0.02, 0.02))
  ## a lamp 3 up with a pillar 2 high 1.8 from it each way
  for name, x in (('Far', -15.0), ('Ring', -9.0), ('NoCast', 3.0), ('Edge', 15.0)):
    scene.point_light(f'Lamp{name}', (x, 3, -5), 20, 6.5, more=['casts_shadows = false'] if name == 'NoCast' else [])
    for way, (dx, dz) in (('East', (1.8, 0)), ('West', (-1.8, 0)), ('North', (0, -1.8)), ('South', (0, 1.8))):
      scene.thing(f'Pillar{name}{way}', (x + dx, 1, -5 + dz), scale=(0.5, 2, 0.5))
  ## 2 from the wall and half a unit up, the bar up and a little towards the wall from it:
  ##  the lamp's map that looks up holds the bar
  scene.point_light('LampLow', (-3, 0.5, -6.5), 25, 9)
  scene.thing('BarLow', (-3, 3, -7.5), scale=(2.5, 0.3, 0.3))
  scene.thing('BallLow', (-3, 0.5, -4.8), 'sphere', scale=(0.8, 0.8, 0.8))
  scene.spot_light('LampSpot', (9, 6, -7), (0, -1, 0.55), 60, 13, angle=38, inner=30)
  scene.thing('BallSpot', (9, 1.3, -4.4), 'sphere', scale=(1.6, 1.6, 1.6))
  scene.camera((1.0, 17.0, 17.0), (0.0, -0.75, -1.0))
  return scene


def run(proof):
  show(proof, scene_of(), select=('LampRing',))
