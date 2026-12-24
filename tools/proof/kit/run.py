"""One run of one proof: what a proof's run() is given.

The run has one folder, build/proof/<proof>/<config>, emptied when it starts. Under it is
'work': the project's copy, a packaged game, the proof's own configs. That is removed when
the run ends, so what stays is the report, the pictures and the logs, and of a long log
only its start, its end and its warnings and errors when the proof passed.
"""
import os
import shutil
import time

from kit import window
from kit.engine_log import cut_down, kinds_of
from kit.paths import PROOF_ROOT, ProofStop, from_repo, read, write
from kit.program import Editor, Game, Harness, Program, run_tool
from kit.project import copy_project


class Proof:

  def __init__(self, name, config, options, takes_pointer, own_folder):
    self.name, self.config, self.options, self.takes_pointer, self.own_folder = name, config, options, takes_pointer, own_folder
    self.folder = os.path.join(PROOF_ROOT, *name.split('/'), config.lower())
    self.work = os.path.join(self.folder, 'work')
    self.lines = []
    self.checks = []
    self.started = []
    self.pictures = 0
    self.pointer_taken = False
    shutil.rmtree(self.folder, ignore_errors=True)
    os.makedirs(self.work)

  def say(self, text):
    self.lines.append(text)
    print(text, flush=True)

  def check(self, what, passed, detail=''):
    """one thing the proof shows, said with whether it held"""
    self.checks.append(bool(passed))
    self.say(f'{"PASS" if passed else "FAIL"}  {what}' + (f': {detail}' if detail else ''))
    return bool(passed)

  def option(self, name):
    return self.options[name]

  def wait(self, seconds):
    time.sleep(seconds)

  def own(self, file):
    """the text of a file the proof keeps beside itself, in the folder of its name"""
    return read(os.path.join(self.own_folder, file)).replace('\r\n', '\n')

  def copy_project(self, source, leave_out=()):
    """a copy of a project of the tree to work on, as kit.project.copy_project"""
    project = copy_project(source, self.work, leave_out)
    self.say(f'working on a copy of {source}: {from_repo(project.folder)}')
    return project

  def editor(self, project, uncapped=False, config_lines=None, window=False):
    """the editor on a project's copy, not yet started; config_lines are {table: [lines]} added to
    its config; window: the tool is also a window, for a proof that closes the Scene View"""
    return Editor(self, project, uncapped, config_lines, window)

  def harness(self, config_file, keys, tables=None, env=None):
    """the test harness on one of its configs with keys given new values, not yet started"""
    return Harness(self, config_file, keys, tables, env)

  def game(self, project_folder, oecli=None, clean=False, config_lines=None, env=None):
    """a project packaged by oecli (this tree's, unless another is given) as a game, not yet started"""
    return Game(self, project_folder, oecli, clean, config_lines, env)

  def program(self, name, command, log_path, env=None, cwd=None, clean=False):
    """any other program, not yet started"""
    return Program(self, name, command, log_path, env, *([cwd] if cwd else []), clean=clean)

  def run_tool(self, command, cwd=None, clean=False, seconds=1200):
    """a program run to its end: (its exit code, what it wrote), said in the report"""
    return run_tool(self, command, *([cwd] if cwd else []), clean=clean, seconds=seconds)

  def keep(self, name, content):
    """a file kept beside the report"""
    write(os.path.join(self.folder, name), content)
    return os.path.join(self.folder, name)

  def picture(self, program, label):
    """a picture of the program's window, kept in the proof's folder to be looked at"""
    seen = window.take(program.pid)
    if seen is None:
      self.check(f'a picture of {label}', False, f'{program.name} has no window to picture')
      raise ProofStop('there is no window to go on with')
    self.pictures += 1
    path = os.path.join(self.folder, f'{self.pictures:02d}-{label.replace(" ", "-").replace(",", "")}.png')
    seen.save(path)
    self.check(f'something is drawn, {label}', not seen.is_flat(), f'LOOK AT {from_repo(path)}')
    return seen

  def in_picture(self, program, screen_region):
    """a region the program gave as the screen has it, as its window's picture has it"""
    return window.from_screen(program.pid, screen_region)

  def take_pointer(self, program):
    """said before the first click or key: from here the real pointer and keyboard are the proof's"""
    if not self.takes_pointer:
      raise ProofStop('this proof clicks or types and does not say POINTER = True')
    if not self.pointer_taken:
      self.pointer_taken = True
      self.say('THE POINTER IS TAKEN: the mouse and the keyboard are the proof\'s until it says they are free')
    return program.pid

  def click(self, program, x, y, held=()):
    window.click(self.take_pointer(program), x, y, held=held)

  def double_click(self, program, x, y):
    window.double_click(self.take_pointer(program), x, y)

  def double_click(self, program, x, y):
    window.double_click(self.take_pointer(program), x, y)

  def press(self, program, key):
    window.press(self.take_pointer(program), key)

  def no_errors(self, program):
    """the program's log has no error. there is no way to allow one"""
    errors = program.errors()
    self.check(f'no error in the log of {program.name}', not errors, f'{len(errors)} lines are errors')
    for said, count in kinds_of(errors)[:12]:
      self.say(f'      {count} x {said[:220]}')

  def finish(self, keep_work):
    """every program still running is ended, the work folder removed, the report written"""
    for program in self.started:
      if program.running():
        program.process.kill()
        program.wait_to_end(30)
        self.say(f'{program.name}, process {program.pid}, was still running at the end and was ended')
    if self.pointer_taken:
      self.say('THE POINTER IS FREE')
    if not keep_work:
      shutil.rmtree(self.work, ignore_errors=True)
    passed = bool(self.checks) and all(self.checks)
    if passed:
      for program in self.started:
        cut_down(program.log_path)
    self.say(f'##### {self.name} [{self.config}]: {"PASSED" if passed else "FAILED"}, {sum(self.checks)} of {len(self.checks)} checks held')
    write(os.path.join(self.folder, 'report.txt'), '\n'.join(self.lines) + '\n')
    return passed
