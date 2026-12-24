"""What the engine's log says.

There is no list of errors a proof expects: an error in the log fails the proof, whatever
it is. A proof that meets one it thinks harmless has found something to tell, not to hide.
"""
import os
import re

## a log past this is cut down when its proof passed
MOST_KEPT = 2_000_000
HEAD, TAIL = 300, 2000


def errors_of(text):
  """the lines of a log that are errors"""
  return [line for line in text.splitlines() if '[error]' in line or '[critical]' in line]


def kinds_of(lines):
  """error lines without their time, each with how often it came, the most frequent first"""
  counted = {}
  for line in lines:
    said = re.sub(r'^(\[[^\]]*\]\s*)+', '', line)
    counted[said] = counted.get(said, 0) + 1
  return sorted(counted.items(), key=lambda one: -one[1])


def frame_lines(text):
  """the frame statistics a program logs with log-frame-statistics on: (ms a frame, update, render)"""
  found = re.findall(r'\[FRAMES\] [\d.]+ a second, ([\d.]+) ms each \(longest [\d.]+\): update ([\d.]+), render ([\d.]+)', text)
  return [(float(frame), float(update), float(render)) for frame, update, render in found]


def cut_down(path):
  """a long log made short: its start, its end, and every warning and error between. the
  engine says each object it loads, tens of MB a run, and a proof that passed needs none
  of that; one that failed keeps its logs whole (run.py)"""
  if not os.path.exists(path) or os.path.getsize(path) <= MOST_KEPT:
    return
  with open(path, encoding='utf-8', errors='replace') as file:
    lines = file.read().splitlines()
  middle = [line for line in lines[HEAD:-TAIL] if '[warning]' in line or '[error]' in line or '[critical]' in line]
  note = f'##### cut by the proof kit: {len(lines) - HEAD - TAIL - len(middle)} lines between here and the last {TAIL} are gone; the warnings and errors among them follow'
  with open(path, 'w', encoding='utf-8') as file:
    file.write('\n'.join(lines[:HEAD] + [note] + middle + ['##### the last lines'] + lines[-TAIL:]) + '\n')
