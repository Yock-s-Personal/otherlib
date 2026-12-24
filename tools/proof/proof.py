"""The proofs of the Other Environment: each shows one thing working in the real programs.

usage: python tools/proof/proof.py list
       python tools/proof/proof.py run <proof> [<proof> ...] [-c <config>] [--set name=value ...] [--keep-work]
       python tools/proof/proof.py clean

A proof is a file under proofs/, named by its place there: proofs/editor/play_and_stop.py
is 'editor/play_and_stop'. It runs the tree's own build of the config asked for (Debug
when none is), on a copy of a project, and leaves a report, its pictures and its logs in
build/proof/<proof>/<config>. The pictures are to be looked at: a proof that passed has
shown that something was drawn, not that it is right.

One proof runs at a time. A proof that takes the pointer says so before it starts.

A new proof is a new file there with:
  a docstring          its first line is what 'list' shows
  POINTER = True       only when it clicks or types: the real pointer is taken
  OPTIONS = { ... }    what --set may change, with the values used when it does not
  def run(proof):      the steps, made of what kit/run.py's Proof gives
Files a proof needs (a script, a piece of a scene) go in a folder beside it of its name.
"""
import argparse
import ctypes
import importlib.util
import os
import shutil
import sys
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
## nothing is left in the tree by a run: no compiled Python beside the sources
sys.dont_write_bytecode = True

from kit.paths import PROOF_ROOT, ProofStop, from_repo, size_of
from kit.run import Proof

PROOFS = os.path.join(HERE, 'proofs')
CONFIGS = ('Debug', 'Release', 'Profile', 'ProfileD')
RUNNING = os.path.join(PROOF_ROOT, 'running.txt')


def names():
  found = []
  for where, _, files in os.walk(PROOFS):
    for file in files:
      if file.endswith('.py') and not file.startswith('_'):
        found.append(os.path.relpath(os.path.join(where, file), PROOFS)[:-3].replace('\\', '/'))
  return sorted(found)


def load(name):
  spec = importlib.util.spec_from_file_location('proof_' + name.replace('/', '_'), os.path.join(PROOFS, *name.split('/')) + '.py')
  module = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(module)
  return module


def first_line(module):
  return (module.__doc__ or 'says nothing of itself').strip().splitlines()[0]


def options_of(module, given):
  """the proof's options with what --set changed, each kept the kind its own value is"""
  options = dict(getattr(module, 'OPTIONS', {}))
  for pair in given:
    name, _, value = pair.partition('=')
    if name not in options:
      raise ProofStop(f"it has no option '{name}'; it has: {', '.join(options) or 'none'}")
    was = options[name]
    if isinstance(was, bool):
      options[name] = value.lower() in ('1', 'true', 'yes', 'on')
    elif isinstance(was, list):
      options[name] = was + [value]
    else:
      options[name] = type(was)(value)
  return options


def is_alive(pid):
  handle = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid)
  if not handle:
    return False
  code = ctypes.c_ulong()
  ctypes.windll.kernel32.GetExitCodeProcess(handle, ctypes.byref(code))
  ctypes.windll.kernel32.CloseHandle(handle)
  return code.value == 259


def take_turn():
  """two proofs at once share the pointer and the machine's time: the second is refused"""
  if os.path.exists(RUNNING):
    with open(RUNNING) as file:
      said = file.read().split(' ', 1)
    if said[0].isdigit() and is_alive(int(said[0])):
      print(f'a proof is running already (process {said[0]}: {said[1].strip()}); one runs at a time')
      return False
  os.makedirs(PROOF_ROOT, exist_ok=True)
  with open(RUNNING, 'w') as file:
    file.write(f'{os.getpid()} {" ".join(sys.argv[1:])}')
  return True


def run_one(name, config, given, keep_work):
  module = load(name)
  takes_pointer = bool(getattr(module, 'POINTER', False))
  print(f'##### {name} [{config}]: {first_line(module)}', flush=True)
  if takes_pointer:
    print('THIS PROOF TAKES THE POINTER: leave the mouse and the keyboard until it says they are free', flush=True)
  try:
    options = options_of(module, given)
  except ProofStop as stop:
    print(f'FAIL  {name}: {stop}')
    return False
  proof = Proof(name, config, options, takes_pointer, os.path.join(PROOFS, *name.split('/')))
  try:
    module.run(proof)
  except ProofStop as stop:
    proof.check('the proof ran to its end', False, str(stop))
  except Exception:  ## a proof's own fault is a failure of that proof, said whole
    proof.check('the proof ran to its end', False, traceback.format_exc())
  return proof.finish(keep_work)


def main():
  parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
  tools = parser.add_subparsers(dest='tool', required=True)
  tools.add_parser('list')
  tools.add_parser('clean')
  run = tools.add_parser('run')
  run.add_argument('proofs', nargs='+')
  run.add_argument('-c', '--config', default='Debug', choices=CONFIGS)
  run.add_argument('--set', nargs='*', default=[], metavar='name=value', help='an option of the proof given another value')
  run.add_argument('--keep-work', action='store_true', help='the project copy and the rest of the work folder are left to be read')
  args = parser.parse_args()

  if args.tool == 'list':
    for name in names():
      module = load(name)
      print(f'{name}{"  [takes the pointer]" if getattr(module, "POINTER", False) else ""}')
      print(f'    {first_line(module)}')
      for option, value in getattr(module, 'OPTIONS', {}).items():
        print(f'    --set {option}={value}')
    return 0

  if args.tool == 'clean':
    ## only what the proofs made: anything else under build/proof is not this tool's
    for area in sorted({name.split('/')[0] for name in names()}):
      folder = os.path.join(PROOF_ROOT, area)
      if os.path.isdir(folder):
        print(f'removed {from_repo(folder)}, {size_of(folder) / 1e6:.1f} MB')
        shutil.rmtree(folder)
    return 0

  unknown = [name for name in args.proofs if name not in names()]
  if unknown:
    print(f"no proof named {', '.join(unknown)}; 'list' says which there are")
    return 2
  if not take_turn():
    return 2
  try:
    results = [run_one(name, args.config, args.set, args.keep_work) for name in args.proofs]
  finally:
    os.remove(RUNNING)
  print(f'build/proof holds {size_of(PROOF_ROOT) / 1e6:.1f} MB')
  return 0 if all(results) else 1


if __name__ == '__main__':
  sys.exit(main())
