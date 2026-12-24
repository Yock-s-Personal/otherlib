# Proofs

A proof runs the engine, the editor or a packaged game on a copy of a project and shows
that something works: it checks what it can, takes pictures to be looked at, and reads
the log. All of them are run by one tool, and all they leave is under `build/proof`.

```
python tools/proof/proof.py list
python tools/proof/proof.py run render/lamps
python tools/proof/proof.py run stress/frame_time -c Release --set scale=1.5 seconds=30
python tools/proof/proof.py clean
```

`run` takes `-c Debug|Release|Profile|ProfileD` (Debug unless said), `--set name=value`
for a proof's own options (`list` shows them), and `--keep-work` to leave the project's
copy to be read. The configuration must be built, with tests for the proofs that use the
harness. One proof runs at a time: a second is refused while one is running.

A run's folder is `build/proof/<proof>/<config>`: `report.txt`, the pictures, the logs.
A picture is named in the report as `LOOK AT ...`: a proof has passed when its checks
held and its pictures have been looked at.

## The proofs

| Proof | What it shows |
| --- | --- |
| `editor/play_and_stop` | the editor opens a project, plays it and stops it, twice |
| `editor/stable_ids` | a scene's file keeps its ids through play, stop, undo, redo and a new object |
| `editor/mesh_replay` | a mesh a script makes at start, through several plays |
| `editor/frame_cost` | what the editor's frame costs with the scene's views shown and closed |
| `editor/open_surface_shader` | a double click on a surface shader opens its graph, or hands it to the system: takes the pointer |
| `editor/keep_left_out` | files picked in the Compile window's Left Out list are written to `[package] keep`: takes the pointer |
| `memory/editor` | what the editor holds with a project open, and over time |
| `stress/frame_time` | what a frame of the stress arena costs in the harness |
| `perf/tracy_zones` | where a frame's time goes, from a Tracy capture (Profile) |
| `render/lamps`, `cascades`, `spot_shadows`, `point_shadows`, `sky` | a scene made for one part of the lighting, pictured |
| `package/game_runs` | a project packaged by this tree's oecli runs on its own |
| `package/sdk_zip` | the release zip used as a user would: takes the pointer |
| `tools/grammar_check` | the VS Code extension's OCMD grammar gives the scopes it did |

## Writing one

A proof is a file `proofs/<area>/<name>.py`. Its docstring says what it shows; the
first line is what `list` prints.

```python
"""The editor opens the arena and plays it."""
OPTIONS = {'seconds': 5.0}

def run(proof):
  project = proof.copy_project('tests/harness/stress-project')
  editor = proof.editor(project)
  editor.start()
  editor.ask('play')
  proof.wait(proof.option('seconds'))
  proof.check('the scene plays', 'playback=Playing' in editor.ask('state'))
  proof.picture(editor, 'playing')
  code, by_itself = editor.close()
  proof.check('the editor closed by itself', by_itself and code == 0)
  proof.no_errors(editor)
```

Files a proof needs (a script, a piece of a scene) go in a folder beside it of its name
and are read with `proof.own(file)`. What `proof` gives is in `kit/run.py`; the editor
is driven through `editor.ask(command)`, whose commands are in
`kit/editor-tool/proof-tool.cs`; a scene for the stress project's copy is written with
`kit/scene.py`.

## What the kit holds to

- A proof works on a copy. Nothing is written outside `build/proof`: the kit refuses.
- An error in a log fails the proof. There is no list of errors that are expected.
- A proof that starts a program closes it, by its own process, as a user would, and
  reads its exit code.
- A proof that clicks or types says `POINTER = True`; the run says when the pointer is
  taken and when it is free, and nothing is clicked unless the window is in front.
- The project copy and everything built for the run are removed when it ends.
