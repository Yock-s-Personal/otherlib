"""A project packaged by this tree's oecli runs as a game on its own, and tells its scripts the right time.

Shows: `oecli compile` makes a game of the stress project's copy; the game starts its
scene from its own folder with no SDK installed in reach, draws it, loads nothing from
the tree, and closes by itself; and its scripts are told a second for every second that
passes (a script that turns a thing by Time.DeltaTime turns it too fast by what is said
here when they are not).
"""
import os

from kit.paths import REPO
from kit.process import files_of
from kit.scene import FILE as SCENE

OPTIONS = {
  ## how long the game plays before its picture
  'seconds': 12.0,
}

SOUND = 'test-project/assets/audio/141695__copyc4t__levelup.wav'
## what the game says of its frames once a second, with log-frame-statistics on
TOLD = 'told to the scene: '


def strays_of(game):
  """the files the game has loaded that are an installed SDK's, or the tree's and not its own folder's"""
  tree = os.path.splitdrive(REPO)[1].lower() + os.sep
  own = os.path.splitdrive(game.folder)[1].lower() + os.sep
  return [path for path in files_of(game.pid) if (os.sep + 'otherenvironment' + os.sep) in path or (tree in path and own not in path)]


def run(proof):
  project = proof.copy_project('tests/harness/stress-project')
  ## a package holds the project's folder and not the tree: what the project and its
  ##  scenes name from the tree's root is not found by the compiler or by the game
  project.named_from_beside()
  ## the arena plays a sound of test-project, which a package of the stress project does
  ##  not hold: the copy is given the sound, and its scene names the copy's
  with open(os.path.join(REPO, SOUND), 'rb') as file:
    project.write(['assets', 'audio', os.path.basename(SOUND)], file.read())
  project.change(SCENE, lambda text: text.replace(SOUND, f'{project.name}/assets/audio/{os.path.basename(SOUND)}'))
  proof.check('the copy names nothing of test-project', 'test-project/' not in project.read(*SCENE))
  game = proof.game(project.folder, clean=True, config_lines={'application': ['log-frame-statistics = true']})
  proof.say(f'the game is {game.files} files in {os.path.basename(game.folder)}')
  game.start()
  proof.wait(proof.option('seconds'))
  proof.picture(game, 'the game')
  strays = strays_of(game)
  proof.check('the game loads nothing from the tree or an installed SDK', not strays, f'{len(strays)} files' + ''.join(f'\n      {path}' for path in strays[:12]))
  ## the last few lines, once the scene is loaded and playing. read before the game is
  ##  closed: the second it closes in is said too, and is not a whole second of play
  lines = [line.split('[FRAMES] ', 1)[1] for line in (game.said() + game.output()).splitlines() if '[FRAMES] ' in line and TOLD in line]
  code, by_itself = game.close()
  proof.check('the game closed by itself', by_itself and code == 0, f'exit code {code}')

  for line in lines[-3:]:
    proof.say('   ' + line[:200])
  told = [float(line.split('to scripts: ', 1)[1].split(' ', 1)[0]) for line in lines[-5:]]
  proof.check('its scripts are told a second for each second', bool(told) and all(0.95 < one < 1.05 for one in told), f'the last readings: {", ".join(f"{one:.3f}" for one in told) or "none"}')
  proof.no_errors(game)
