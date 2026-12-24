"""Where a frame's time goes, by the engine's own zones: a Tracy capture of the stress arena.

A measurement, for the Profile configuration (ProfileD has Debug's speed): the harness
plays the arena, Tracy's capture tool records it from outside, and the capture is written
out as two tables, each zone with what it calls and by itself. The zones that cost most
are said; the tables are kept beside the report.
  python tools/proof/proof.py run perf/tracy_zones -c Profile --set scale=1.5 filter=physics
Tracy's two tools are not in the tree: tracy-capture.exe and tracy-csvexport.exe, built
from extern/tracy (capture/build and csvexport/build), go in build/proof/tracy.
"""
import csv
import io
import os
import subprocess
import time

from kit.paths import PROOF_ROOT, ProofStop, from_repo
from kit.scene import FILE, STRESS, arena_at

OPTIONS = {
  ## how long is recorded, once the arena has played past its warm-up
  'seconds': 20.0,
  'warmup': 10.0,
  ## the arena made at this many times its counts: 1.0 is 5,400 bodies, 1.5 is 8,100
  'scale': 1.0,
  'top': 25,
  ## only zones whose name has this in it
  'filter': '',
}

TOOLS = os.path.join(PROOF_ROOT, 'tracy')
FRAME = 'driver::update'


def rows_of(text):
  return list(csv.DictReader(io.StringIO(text)))


def run(proof):
  if proof.config not in ('Profile', 'ProfileD'):
    raise ProofStop('the engine has its zones only in the Profile configurations: run it with -c Profile')
  capture, export = (os.path.join(TOOLS, name) for name in ('tracy-capture.exe', 'tracy-csvexport.exe'))
  if not os.path.exists(capture) or not os.path.exists(export):
    raise ProofStop(f'Tracy\'s tools are not in {from_repo(TOOLS)}: see this proof\'s own text for where they come from')

  project = proof.copy_project(STRESS)
  if proof.option('scale') != 1.0:
    arena_at(project, proof.option('scale'))
  bodies = project.read(*FILE).count('body_type = "DYNAMIC"')
  ## the harness judges its memory over two windows of 20 s after the warm-up: a run shorter than that fails its own gate
  total = proof.option('warmup') + max(proof.option('seconds') + 15.0, 45.0)
  harness = proof.harness('tests/harness/stress-config.toml', keys={'project-file': f'"{project.file}"', 'duration-seconds': f'{total:.1f}', 'warmup-seconds': f'{proof.option("warmup"):.1f}'})
  harness.start()
  if not harness.wait_for_window(300):
    raise ProofStop('the harness opened no window')
  ## the arena is loaded and has begun once the harness logs its frames
  began = time.time()
  while harness.running() and time.time() - began < 300 and '[FRAMES]' not in harness.said() + harness.output():
    time.sleep(0.5)
  proof.wait(proof.option('warmup'))

  trace = os.path.join(proof.work, 'stress.tracy')
  recorder = proof.program('tracy-capture', [capture, '-o', trace, '-f', '-a', '127.0.0.1', '-s', str(int(proof.option('seconds')))], os.path.join(proof.work, 'no-log.txt'))
  recorder.start()
  proof.wait(proof.option('seconds') / 2)
  proof.picture(harness, f'the arena of {bodies} bodies while it is recorded')
  recorded = recorder.wait_to_end(proof.option('seconds') + 120)
  proof.check('Tracy recorded the run', recorded == 0 and os.path.exists(trace), f'exit code {recorded}: {(recorder.output().strip().splitlines() or [""])[-1][-160:]}')

  ended = harness.wait_to_end(120) is not None
  code, _ = harness.close()
  proof.check('the harness ran to its end', ended and code == 0, f'exit code {code}')
  if not os.path.exists(trace):
    raise ProofStop('there is no capture to read')
  proof.say(f'the capture is {os.path.getsize(trace) / 1e6:.1f} MB (not kept)')

  ## each zone with what it calls, and by itself (-e)
  tables = {}
  for name, flags in (('zones', []), ('zones-self', ['-e'])):
    tables[name] = subprocess.run([export, *flags, trace], capture_output=True, text=True, errors='replace').stdout
    proof.keep(f'{name}.csv', tables[name])
  whole, alone = rows_of(tables['zones']), rows_of(tables['zones-self'])
  frames = next((int(row['counts']) for row in whole if row['name'] == FRAME), 0)
  proof.check('the capture has the engine\'s zones', len(whole) > 20 and frames > 0, f'{len(whole)} kinds of zone, {frames} frames ({FRAME})')
  if frames == 0:
    return

  key = lambda row: (row['name'], row['src_file'], row['src_line'])
  by_itself = {key(row): int(row['total_ns']) for row in alone}
  shown = [row for row in whole if proof.option('filter').lower() in row['name'].lower()]
  top = proof.option('top')
  proof.say(f'{bodies} bodies, {frames} frames in {proof.option("seconds"):.0f} s. each zone: ms a frame with what it calls, ms a frame by itself, calls a frame, ns a call')
  for title, order in (('by what it costs with what it calls', lambda row: -int(row['total_ns'])), ('by what it costs by itself', lambda row: -by_itself.get(key(row), 0))):
    proof.say(f'{title}:')
    for row in sorted(shown, key=order)[:top]:
      proof.say(f'  {int(row["total_ns"]) / frames / 1e6:8.3f} {by_itself.get(key(row), 0) / frames / 1e6:8.3f} {int(row["counts"]) / frames:9.1f} {int(row["mean_ns"]):9d}  {row["name"][:80]}')
  proof.no_errors(harness)
