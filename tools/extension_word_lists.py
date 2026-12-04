"""Makes the VS Code extension's word lists from the engine's device table.

The extension colours a script's words (.ocmd). Which words are devices is the engine's
to say, so this script asks the built oecli for the table (oecli vm devices) and, in the
extension's folder:

  writes syntaxes/ocmd-words.json    every device with its rows and its enums
  rewrites the lists of devices in syntaxes/ocmd.tmLanguage.json

  python tools/extension_word_lists.py <extension folder>
  python tools/extension_word_lists.py <extension folder> --check     (writes nothing)
  python tools/extension_word_lists.py <extension folder> -c Release

It says what it changed. When it changes nothing the extension is up to date and needs
no new version. With --check it ends with 1 when something would change.

Needs a built oecli (python cli.py build).
"""
import argparse
import functools
import json
import os
import re
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONFIGS = ["Debug", "Release", "Profile", "ProfileD"]
GRAMMAR = os.path.join("syntaxes", "ocmd.tmLanguage.json")
WORDS = os.path.join("syntaxes", "ocmd-words.json")
## a list of words in a pattern of the grammar: (animation|asset|...) or (?:let|fn|...)
WORD_LIST = re.compile(r"(\((?:\?:)?)([a-z_]+(?:\|[a-z_]+)+)\)")
## a run of devices in a list of words is the list of devices when it has these two
ALWAYS_DEVICES = {"core", "scene"}


def read_table(config):
  """the device table as oecli prints it: {device: {"rows": [...], "enums": {name: [...]}}}"""
  oecli = os.path.join(REPO_ROOT, "build", "other-cli", config, "oecli.exe")
  if not os.path.isfile(oecli):
    sys.exit(f"there is no {oecli}; build it first: python cli.py build -c {config}")
  ran = subprocess.run([oecli, "vm", "devices"], cwd=REPO_ROOT, capture_output=True, text=True)
  if ran.returncode != 0:
    sys.exit(f"'oecli vm devices' failed:\n{ran.stdout}{ran.stderr}")

  table = {}
  device = None
  for line in ran.stdout.splitlines():
    words = line.split()
    if len(words) >= 2 and words[0] == "device" and not line.startswith(" "):
      device = table.setdefault(words[1], {"rows": [], "enums": {}})
    elif device is not None and len(words) >= 2 and words[0] == "row":
      device["rows"].append(words[1])
    elif device is not None and len(words) >= 2 and words[0] == "enum":
      device["enums"][words[1]] = words[2:]
  if not table:
    sys.exit(f"'oecli vm devices' named no device:\n{ran.stdout}")
  return table


def in_pattern_order(first, second):
  ## a word that begins with another goes before it, or the shorter would be matched first
  if first != second and first.startswith(second):
    return -1
  if first != second and second.startswith(first):
    return 1
  return (first > second) - (first < second)


def with_devices(grammar, devices, known):
  """the grammar's text with each list of devices made the given one, and how many there were.
  a list of devices is a run of known devices, which may follow the language's own words"""
  listed = sorted(devices, key=functools.cmp_to_key(in_pattern_order))
  count = 0

  def replace(match):
    nonlocal count
    words = match.group(2).split("|")
    start = 0
    while start < len(words):
      end = start
      while end < len(words) and words[end] in known:
        end += 1
      if ALWAYS_DEVICES.issubset(words[start:end]):
        count += 1
        return match.group(1) + "|".join(words[:start] + listed + words[end:]) + ")"
      start = max(end, start + 1)
    return match.group(0)

  return WORD_LIST.sub(replace, grammar), count


def main():
  parser = argparse.ArgumentParser(description="make the VS Code extension's word lists from the device table")
  parser.add_argument("extension", help="the extension's folder, the one that holds package.json")
  parser.add_argument("-c", "--config", choices=CONFIGS, default="Debug", help="which build of oecli to ask")
  parser.add_argument("--check", action="store_true", help="write nothing; end with 1 when something would change")
  args = parser.parse_args()

  grammar_path = os.path.join(args.extension, GRAMMAR)
  words_path = os.path.join(args.extension, WORDS)
  if not os.path.isfile(grammar_path):
    sys.exit(f"there is no {grammar_path}; is '{args.extension}' the extension's folder?")

  table = read_table(args.config)
  rows = sum(len(device["rows"]) for device in table.values())
  print(f"the table has {len(table)} devices and {rows} rows")

  ## newline="" keeps the file's own line endings, so a file that needs nothing is not touched
  with open(grammar_path, encoding="utf-8", newline="") as file:
    grammar = file.read()
  words = json.dumps({"devices": {name: table[name] for name in sorted(table)}}, indent=2) + "\n"
  had = None
  if os.path.isfile(words_path):
    with open(words_path, encoding="utf-8", newline="") as file:
      had = file.read()

  ## a device the engine no longer has is still in the grammar: the words written last name it
  known = set(table.keys())
  if had is not None:
    try:
      known.update(json.loads(had).get("devices", {}).keys())
    except ValueError:
      pass
  made, lists = with_devices(grammar, table.keys(), known)
  if lists == 0:
    sys.exit(f"no list of devices was found in {grammar_path}")

  changed = []
  if made != grammar:
    changed.append(grammar_path)
    if not args.check:
      with open(grammar_path, "w", encoding="utf-8", newline="") as file:
        file.write(made)
  if had != words:
    changed.append(words_path)
    if not args.check:
      with open(words_path, "w", encoding="utf-8", newline="") as file:
        file.write(words)

  print(f"{lists} lists of devices in the grammar")
  if not changed:
    print("nothing to change: the extension has the engine's words")
    return 0
  for path in changed:
    print(f"{'would change' if args.check else 'changed'} {path}")
  return 1 if args.check else 0


if __name__ == "__main__":
  sys.exit(main())
