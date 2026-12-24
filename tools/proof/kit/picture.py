"""A picture of a window, and what can be asked of it without a person.

A picture is kept so that it is looked at: no check here says that what is drawn is right.
The checks say the two things a machine can: that something is drawn at all, and that two
pictures differ or do not.
"""
import struct
import zlib

## pixels are read on a grid this far apart: a look at every one would take seconds
GRID = 8


class Picture:
  """width by height pixels, three bytes each, the top row first"""

  def __init__(self, width, height, rgb):
    self.width, self.height, self.rgb = width, height, rgb

  def at(self, x, y):
    place = (y * self.width + x) * 3
    return self.rgb[place], self.rgb[place + 1], self.rgb[place + 2]

  def points(self, region=None):
    """the grid's points inside a region (left, top, right, bottom), or inside the whole"""
    left, top, right, bottom = region if region is not None else (0, 0, self.width, self.height)
    for y in range(max(0, top), min(self.height, bottom), GRID):
      for x in range(max(0, left), min(self.width, right), GRID):
        yield x, y

  def spread(self, region=None):
    """how far the brightest of the points is from the darkest, in the channel where that is most"""
    lowest, highest = [255, 255, 255], [0, 0, 0]
    for x, y in self.points(region):
      for channel, value in enumerate(self.at(x, y)):
        lowest[channel] = min(lowest[channel], value)
        highest[channel] = max(highest[channel], value)
    return max(high - low for high, low in zip(highest, lowest))

  def is_flat(self, region=None):
    """one colour all over: a window that drew nothing, or was not there to be pictured"""
    return self.spread(region) < 12

  def share_unlike_most(self, region=None, by=24):
    """the share of the points that are not the colour most of them are, from 0 to 1: near
    nothing for a view that shows only its background"""
    counted = {}
    points = [self.at(x, y) for x, y in self.points(region)]
    for colour in points:
      ## colours a little apart are counted as one
      key = tuple(channel // 8 for channel in colour)
      counted[key] = counted.get(key, 0) + 1
    if not points:
      return 0.0
    most = tuple(channel * 8 + 4 for channel in max(counted, key=counted.get))
    return sum(1 for colour in points if max(abs(mine - theirs) for mine, theirs in zip(colour, most)) > by) / len(points)

  def share_differing(self, other, region=None, by=24):
    """the share of the points whose colour is not the other picture's, from 0 to 1"""
    if (self.width, self.height) != (other.width, other.height):
      return 1.0
    many = differing = 0
    for x, y in self.points(region):
      many += 1
      if max(abs(mine - theirs) for mine, theirs in zip(self.at(x, y), other.at(x, y))) > by:
        differing += 1
    return differing / many if many else 0.0

  def save(self, path):
    """written as a PNG, by hand: the kit needs nothing but Python"""
    row = self.width * 3
    rows = b''.join(b'\x00' + self.rgb[at:at + row] for at in range(0, row * self.height, row))

    def chunk(kind, data):
      return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    with open(path, 'wb') as file:
      file.write(b'\x89PNG\r\n\x1a\n')
      file.write(chunk(b'IHDR', struct.pack('>IIBBBBB', self.width, self.height, 8, 2, 0, 0, 0)))
      file.write(chunk(b'IDAT', zlib.compress(rows, 6)))
      file.write(chunk(b'IEND', b''))
