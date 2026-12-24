"""A copy of a project for a proof to work on.

The project itself is never written: a proof changes its copy. The copy leaves out what
builds and the editor left behind, and whatever folders of data the proof says it does
not read, so that it is small and is the project as a fresh checkout has it.
"""
import os
import re
import shutil

from kit.paths import REPO, ProofStop, from_repo, must_be_ours, read, write

## what a build or the editor made, and not the project
LEFT_OUT = ('bin', 'obj', '.vs', '.other', 'packages', 'logs')
## the files of a project that name its other files
NAMING = ('.toml', '.oscn', '.oass')


class Project:
  """a copy of a project: its folder, and its project file as the engine is given it"""

  def __init__(self, source, folder, file):
    self.source, self.folder = source, folder
    self.name = os.path.basename(folder)
    self.file = from_repo(os.path.join(folder, file))

  def naming_the_copy(self, text):
    """a text that names the project's files made to name the copy's"""
    there = from_repo(self.folder)
    if '/' in self.source:
      return text.replace(self.source, there)
    ## a project one folder deep is named like many other things: only as a whole path or its start
    return re.sub(rf'"{re.escape(self.source)}(?=[/"])', lambda _: f'"{there}', text)

  def named_from_beside(self):
    """every file of the copy made to name the copy's files from the folder beside it
    ('stress-project/assets/...'), as test-project's do. a project that is packaged must:
    the package holds the project's folder, and not the tree it was in"""
    for where, _, names in os.walk(self.folder):
      for name in names:
        if name.endswith(NAMING):
          path = os.path.join(where, name)
          text = read(path)
          if from_repo(self.folder) in text:
            write(path, text.replace(from_repo(self.folder), self.name))

  def path(self, *parts):
    return os.path.join(self.folder, *parts)

  def read(self, *parts):
    return read(self.path(*parts))

  def write(self, parts, content):
    """a file of the copy written; parts is its place under the copy, a name or a list of them"""
    write(self.path(*([parts] if isinstance(parts, str) else parts)), content)

  def change(self, parts, how):
    """a file of the copy put through a function of its text"""
    parts = [parts] if isinstance(parts, str) else parts
    self.write(parts, how(self.read(*parts).replace('\r\n', '\n')))


def copy_project(source, into, leave_out=()):
  """the project at a place in the tree (as 'tests/harness/stress-project') copied into a
  folder, with the copy's files naming the copy and not the project"""
  source = source.strip('/')
  origin = os.path.join(REPO, source)
  files = [name for name in os.listdir(origin) if name.endswith('.toml')] if os.path.isdir(origin) else []
  if len(files) != 1:
    raise ProofStop(f'{source} is not a project: it has {len(files)} project files')
  folder = must_be_ours(os.path.join(into, os.path.basename(source)))
  shutil.copytree(origin, folder, ignore=shutil.ignore_patterns(*LEFT_OUT, *leave_out))

  project = Project(source, folder, files[0])
  rewritten = 0
  for where, _, names in os.walk(folder):
    for name in names:
      path = os.path.join(where, name)
      if name.endswith('.csproj'):
        ## the engine's C# libraries are named from the project's own place in the tree
        text = read(path)
        changed = re.sub(r'(?:\.\.\\)+build\\', lambda _: os.path.join(REPO, 'build') + '\\', text)
      elif name.endswith(NAMING):
        text = read(path)
        changed = project.naming_the_copy(text)
      else:
        continue
      if changed != text:
        write(path, changed)
        rewritten += 1
  if rewritten == 0:
    raise ProofStop(f'no file of the copy of {source} named the project: the copy would run the project itself')
  return project
