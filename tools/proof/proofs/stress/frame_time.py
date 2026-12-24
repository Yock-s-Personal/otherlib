"""What a frame of the stress arena costs, with the engine's own numbers and a picture.

Shows: the harness runs the arena to its end with no error and its own gates held; and
says the frame's time, how busy the graphics card was, and where the time went (physics,
scripts, drawing). A measurement, so run it in Release for a number that means something:
  python tools/proof/proof.py run stress/frame_time -c Release --set scale=1.5
"""
import json
import os
import time

from kit.card import CardLoad
from kit.engine_log import frame_lines
from kit.paths import read
from kit.scene import FILE as SCENE, arena_at

OPTIONS = {
  ## the arena made at this many times its counts: 1.0 is 5,400 bodies, 1.5 is 8,100
  'scale': 1.0,
  'seconds': 60.0,
  'warmup': 10.0,
  ## lines for the config's tables, one a --set: --set physics=step-beside-frame=false
  'physics': [],
  'rendering': [],
}

SAID = {
  'physics': ('scene.physics', 'physics.step', 'physics.step-wait', 'physics.steps', 'physics.bodies-awake'),
  'scripts': ('scene.scripts-lua', 'scene.scripts-csharp'),
  'drawing': ('draw.prepare', 'draw.views', 'draw.present', 'draw.gpu', 'draw.calls', 'draw.triangles', 'draw.views-drawn', 'draw.frame-sends'),
}


def with_probe(scene, object_text):
  """the scene with one more object, whose script writes the engine's numbers to a file"""
  ids = [int(line[5:]) for line in scene.splitlines() if line.startswith('id = ')]
  return scene.rstrip('\n') + '\n' + object_text.format(id=max(ids) + 1)


def lines_of(pairs):
  return [f'{pair.partition("=")[0]} = {pair.partition("=")[2]}' for pair in pairs]


def run(proof):
  project = proof.copy_project('tests/harness/stress-project')
  if proof.option('scale') != 1.0:
    arena_at(project, proof.option('scale'))
  project.write(['assets', 'scripts', 'StatsProbe.cs'], proof.own('StatsProbe.cs'))
  project.change(SCENE, lambda scene: with_probe(scene, proof.own('probe-object.toml')))
  bodies = project.read(*SCENE).count('body_type = "DYNAMIC"')

  stats_path = os.path.join(proof.folder, 'stats.jsonl')
  harness = proof.harness('tests/harness/stress-config.toml',
                          keys={'project-file': f'"{project.file}"', 'duration-seconds': f'{proof.option("seconds"):.1f}', 'warmup-seconds': f'{proof.option("warmup"):.1f}'},
                          tables={'physics': lines_of(proof.option('physics')), 'rendering': lines_of(proof.option('rendering'))},
                          env={'OTHER_PROOF_STATS_OUT': stats_path})

  ## the picture is taken once the arena has played past its warm-up and half its time
  picture_at = (proof.option('warmup') + proof.option('seconds') / 2) / 2
  seen = None
  with CardLoad(os.path.join(proof.folder, 'card.csv')) as card:
    harness.start()
    deadline = time.time() + proof.option('warmup') + proof.option('seconds') + 600
    while harness.running() and time.time() < deadline:
      if seen is None and os.path.exists(stats_path) and read(stats_path).count('\n') >= picture_at:
        seen = proof.picture(harness, f'the arena of {bodies} bodies')
      time.sleep(0.5)
    ended = not harness.running()
    code, _ = harness.close()

  proof.check('the harness ran to its end', ended and os.path.exists(harness.report_path), f'exit code {code}')
  proof.check('a picture was taken while it ran', seen is not None)
  if os.path.exists(harness.report_path):
    report = json.loads(read(harness.report_path))
    times = report['frame-times-ms']
    proof.say(f'{bodies} bodies: {times["avg"]:.2f} ms a frame ({1000 / times["avg"]:.1f} a second), p95 {times["p95"]:.2f}, longest {times["max"]:.2f}')
    proof.check('the harness\'s own gates held', report['pass'], 'its verdict is in harness-report.json')
  load = card.late()
  if load is not None:
    proof.say(f'   the card: {load[0]:.0f}% busy, {load[1]:.0f} W over the last third of the run')
  frames = frame_lines(harness.said() + harness.output())
  if frames:
    late = frames[-max(2, len(frames) // 3):]
    proof.say(f'   frames at the end: {sum(f[0] for f in late) / len(late):.2f} ms each: update {sum(f[1] for f in late) / len(late):.2f}, render {sum(f[2] for f in late) / len(late):.2f}')
  stats = [json.loads(line) for line in read(stats_path).splitlines() if line.strip()] if os.path.exists(stats_path) else []
  if stats:
    ## the second half of the lines: the arena past its start
    late = stats[len(stats) // 2:]
    for group, names in SAID.items():
      proof.say(f'   {group}: ' + ', '.join(f'{name.split(".", 1)[1]} {sum(one.get(name, 0.0) for one in late) / len(late):.2f}' for name in names))
  proof.no_errors(harness)
