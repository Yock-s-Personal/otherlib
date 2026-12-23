"""The VS Code extension's OCMD grammar colours a page of OCMD as it did when last looked at.

The extension is in its own repository beside this one (or --set extension=<folder>);
nothing of it is written. Shows: no text of any of its grammars holds a control
character (which a lost backslash leaves, and which breaks a rule silently); and VS
Code's own tokenizer, with the OCMD grammar, gives each word of the proof's lines the
scope kept beside the proof (grammar_check/scopes.txt). When the grammar is changed on
purpose, look at the new scopes in the proof's folder and put them in that file.
The tokenizer is VS Code's, found in an extension installed on this machine; node runs it.
"""
import glob
import json
import os
import re
import shutil

from kit.paths import REPO, ProofStop

OPTIONS = {
  'extension': os.path.join(os.path.dirname(REPO), 'OtherEnvVsCode', 'other-command-files'),
}

CONTROL = re.compile('[' + chr(0) + '-' + chr(31) + ']')


def control_characters(value, place, found):
  """every text of a grammar that holds a control character, with where it is"""
  if isinstance(value, dict):
    for key, inner in value.items():
      control_characters(inner, f'{place}/{key}', found)
  elif isinstance(value, list):
    for at, inner in enumerate(value):
      control_characters(inner, f'{place}/{at}', found)
  elif isinstance(value, str) and CONTROL.search(value):
    found.append(f'{place}: {value[:60]!r}')


def tokenizer():
  """a folder of this machine that holds VS Code's tokenizer and its regex engine"""
  for folder in sorted(glob.glob(os.path.join(os.path.expanduser('~'), '.vscode', 'extensions', '*', 'node_modules')), reverse=True):
    if os.path.isdir(os.path.join(folder, 'vscode-textmate')) and os.path.isdir(os.path.join(folder, 'vscode-oniguruma')):
      return folder
  return None


def run(proof):
  syntaxes = os.path.join(proof.option('extension'), 'syntaxes')
  grammars = sorted(glob.glob(os.path.join(syntaxes, '*.tmLanguage.json')))
  if not grammars:
    raise ProofStop(f'there are no grammars in {syntaxes}')
  found = []
  for grammar in grammars:
    with open(grammar, encoding='utf-8') as file:
      control_characters(json.load(file), os.path.basename(grammar), found)
  proof.check(f'no text of the {len(grammars)} grammars holds a control character', not found, ''.join(f'\n      {one}' for one in found[:12]))

  base, node = tokenizer(), shutil.which('node')
  proof.check('VS Code\'s tokenizer and node are on this machine', base is not None and node is not None, f'{base}; {node}')
  if base is None or node is None:
    return
  own = proof.own_folder
  code, said = proof.run_tool([node, os.path.join(own, 'tokens.js'), base.replace('\\', '/'), os.path.join(syntaxes, 'ocmd.tmLanguage.json'), 'source.ocmd', os.path.join(own, 'lines.ocmd')])
  made = said.replace('\r\n', '\n').strip() + '\n'
  kept = proof.keep('scopes.txt', made)
  lines = [line for line in proof.own('lines.ocmd').split('\n') if line.strip()]
  proof.check('every line was given its scopes', code == 0 and made.count('\n> ') + made.startswith('> ') == len(lines), f'{len(lines)} lines, exit code {code}')
  expected = proof.own('scopes.txt')
  theirs, ours = made.split('\n'), expected.split('\n')
  differing = [f'\n      now:  {now}\n      kept: {then}' for now, then in zip(theirs, ours) if now != then]
  proof.check('each word has the scope kept beside the proof', made == expected, f'{len(differing) + abs(len(theirs) - len(ours))} lines differ; the scopes now are in {os.path.relpath(kept, REPO)}' + ''.join(differing[:8]))
