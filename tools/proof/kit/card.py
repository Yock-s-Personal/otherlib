"""How busy the graphics card is while something is measured.

A frame's time means one thing when the card has room and another when it is the card
that holds the frame: a measurement says which. Read from nvidia-smi, twice a second; on
a machine without it nothing is said.
"""
import shutil
import subprocess


class CardLoad:
  """with CardLoad(file) as load: ...; then load.late() is (percent busy, watts) over the run's last third"""

  def __init__(self, path):
    self.path = path
    self.watcher = None

  def __enter__(self):
    if shutil.which('nvidia-smi') is not None:
      self.file = open(self.path, 'w')
      self.watcher = subprocess.Popen(['nvidia-smi', '--query-gpu=utilization.gpu,power.draw', '--format=csv,noheader,nounits', '-lms', '500'],
                                      stdout=self.file, stderr=subprocess.DEVNULL)
    return self

  def __exit__(self, *_):
    if self.watcher is not None:
      self.watcher.terminate()
      self.watcher.wait()
      self.file.close()

  def late(self):
    if self.watcher is None:
      return None
    with open(self.path) as file:
      samples = [[float(part) for part in line.split(',')] for line in file if line.count(',') == 1]
    late = samples[-max(4, len(samples) // 3):]
    if not late:
      return None
    return sum(one[0] for one in late) / len(late), sum(one[1] for one in late) / len(late)
