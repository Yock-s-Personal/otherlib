"""The release package tried as a user of it would: a project made, opened, played, and packaged.

The SDK's zip (the newest in build/packages, or --set zip=<file>) is unpacked under the
proof's work folder, and everything is run with no installed SDK in reach: no folder of
one on PATH and no OTHER_ENVIRONMENT_ROOT. The SDK's oecli makes a project; it is given
a material, a script and an object as a user would write them; the SDK's oecli opens it
in the SDK's editor; Play is clicked; the editor is closed; the SDK's oecli packages the
project as a game, which is run. Nothing of the tree and nothing of an installed SDK may
be loaded by the editor or the game. The user's installed SDK is never written to.
"""
import glob
import os
import time
import zipfile

from kit.paths import REPO, ProofStop, from_repo, read, write
from kit.process import children_of, exe_of, files_of
from kit.program import Game, run_tool

POINTER = True
OPTIONS = {
  'zip': '',
  ## how long the editor is left to open the project before its picture
  'settle': 25.0,
}

NAME = 'pack-test'
SAYS = 'pack-test: the box is at'
## Play is the first of three buttons in the middle of the editor's top bar
PLAY = (-35, 11)

MATERIAL = '''material gold {
  base_color = [1.0, 0.766, 0.336, 1.0]
  roughness = 0.3
  metalness = 1.0
}
'''


def unpacked(proof):
  """the zip unpacked under the work folder; the SDK's folder"""
  packed = proof.option('zip') or max(glob.glob(os.path.join(REPO, 'build', 'packages', 'OtherEnvironment-*-windows-x64.zip')), key=os.path.getmtime, default='')
  if not os.path.isfile(packed):
    raise ProofStop('there is no SDK zip in build/packages: make one (python cli.py package -c Release -G ZIP) or name one with --set zip=<file>')
  proof.say(f'the package: {from_repo(packed)}, {os.path.getsize(packed) / 1e6:.1f} MB')
  into = os.path.join(proof.work, 'sdk')
  with zipfile.ZipFile(packed) as file:
    file.extractall(into)
  tops = os.listdir(into)
  sdk = os.path.join(into, tops[0]) if len(tops) == 1 else into
  if not os.path.exists(os.path.join(sdk, 'bin', 'oecli.exe')):
    raise ProofStop(f'the package has no bin/oecli.exe under {from_repo(sdk)}')
  return sdk


def strays_of(pid, own):
  """the files a program has loaded that are an installed SDK's, or the tree's and not under a folder of its own"""
  tree = os.path.splitdrive(REPO)[1].lower() + os.sep
  own = os.path.splitdrive(own)[1].lower() + os.sep
  return [path for path in files_of(pid) if (os.sep + 'otherenvironment' + os.sep) in path or (tree in path and own not in path)]


def run(proof):
  sdk = unpacked(proof)
  oecli = os.path.join(sdk, 'bin', 'oecli.exe')
  projects = os.path.join(proof.work, 'projects')
  os.makedirs(projects)
  folder = os.path.join(projects, NAME)

  run_tool(proof, [oecli, '--version'], cwd=projects, clean=True)
  code, _ = run_tool(proof, [oecli, 'create', NAME, '-a', 'proof'], cwd=projects, clean=True)
  scene = os.path.join(folder, 'assets', 'scenes', 'main.oscn')
  proof.check('the SDK\'s oecli made a project', code == 0 and os.path.exists(scene), f'exit code {code}')
  if not os.path.exists(scene):
    raise ProofStop('there is no project to go on with')

  ## what a user adds: a material, a script, and an object of the scene that has both
  write(os.path.join(folder, 'assets', 'materials', 'gold.oass'), MATERIAL)
  write(os.path.join(folder, 'assets', 'scripts', 'Spin.cs'), proof.own('Spin.cs'))
  write(scene, read(scene).replace('\r\n', '\n').rstrip('\n') + '\n' + proof.own('box-object.toml'))

  ## the editor is started by oecli, which waits for it: the window is the editor's
  opened = proof.program('sdk-editor', [oecli, 'open', NAME, '--wait'], os.path.join(sdk, 'logs', 'editor.log'), cwd=projects, clean=True)
  opened.start()
  editor = None
  deadline = time.time() + 90
  while editor is None and time.time() < deadline and opened.running():
    time.sleep(0.5)
    editor = next((pid for pid, name in children_of(opened.pid) if name.lower() == 'other_editor.exe'), None)
  if editor is None:
    raise ProofStop('the SDK\'s oecli started no editor:\n' + opened.output()[-2000:])
  proof.say(f'the editor is process {editor}: {exe_of(editor)}')
  proof.check('the editor is the package\'s own', exe_of(editor).lower().startswith(sdk.lower()))
  opened.pid = editor
  if not opened.wait_for_window(180):
    raise ProofStop('the editor opened no window')
  proof.wait(proof.option('settle'))
  strays = strays_of(editor, proof.work)
  proof.check('the editor loads nothing from the tree or an installed SDK', not strays, f'{len(strays)} files' + ''.join(f'\n      {path}' for path in strays[:12]))
  before = proof.picture(opened, 'the project open in the SDK editor')

  proof.click(opened, before.width // 2 + PLAY[0], PLAY[1])
  proof.wait(8.0)
  playing = proof.picture(opened, 'after Play was clicked')
  proof.check('the project\'s script runs when Play is clicked', SAYS in opened.said(), f'{opened.said().count(SAYS)} lines from it')
  moved = playing.share_differing(before)
  proof.check('the picture is another while it plays', moved > 0.002, f'{moved:.1%} of it differs')

  code, by_itself = opened.close()
  opened.keep_log()
  proof.check('the editor closed by itself', by_itself, f'oecli ended with {code}')
  proof.no_errors(opened)

  ## the project as a game that runs on its own, made by the SDK's oecli
  game = Game(proof, folder, oecli=oecli, clean=True, config='Release')
  proof.say(f'the game is {game.files} files in {os.path.basename(game.folder)}')
  game.start()
  proof.wait(8.0)
  strays = strays_of(game.pid, game.folder)
  proof.check('the game loads nothing from the tree, the SDK or an installed SDK', not strays, f'{len(strays)} files' + ''.join(f'\n      {path}' for path in strays[:12]))
  proof.picture(game, 'the packaged game')
  code, by_itself = game.close()
  proof.check('the game closed by itself', by_itself and code == 0, f'exit code {code}')
  said = game.said() + game.output()
  proof.check('the project\'s script runs in the game', SAYS in said, f'{said.count(SAYS)} lines from it')
  proof.no_errors(game)
