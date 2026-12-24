"""Three lamps of one strength and three ranges, and two spot lights, under a dark sky.

To see in the picture: each lamp's pool on the floor ends where its range does (about
1.3, 4.8 and 9.9 from the place under it, the lamps 1.5 up with ranges 2, 5 and 10); a
white spot straight down with a soft edge; an orange one slanted at the wall with a hard
edge. The second and third pictures have a spot light and a lamp selected: its cone, its range.
"""
from kit.scene import Scene, show


def scene_of():
  scene = Scene()
  scene.thing('Floor', (0, -0.5, -5), scale=(60, 1, 60))
  scene.thing('Wall', (0, 4, -14), scale=(40, 9, 1))
  ## almost no sun and a sky near black: what is lit is lit by the lamps
  scene.sun((0.3, 0.8, 0.5), 0.03)
  scene.sky((0.01, 0.01, 0.015), (0.015, 0.015, 0.02), (0.01, 0.01, 0.01))
  for name, x, reach, color in (('Lamp2', -10, 2, (1.0, 0.85, 0.6)), ('Lamp5', -4, 5, (0.5, 1.0, 0.5)), ('Lamp10', 5, 10, (0.5, 0.6, 1.0))):
    scene.point_light(name, (x, 1.5, -3), 4.0, reach, color)
  scene.spot_light('SpotDown', (0, 5, -9), (0, -1, 0), 30, 8, angle=50, inner=40, color=(1.0, 1.0, 1.0))
  scene.spot_light('SpotSlant', (9, 4, -6), (-3, -2, -7.5), 60, 14, angle=30, inner=0, color=(1.0, 0.55, 0.2))
  for name, pos, mesh, material, size in (('BallA', (-4, 1, -5), 'sphere', 'steel', 2), ('BallB', (0, 1, -9), 'sphere', 'clay', 2),
                                          ('BoxA', (5, 1, -6), 'box', 'clay', 2), ('BallC', (-9, 0.5, -2), 'sphere', 'clay', 1)):
    scene.thing(name, pos, mesh, material, scale=(size, size, size))
  scene.camera((0.0, 7.0, 12.0), (0.0, -0.45, -1.0))
  return scene


def run(proof):
  show(proof, scene_of(), select=('SpotSlant', 'Lamp5'))
