"""The programs a proof runs: the editor, a test harness, or any other of the tree's.

Each is run from the tree's root on a config of the proof's own, with its output and its
log in the proof's folder. A program a proof started is closed by that proof, by its own
process, and its exit code is read.
"""
import os
import re
import shutil
import subprocess
import time

from kit import window
from kit.engine_log import errors_of
from kit.paths import REPO, ProofStop, from_repo, read, write

TOOL_SOURCE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'editor-tool')
TOOL_SAYS = 'proof-tool: '


def dotnet_config(config):
  """the C# build a C++ build goes with"""
  return 'Debug' if config == 'Debug' else 'Release'


def set_key(text, key, value):
  """a config's one line for a key given a new value"""
  pattern = re.compile(rf'(?m)^{re.escape(key)}\s*=.*$')
  if len(pattern.findall(text)) != 1:
    raise ProofStop(f"the config no longer has one '{key}' line for the proof to change")
  return pattern.sub(lambda _: f'{key} = {value}', text)


def add_to_table(text, table, lines):
  """lines put at the top of a config's table, which is made at the end when it has none"""
  added = ''.join(f'{line}\n' for line in lines)
  if re.search(rf'(?m)^\[{re.escape(table)}\]\s*$', text) is None:
    return text.rstrip() + f'\n\n[{table}]\n{added}'
  return re.sub(rf'(?m)^\[{re.escape(table)}\]\s*$', lambda found: f'{found.group(0)}\n{added.rstrip()}', text, count=1)


