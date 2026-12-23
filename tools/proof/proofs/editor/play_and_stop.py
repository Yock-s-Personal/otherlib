"""The editor opens the stress arena, plays it and stops it, twice.

Shows: a project opens in the editor with no error; Play starts the scene and Stop puts it
back, the second time as the first; the window is drawn stopped and playing; the editor
closes by itself. The pictures show the Scene View beside the Game View in each state.
"""
OPTIONS = {
  ## how long the scene is played each time before its picture
  'seconds': 8.0,
}

## which way the Scene View looks, at the first body of the pile: down and to one side
LOOK = '-0.6 -0.5 -0.6'


def scene_view_of(state):
  """where the tool says the Scene View's picture is on the screen: (left, top, right, bottom)"""
  left, top, width, height = (float(part) for part in state.split('scene-view=', 1)[1].split(' ', 1)[0].split(','))
  return int(left), int(top), int(left + width), int(top + height)


def run(proof):
  project = proof.copy_project('tests/harness/stress-project')
  editor = proof.editor(project, uncapped=True)
  editor.start()

  editor.ask('select', 'Body0')
  proof.wait(0.5)
  proof.say(editor.ask('focus'))
  proof.wait(0.5)
  editor.ask('select')
  editor.ask('look', LOOK)
  proof.wait(4.0)
  before = proof.picture(editor, 'before the play')
  state = editor.ask('state')
  proof.check('the scene is stopped when the project opens', 'playback=Stopped' in state)
  scene_view = proof.in_picture(editor, scene_view_of(state))
  shown = before.share_unlike_most(scene_view)
  proof.check('the Scene View shows the scene and not only its background', shown > 0.15, f'{shown:.0%} of it is not its commonest colour, in {scene_view}')

  for turn in ('first', 'second'):
    editor.ask('play')
    proof.wait(proof.option('seconds'))
    proof.check(f'the scene plays, the {turn} time', 'playback=Playing' in editor.ask('state'))
    playing = proof.picture(editor, f'playing the {turn} time')
    moved = playing.share_differing(before)
    proof.check(f'the picture is another while it plays, the {turn} time', moved > 0.01, f'{moved:.1%} of it differs from the stopped one')
    proof.say('   ' + editor.ask('stats', 'physics.,scene.physics,draw.views,draw.frame-sends'))

    editor.ask('stop')
    proof.wait(4.0)
    proof.check(f'the scene is stopped again, the {turn} time', 'playback=Stopped' in editor.ask('state'))
    after = proof.picture(editor, f'stopped after the {turn} play')
    left = after.share_differing(before)
    proof.check(f'stop puts the picture back, the {turn} time', left < 0.02, f'{left:.1%} of it differs from before the play')

  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0, f'exit code {code}')
  proof.no_errors(editor)
