"""A sky from a picture, mirrored by five metal balls from smooth to rough.

The picture is made here (nothing is fetched): blue above, pale at the horizon, brown
below, a sun far brighter than white over -z and 25 degrees up, and bars on the horizon:
red 30 degrees right of the sun and green 30 degrees left of it. To see: the sun ahead,
red to its right and green to its left (the sky is neither turned nor mirrored); the
smooth ball mirrors them and the rough ones blur them; the matt ball and the box are lit
by the sky. Fields for a Post Effects or a Fog are given with --set, one a line:
  python tools/proof/proof.py run render/sky --set post="bloom = 0.8" fog="density = 0.05"
"""
import math

from kit.scene import STRESS, Scene, show

OPTIONS = {
  ## lines of a Post Effects component and of a Fog component, put in the scene when given
  'post': [],
  'fog': [],
  'sun': 1.6,
  'sky_light': 1.0,
}

WIDTH, HEIGHT = 1024, 512
PICTURE = f'{STRESS}/assets/textures/proof-sky.hdr'
## the bars: three on the horizon to tell the ways apart, two beside the sun in one view
BARS = (((1.0, 0.0), (3.0, 0.05, 0.05)), ((-1.0, 0.0), (0.05, 3.0, 0.05)), ((0.0, 1.0), (3.0, 3.0, 3.0)),
        ((0.5, -0.8660254), (3.0, 0.05, 0.05)), ((-0.5, -0.8660254), (0.05, 3.0, 0.05)))


def rgbe(r, g, b):
  """a Radiance pixel: three mantissas and the exponent they share"""
  most = max(r, g, b)
  if most < 1e-32:
    return bytes((0, 0, 0, 0))
  mantissa, exponent = math.frexp(most)
  scale = mantissa * 256.0 / most
  return bytes((min(int(r * scale), 255), min(int(g * scale), 255), min(int(b * scale), 255), exponent + 128))


def sky_at(u, v):
  """the picture's colour at a place of it, as the lighting shader finds the place: u is
  the angle about up from +x towards +z over a whole turn, plus three quarters (so the
  picture's middle is over -z); v is 0 straight up"""
  around = (u - 0.75) * 2.0 * math.pi
  up = math.cos(v * math.pi)
  level = math.sqrt(max(1.0 - up * up, 0.0))
  d = (math.cos(around) * level, up, math.sin(around) * level)
  if up >= 0.0:
    climb = math.sqrt(up)
    color = [0.75 + (0.10 - 0.75) * climb, 0.82 + (0.25 - 0.82) * climb, 0.90 + (0.70 - 0.90) * climb]
  else:
    color = [0.22, 0.17, 0.12]
  ## 6 degrees wide, from the horizon to 20 degrees up
  if 0.0 <= up <= math.sin(math.radians(20.0)):
    for way, tint in BARS:
      if level > 1e-6 and (d[0] * way[0] + d[2] * way[1]) / level > math.cos(math.radians(3.0)):
        color = list(tint)
  sun = (0.0, math.sin(math.radians(25.0)), -math.cos(math.radians(25.0)))
  near = d[0] * sun[0] + d[1] * sun[1] + d[2] * sun[2]
  if near > math.cos(math.radians(3.0)):
    color = [60.0, 55.0, 45.0]
  elif near > math.cos(math.radians(12.0)):
    glow = (near - math.cos(math.radians(12.0))) / (math.cos(math.radians(3.0)) - math.cos(math.radians(12.0)))
    color = [c + 4.0 * glow * glow for c in color]
  return color


def picture_file():
  """the whole sky laid flat, as a Radiance .hdr"""
  rows = bytearray(b'#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n' + f'-Y {HEIGHT} +X {WIDTH}\n'.encode('ascii'))
  for y in range(HEIGHT):
    for x in range(WIDTH):
      rows += rgbe(*sky_at((x + 0.5) / WIDTH, (y + 0.5) / HEIGHT))
  return bytes(rows)


def material(name, rough, metal):
  return '\n'.join((f'material {name} {{', '  base_color = [0.9, 0.9, 0.9, 1.0]', f'  roughness = {rough}', f'  metalness = {metal}', '}', ''))


def scene_of(proof):
  """the scene, and the files it names that the stress project does not have"""
  files = {'assets/textures/proof-sky.hdr': picture_file()}
  scene = Scene()
  scene.thing('Floor', (0, -0.5, -5), scale=(40, 1, 40))
  ## the scene's sun is where the picture's is
  scene.sun((0.0, 0.4226, -0.9063), proof.option('sun'), color=(1.0, 0.95, 0.86, 1.0), more=['casts_shadows = true'])
  scene.begin('Sky')
  scene.transform((0, 0, 0))
  scene.sky((0.1, 0.25, 0.7), (0.75, 0.82, 0.9), (0.22, 0.17, 0.12), more=[f'texture_asset_id = "{PICTURE}"', 'rotation = 0.0', f'intensity = {proof.option("sky_light")}'])
  for n, rough in enumerate((0.05, 0.2, 0.4, 0.65, 0.9)):
    files[f'assets/materials/proof-metal-{n}.oass'] = material(f'proof-metal-{n}', rough, 1.0)
    scene.thing(f'Metal{n}', (-5.0 + 2.5 * n, 1.0, -6.0), 'sphere', f'{STRESS}/assets/materials/proof-metal-{n}.oass', scale=(2.0, 2.0, 2.0))
  files['assets/materials/proof-matt.oass'] = material('proof-matt', 1.0, 0.0)
  scene.thing('Matt', (-7.5, 1.0, -6.0), 'sphere', f'{STRESS}/assets/materials/proof-matt.oass', scale=(2.0, 2.0, 2.0))
  scene.thing('Box', (7.5, 1.0, -6.0), scale=(1.0, 2.0, 1.0))
  for name, component in (('Post', 'post-effects'), ('Fog', 'fog')):
    if proof.option(name.lower()):
      scene.begin(name)
      scene.transform((0.0, 0.0, 0.0))
      scene.out += [f'[objects.components.{component}]', *proof.option(name.lower())]
  ## along -z and a little up, so the horizon is under the picture's middle
  scene.camera((0.0, 3.0, 10.0), (0.0, 0.12, -1.0))
  return scene, files


def run(proof):
  scene, files = scene_of(proof)
  pictures, game_view = show(proof, scene, files=files)
  ## the sun's side bars, by the colour of the picture's two halves at the horizon's height
  left, top, right, bottom = game_view
  middle = (left + right) // 2
  band = (top + (bottom - top) // 4, top + (bottom - top) * 6 // 10)
  redder = {}
  for side, (from_x, to_x) in (('left', (left, middle)), ('right', (middle, right))):
    points = [pictures[0].at(x, y) for x, y in pictures[0].points((from_x, band[0], to_x, band[1]))]
    redder[side] = sum(1 for r, g, b in points if r > 150 and g < 90 and b < 90) - sum(1 for r, g, b in points if g > 150 and r < 90 and b < 90)
  proof.check('red is to the right of the sun and green to its left', redder['right'] > 0 > redder['left'], f'red less green points: left {redder["left"]}, right {redder["right"]}')
