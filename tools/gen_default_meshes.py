"""Writes the engine's default meshes into resources/meshes/, a small .glb each.

  python tools/gen_default_meshes.py

  box       1 x 1 x 1
  sphere    radius 0.5
  capsule   radius 0.5, 2 tall (a straight part of 1 between two round ends)
  cylinder  radius 0.5, 1 tall
  cone      radius 0.5 at its foot, 1 tall
  rect      1 x 1, upright, facing +Z
  plane     1 x 1, flat, facing +Y
  torus     0.5 to its outer edge, its tube 0.15 thick

Each is centred on the origin with +Y up, and has normals and texture coordinates. The
box, the sphere and the capsule are the size of the physics shapes of the same names at
their defaults, so an object drawn as one and colliding as one needs only its scale.

Deterministic: the same files come out each time, so run it only after changing a shape
here, and commit what it writes.
"""
import json
import math
import os
import struct

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(REPO_ROOT, "resources", "meshes")

AROUND = 32  ## steps round a turn
ROUND_END = 8  ## steps from a ball's middle to its pole


class Mesh:
  def __init__(self):
    self.positions = []
    self.normals = []
    self.uvs = []
    self.indices = []

  def point(self, position, normal, uv):
    self.positions.append(tuple(position))
    self.normals.append(tuple(normal))
    self.uvs.append(tuple(uv))
    return len(self.positions) - 1

  def triangle(self, a, b, c):
    """added facing the way its points' normals do; one with no area is left out"""
    pa, pb, pc = self.positions[a], self.positions[b], self.positions[c]
    faces = cross(sub(pb, pa), sub(pc, pa))
    if dot(faces, faces) < 1e-16:
      return
    meant = add(add(self.normals[a], self.normals[b]), self.normals[c])
    if dot(faces, meant) < 0.0:
      b, c = c, b
    self.indices += [a, b, c]

  def grid(self, across, down, at):
    """a sheet of across x down squares; at(u, v) gives a point's position, normal and uv"""
    first = len(self.positions)
    for row in range(down + 1):
      for column in range(across + 1):
        self.point(*at(column / across, row / down))
    for row in range(down):
      for column in range(across):
        a = first + row * (across + 1) + column
        b = a + 1
        c = a + across + 1
        d = c + 1
        self.triangle(a, b, d)
        self.triangle(a, d, c)


def add(a, b):
  return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
  return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
  return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def turned(mesh, outline):
  """an outline turned round the Y axis. each of its stretches is a list of points, a
  point being (how far out, how high, the normal's part outward, the normal's part up);
  a new stretch begins where the surface has an edge"""
  lengths = [sum(math.dist(s[i][:2], s[i + 1][:2]) for i in range(len(s) - 1)) for s in outline]
  whole = sum(lengths)
  begun = 0.0
  for stretch, length in zip(outline, lengths):
    along = [0.0]
    for i in range(len(stretch) - 1):
      along.append(along[-1] + math.dist(stretch[i][:2], stretch[i + 1][:2]))

    def at(u, v, stretch=stretch, along=along, begun=begun):
      index = round(v * (len(stretch) - 1))
      out, high, normal_out, normal_up = stretch[index]
      angle = 2.0 * math.pi * u
      position = (out * math.cos(angle), high, out * math.sin(angle))
      normal = (normal_out * math.cos(angle), normal_up, normal_out * math.sin(angle))
      return position, normal, (u, (begun + along[index]) / whole)

    mesh.grid(AROUND, len(stretch) - 1, at)
    begun += length


def arc(radius, centre_height, from_angle, to_angle, steps):
  """points of a quarter or half circle in the outline's plane; an angle of 0 points up"""
  points = []
  for i in range(steps + 1):
    angle = from_angle + (to_angle - from_angle) * i / steps
    points.append((radius * math.sin(angle), centre_height + radius * math.cos(angle), math.sin(angle), math.cos(angle)))
  return points


def flat(mesh, corner, right, up, normal):
  """a flat piece with its corner, its two sides and the way it faces"""
  def at(u, v):
    return add(corner, add(tuple(u * x for x in right), tuple((1.0 - v) * x for x in up))), normal, (u, v)
  mesh.grid(1, 1, at)


