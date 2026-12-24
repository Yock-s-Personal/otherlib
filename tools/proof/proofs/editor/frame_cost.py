"""What the editor's frame costs with the scene's views shown and closed, stopped and playing.

A measurement: the engine's own count of its frames, the middle of five readings, on the
stress arena in the editor as it is set up to run. Run it in Release, and with the frame
rate's limit lifted (as it is unless --set uncapped=false) for a number that means something:
  python tools/proof/proof.py run editor/frame_cost -c Release
"""
OPTIONS = {
  ## no limit on the frame rate: a held frame rate hides what a frame costs
  'uncapped': True,
  ## how long each state is left before it is read
  'settle': 4.0,
}

WINDOWS = 'object-editor,scene-hierarchy,asset-browser,scene-list,scene-graph-editor,project-overview'


def said(proof, what, frame):
  work = frame['update'] + frame['render']
  proof.say(f'{what:<28} {frame["fps"]:7.1f} a second  frame {frame["ms"]:7.3f} ms  work {work:7.3f} = update {frame["update"]:7.3f} + render {frame["render"]:7.3f}  wait {frame["wait"]:6.3f}')
  windows = '  '.join(f'{name} {frame[name] / 1000.0:.2f}' for name in WINDOWS.split(',') if name in frame)
  if windows:
    proof.say(f'{"":<28} the editor\'s windows, ms: {windows}')
  return work


def run(proof):
  project = proof.copy_project('tests/harness/stress-project')
  ## the arena's own script pictures the game every 15 s of play, which cannot be done
  ##  while the views are closed: in the copy it waits an hour
  capture = ['assets', 'scripts', 'StressCapture.cs']
  project.change(capture, lambda text: text.replace('every = 15.0f', 'every = 3600.0f'))
  proof.check('the copy\'s picture script is told to wait', 'every = 3600.0f' in project.read(*capture))
  editor = proof.editor(project, uncapped=proof.option('uncapped'), window=True)
  editor.start()
  proof.wait(6.0)
  proof.say(f'the frame rate is {"not held back" if proof.option("uncapped") else "as the editor has it"}; {int(editor.numbers("frame")["objects"])} objects')

  for state in ('stopped', 'playing'):
    if state == 'playing':
      editor.ask('play')
      proof.wait(3.0)
      proof.check('the scene plays', 'playback=Playing' in editor.ask('state'))
    shown = said(proof, f'{state}, views shown', editor.frame(proof.option('settle'), WINDOWS))
    proof.picture(editor, f'{state} with the views shown')
    proof.check(f'the scene\'s views closed, {state}', editor.ask('close', 'viewport').endswith('True'))
    closed = said(proof, f'{state}, views closed', editor.frame(proof.option('settle'), WINDOWS))
    if state == 'stopped':
      proof.picture(editor, 'stopped with the views closed')
    proof.say(f'   the views cost {shown - closed:.3f} ms of work a frame, {state}')
    proof.check(f'the scene\'s views opened again, {state}', editor.ask('open', 'viewport').endswith('True'))
    proof.wait(1.0)
    if state == 'playing':
      editor.ask('stop')
      proof.wait(3.0)

  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0, f'exit code {code}')
  proof.no_errors(editor)