class Program:
  """one run of a program"""

  def __init__(self, proof, name, command, log_path, env=None, cwd=REPO, clean=False):
    """clean: run as on a machine with no SDK installed (clean_environment)"""
    self.proof, self.name, self.command, self.log_path, self.cwd = proof, name, command, log_path, cwd
    self.env = dict(clean_environment() if clean else os.environ, **(env or {}))
    self.process = None
    self.exit_code = None

  def start(self):
    if os.path.exists(self.log_path):
      os.remove(self.log_path)
    self.out = open(os.path.join(self.proof.folder, f'{self.name}-output.txt'), 'wb')
    self.process = subprocess.Popen(self.command, cwd=self.cwd, env=self.env, stdout=self.out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    self.pid = self.process.pid
    self.proof.started.append(self)
    self.proof.say(f'{self.name} started, process {self.pid}')

  def running(self):
    return self.process is not None and self.process.poll() is None

  def said(self):
    """the engine's log so far"""
    return read(self.log_path) if os.path.exists(self.log_path) else ''

  def output(self):
    if not self.out.closed:
      self.out.flush()
    return read(self.out.name)

  def wait_for(self, text, seconds, after=0):
    """true once the log has the text, past a place in it; false when the time is up or the program ended"""
    deadline = time.time() + seconds
    while time.time() < deadline and self.running() and text not in self.said()[after:]:
      time.sleep(0.25)
    return text in self.said()[after:]

  def wait_for_window(self, seconds):
    deadline = time.time() + seconds
    while time.time() < deadline and self.running() and window.window_of(self.pid) is None:
      time.sleep(0.25)
    return window.window_of(self.pid) is not None

  def wait_to_end(self, seconds):
    """the exit code once the program has ended by itself, or None when the time is up"""
    try:
      self.exit_code = self.process.wait(timeout=seconds)
    except subprocess.TimeoutExpired:
      return None
    self.out.close()
    return self.exit_code

  def close(self, seconds=90):
    """the program closed as a user closes it, by its window. one that does not go is ended,
    which the proof is told: (exit code, whether it went by itself)"""
    if self.process is None:
      return None, True
    by_itself = True
    if self.running():
      window.ask_to_close(self.pid)
      if self.wait_to_end(seconds) is None:
        by_itself = False
        self.process.kill()
        self.wait_to_end(30)
    elif self.exit_code is None:
      self.wait_to_end(5)
    self.proof.say(f'{self.name}, process {self.pid}, ended with {self.exit_code}' + ('' if by_itself else ' after it was ended by the proof'))
    return self.exit_code, by_itself

  def errors(self):
    return errors_of(self.said())

  def keep_log(self):
    """a log that is under the work folder copied beside the report, and read from there after"""
    if os.path.exists(self.log_path) and os.path.commonpath([os.path.abspath(self.log_path), self.proof.work]) == self.proof.work:
      kept = os.path.join(self.proof.folder, f'{self.name}.log')
      shutil.copyfile(self.log_path, kept)
      self.log_path = kept


def clean_environment():
  """the environment of a machine with no SDK installed: no folder of one on PATH and no
  root named. an installed SDK hides what a package lacks: its programs find its DLLs"""
  env = dict(os.environ)
  env['PATH'] = os.pathsep.join(part for part in env.get('PATH', '').split(os.pathsep) if 'otherenvironment' not in part.lower())
  env.pop('OTHER_ENVIRONMENT_ROOT', None)
  return env


def run_tool(proof, command, cwd=REPO, clean=False, seconds=1200):
  """a program run to its end and said in the report: its exit code and what it wrote"""
  done = subprocess.run(command, cwd=cwd, env=clean_environment() if clean else None, capture_output=True, text=True, errors='replace', timeout=seconds, stdin=subprocess.DEVNULL)
  said = (done.stdout + done.stderr).strip()
  proof.say(f'{os.path.basename(command[0])} {" ".join(str(part) for part in command[1:])}  ->  {done.returncode}')
  for line in said.splitlines()[-12:]:
    proof.say('      ' + line[:220])
  return done.returncode, said


def oecli_of(proof):
  """this tree's oecli of the proof's configuration"""
  return os.path.join(REPO, 'build', 'other-cli', proof.config, 'oecli.exe')


class Game(Program):
  """a project's copy packaged by oecli as a game that runs on its own, and that game.

  the package is made under the work folder; the game is run from its own folder, as a
  player runs it, and its log is kept beside the report when it has closed
  """

  def __init__(self, proof, project_folder, oecli=None, clean=False, config_lines=None, env=None, config=None):
    out = os.path.join(proof.work, 'package')
    code, said = run_tool(proof, [oecli or oecli_of(proof), 'compile', project_folder, '-o', out, '-c', config or proof.config], clean=clean)
    games = [os.path.join(where, name) for where, _, names in os.walk(out) for name in names if name.endswith('.exe')] if os.path.isdir(out) else []
    proof.check('oecli compile made the game', code == 0 and len(games) > 0, f'exit code {code}')
    if not games:
      raise ProofStop('there is no game to run')
    games.sort(key=lambda path: path.count(os.sep))
    self.folder = os.path.dirname(games[0])
    title = os.path.basename(games[0])[:-4]
    self.files = sum(len(names) for _, _, names in os.walk(self.folder))
    config_path = os.path.join(self.folder, f'{title}.toml')
    if config_lines:
      text = read(config_path).replace('\r\n', '\n')
      for table, lines in config_lines.items():
        text = add_to_table(text, table, lines)
      write(config_path, text)
    super().__init__(proof, 'game', [games[0]], os.path.join(self.folder, 'logs', f'{title}.log'), env=env, cwd=self.folder, clean=clean)

  def start(self, seconds=120):
    """started, and waited for until its scene is the active one"""
    super().start()
    if not self.wait_for_window(seconds) or not self.wait_for('Project starting scene ID:', seconds):
      self.keep_log()
      raise ProofStop('the game did not start its scene: ' + ('it is still running' if self.running() else f'it ended with {self.process.poll()}'))

  def close(self, seconds=90):
    closed = super().close(seconds)
    self.keep_log()
    return closed


class Editor(Program):
  """the editor of this tree on a copy of a project, with the proof's tool in it.

  the config is the editor's own, read and not written, with the lines changed that name
  the project, the log and the layout. the tool is one of the Scene View's (editor-tool):
  a proof asks it to select, to look, to play and to stop, and it answers in the log
  """

  def __init__(self, proof, project, uncapped=False, config_lines=None, window=False):
    """window: the tool is also a small window of the editor, for a proof that closes the Scene View"""
    work = proof.work
    log_path = os.path.join(proof.folder, 'editor.log')
    write(os.path.join(work, 'boot.ocmd'), f'project load "{project.file}"\n')
    layout = os.path.join(work, 'editor-layout.ini')
    write(layout, ('[Window][Proof]\nPos=1500,900\nSize=160,40\nCollapsed=0\n\n' if window else '') + read(os.path.join(REPO, 'resources', 'ui', 'editor-layout.ini')))

    text = read(os.path.join(REPO, 'resources', 'editor-config.toml'))
    text = set_key(text, 'boot-file', f'"{from_repo(os.path.join(work, "boot.ocmd"))}"')
    text = set_key(text, 'core-log-file', f'"{from_repo(log_path)}"')
    text = set_key(text, 'ui-layout-ini', f'"{from_repo(layout)}"')
    if uncapped:
      ## no limit: a held frame rate hides what a frame costs
      text = add_to_table(text, 'application', ['frame-rate-limit = 0'])
    if window:
      text = add_to_table(text, 'ui', ['open-windows = [ "proof-window" ]'])
    for table, lines in (config_lines or {}).items():
      text = add_to_table(text, table, lines)

    tool = self.build_tool(proof)
    listed = re.search(r'(?ms)^dotnet-modules\s*=\s*\[(.*?)\]', text)
    if listed is None:
      raise ProofStop('the editor config no longer lists its dotnet-modules for the proof to add its tool to')
    text = text.replace(listed.group(0), f'dotnet-modules = [\n  {listed.group(1).strip()},\n  "{from_repo(tool)}"\n]')
    config_path = os.path.join(work, 'editor.toml')
    write(config_path, text)

    self.ask_path = os.path.join(work, 'ask.txt')
    self.asked = 0
    exe = os.path.join(REPO, 'build', 'other-editor', proof.config, 'other_editor.exe')
    super().__init__(proof, 'editor', [exe, from_repo(config_path)], log_path, env={'OTHER_PROOF_ASK': self.ask_path})

  @staticmethod
  def build_tool(proof):
    """the tool built against this tree's C# libraries; its file"""
    source = os.path.join(proof.work, 'editor-tool')
    shutil.copytree(TOOL_SOURCE, source)
    out = os.path.join(proof.work, 'editor-tool-built')
    build = dotnet_config(proof.config)
    built = subprocess.run(['dotnet', 'build', os.path.join(source, 'ProofTool.csproj'), '-c', build, '-o', out, '-nologo', '-v:quiet',
                            f'-p:OtherBuild={os.path.join(REPO, "build")}'], capture_output=True, text=True)
    if built.returncode != 0:
      raise ProofStop('the proof\'s editor tool did not build:\n' + built.stdout[-3000:])
    return os.path.join(out, 'ProofTool.dll')

  def start(self, seconds=420):
    """started, and waited for until its scene is open and the tool answers"""
    super().start()
    if not self.wait_for(f'{TOOL_SAYS}ready', seconds):
      raise ProofStop('the editor did not open the project\'s scene: ' + ('it is still running' if self.running() else 'it ended'))

  def ask(self, command, rest=''):
    """one thing asked of the tool; what it answered"""
    self.asked += 1
    marker = f'{TOOL_SAYS}{self.asked} '
    ## the tool may have the file open to read the last thing asked: tried again
    for attempt in range(40):
      try:
        write(self.ask_path, f'{self.asked} {command} {rest}'.strip())
        break
      except PermissionError:
        if attempt == 39:
          raise
        time.sleep(0.05)
    deadline = time.time() + 30
    while time.time() < deadline and self.running():
      for line in reversed(self.said().splitlines()):
        if marker in line:
          return line.split(marker, 1)[1].split(' | ')[0].strip()
      time.sleep(0.1)
    raise ProofStop(f'the editor did not answer: {command} {rest}')

  def numbers(self, command, rest=''):
    """an answer of name=number pairs (frame, stats, memory) as a dict; what is not a number is left out"""
    found = {}
    for pair in self.ask(command, rest).split()[1:]:
      name, _, value = pair.partition('=')
      try:
        found[name] = float(value)
      except ValueError:
        pass
    return found

  def frame(self, settle=3.0, windows=''):
    """the middle of five readings of the engine's frame numbers, each of about half a second of frames"""
    time.sleep(settle)
    readings = []
    for _ in range(5):
      time.sleep(0.6)
      readings.append(self.numbers('frame', windows))
    readings.sort(key=lambda one: one['ms'])
    return readings[2]


class Harness(Program):
  """the tree's test harness on a config made from one of its own"""

  def __init__(self, proof, config_file, keys, tables=None, env=None):
    log_path = os.path.join(proof.folder, 'engine.log')
    self.report_path = os.path.join(proof.folder, 'harness-report.json')
    text = read(os.path.join(REPO, config_file))
    text = set_key(text, 'core-log-file', f'"{from_repo(log_path)}"\nlog-frame-statistics = true')
    text = set_key(text, 'report-path', f'"{from_repo(self.report_path)}"')
    for key, value in keys.items():
      text = set_key(text, key, value)
    for table, lines in (tables or {}).items():
      text = add_to_table(text, table, lines)
    config_path = os.path.join(proof.work, 'harness.toml')
    write(config_path, text)
    exe = os.path.join(REPO, 'build', 'tests', 'harness', proof.config, 'other_soak.exe')
    super().__init__(proof, 'harness', [exe, from_repo(config_path)], log_path, env=env)