def box():
  mesh = Mesh()
  for normal, right, up in (((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
                            ((1, 0, 0), (0, 0, -1), (0, 1, 0)), ((-1, 0, 0), (0, 0, 1), (0, 1, 0)),
                            ((0, 1, 0), (1, 0, 0), (0, 0, -1)), ((0, -1, 0), (1, 0, 0), (0, 0, 1))):
    corner = tuple(0.5 * n - 0.5 * r - 0.5 * u for n, r, u in zip(normal, right, up))
    flat(mesh, corner, right, up, normal)
  return mesh


def sphere():
  mesh = Mesh()
  turned(mesh, [arc(0.5, 0.0, 0.0, math.pi, 2 * ROUND_END)])
  return mesh


def capsule():
  mesh = Mesh()
  top = arc(0.5, 0.5, 0.0, math.pi / 2, ROUND_END)
  foot = arc(0.5, -0.5, math.pi / 2, math.pi, ROUND_END)
  turned(mesh, [top + foot])
  return mesh


def cylinder():
  mesh = Mesh()
  turned(mesh, [[(0.0, 0.5, 0, 1), (0.5, 0.5, 0, 1)], [(0.5, 0.5, 1, 0), (0.5, -0.5, 1, 0)], [(0.5, -0.5, 0, -1), (0.0, -0.5, 0, -1)]])
  return mesh


def cone():
  mesh = Mesh()
  ## the side leans, so its normal does too: out by its height, up by its radius
  lean = math.hypot(1.0, 0.5)
  turned(mesh, [[(0.0, 0.5, 1.0 / lean, 0.5 / lean), (0.5, -0.5, 1.0 / lean, 0.5 / lean)], [(0.5, -0.5, 0, -1), (0.0, -0.5, 0, -1)]])
  return mesh


def rect():
  mesh = Mesh()
  flat(mesh, (-0.5, -0.5, 0.0), (1, 0, 0), (0, 1, 0), (0, 0, 1))
  return mesh


def plane():
  mesh = Mesh()
  flat(mesh, (-0.5, 0.0, 0.5), (1, 0, 0), (0, 0, -1), (0, 1, 0))
  return mesh


def torus():
  mesh = Mesh()
  tube = 0.15
  ring = 0.5 - tube

  def at(u, v):
    around, about = 2.0 * math.pi * u, 2.0 * math.pi * v
    normal = (math.cos(about) * math.cos(around), math.sin(about), math.cos(about) * math.sin(around))
    centre = (ring * math.cos(around), 0.0, ring * math.sin(around))
    return add(centre, tuple(tube * n for n in normal)), normal, (u, v)

  mesh.grid(AROUND, AROUND // 2, at)
  return mesh


def padded(data, with_byte):
  return data + with_byte * ((4 - len(data) % 4) % 4)


def glb(name, mesh):
  """the mesh as the bytes of a binary glTF 2.0 file"""
  count = len(mesh.positions)
  positions = b"".join(struct.pack("<3f", *p) for p in mesh.positions)
  normals = b"".join(struct.pack("<3f", *n) for n in mesh.normals)
  uvs = b"".join(struct.pack("<2f", *t) for t in mesh.uvs)
  indices = padded(struct.pack(f"<{len(mesh.indices)}H", *mesh.indices), b"\0")
  views, offset = [], 0
  for data, target in ((positions, 34962), (normals, 34962), (uvs, 34962), (indices, 34963)):
    views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(data), "target": target})
    offset += len(data)

  ## what the single-precision numbers in the file are, so the bounds hold them exactly
  stored = [struct.unpack("<3f", struct.pack("<3f", *p)) for p in mesh.positions]
  document = {
    "asset": {"version": "2.0", "generator": "Other Environment tools/gen_default_meshes.py"},
    "scene": 0,
    "scenes": [{"nodes": [0]}],
    "nodes": [{"name": name, "mesh": 0}],
    "meshes": [{"name": name, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "mode": 4}]}],
    "accessors": [
      {"bufferView": 0, "componentType": 5126, "count": count, "type": "VEC3",
       "min": [min(p[i] for p in stored) for i in range(3)], "max": [max(p[i] for p in stored) for i in range(3)]},
      {"bufferView": 1, "componentType": 5126, "count": count, "type": "VEC3"},
      {"bufferView": 2, "componentType": 5126, "count": count, "type": "VEC2"},
      {"bufferView": 3, "componentType": 5123, "count": len(mesh.indices), "type": "SCALAR"},
    ],
    "bufferViews": views,
    "buffers": [{"byteLength": offset}],
  }
  text = padded(json.dumps(document, separators=(",", ":")).encode("utf-8"), b" ")
  binary = positions + normals + uvs + indices
  return (struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(binary)) +
          struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(binary), b"BIN\0") + binary)


def main():
  os.makedirs(OUT_DIR, exist_ok=True)
  for name, make in (("box", box), ("sphere", sphere), ("capsule", capsule), ("cylinder", cylinder),
                     ("cone", cone), ("rect", rect), ("plane", plane), ("torus", torus)):
    mesh = make()
    path = os.path.join(OUT_DIR, f"{name}.glb")
    with open(path, "wb") as file:
      file.write(glb(name, mesh))
    print(f"wrote {path}: {len(mesh.positions)} points, {len(mesh.indices) // 3} triangles")


if __name__ == "__main__":
  main()
