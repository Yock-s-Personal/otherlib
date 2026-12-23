"""What the editor holds with a project open, and how that goes over time.

A measurement: how long the project takes to open, what the process holds once it has
settled (the system's own count), and then three stretches, read every ten seconds: left
alone, the scene played, the scene stopped again. Beside the system's count are the
engine's arena and what .NET holds. Any project of the tree:
  python tools/proof/proof.py run memory/editor -c Release --set project=test-project seconds=90
"""
import time

from kit.process import memory_of

OPTIONS = {
  'project': 'tests/harness/stress-project',
  ## how long each stretch is
  'seconds': 30.0,
  ## how long the editor is left after the scene is open, before the first reading
  'settle': 20.0,
  ## a scene of the project's list taken out of the copy, to see what it costs to have listed
  'without_scene': '',
}

MB = 1048576.0


def reading(proof, editor, label, since):
  """one line of what is held now; the private bytes"""
  private, working = memory_of(editor.pid)
  engine = editor.numbers('stats', 'memory.,scripts.managed-objects,assets.loaded')
  dotnet = editor.numbers('memory')
  proof.say(f'{label:<9} {time.time() - since:5.0f} s  private {private / MB:8.1f} MB  working set {working / MB:8.1f}  arena {engine.get("memory.bytes-used", 0.0) / MB:8.1f} in {engine.get("memory.allocations-live", 0.0):8.0f}'
            f'  taken whole {engine.get("memory.large-bytes", 0.0) / MB:7.1f}  .net {dotnet.get("dotnet", 0.0) / MB:6.1f} of {dotnet.get("committed", 0.0) / MB:6.1f}  managed objects {engine.get("scripts.managed-objects", 0.0):.0f}')
  return private


def stretch(proof, editor, label, since, seconds):
  """a stretch read every ten seconds: how much the private bytes grew over it"""
  first = last = reading(proof, editor, label, since)
  end = time.time() + seconds
  while time.time() < end:
    proof.wait(min(10.0, max(end - time.time(), 0.1)))
    last = reading(proof, editor, label, since)
  proof.say(f'   {label}: {(last - first) / MB:+.1f} MB over {seconds:.0f} s')


def run(proof):
  project = proof.copy_project(proof.option('project'))
  if proof.option('without_scene'):
    name = proof.option('without_scene')
    before = project.read(project.file.rsplit('/', 1)[1])
    after = '\n'.join(line for line in before.replace('\r\n', '\n').split('\n') if f'{{ name = "{name}"' not in line)
    proof.check(f'the copy lists a scene named {name} to take out', after != before.replace('\r\n', '\n'))
    project.write(project.file.rsplit('/', 1)[1], after)

  editor = proof.editor(project)
  began = time.time()
  editor.start()
  proof.say(f'the scene was open {time.time() - began:.1f} s after the editor was started')
  proof.wait(proof.option('settle'))
  since = time.time()
  private, working = memory_of(editor.pid)
  proof.say(f'settled: private {private / MB:,.0f} MB, working set {working / MB:,.0f} MB')
  proof.picture(editor, 'the project open')

  stretch(proof, editor, 'alone', since, proof.option('seconds'))
  editor.ask('play')
  proof.wait(2.0)
  proof.check('the scene plays', 'playback=Playing' in editor.ask('state'))
  stretch(proof, editor, 'playing', since, proof.option('seconds'))
  editor.ask('stop')
  proof.wait(2.0)
  stretch(proof, editor, 'stopped', since, proof.option('seconds') / 2)

  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0, f'exit code {code}')
  proof.no_errors(editor)
