"""
runs the stress harness on the heavy arena at several sizes and writes one report with a
line a size, so what a frame costs is seen as a curve and not as one number.

  python tools/stress_ramp.py                        the usual sizes, Release
  python tools/stress_ramp.py --scales 0.5 1 2       these sizes
  python tools/stress_ramp.py -c Profile --seconds 60

each size is the heavy arena of tools/gen_stress_scene.py with its counts multiplied. the
pile is made deeper, not wider, so every size is drawn whole by the same camera. nothing
committed is written: the scenes, projects and configs go under build/stress-ramp, the
report to logs/stress-ramp.json.
"""
import argparse
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_stress_scene as gen

REPO_ROOT = gen.REPO_ROOT
OUT = "build/stress-ramp"
REPORT = "logs/stress-ramp.json"
CONFIG = "tests/harness/stress-config.toml"
PROJECT = "tests/harness/stress-project/stress-project.toml"
SCALES = [0.25, 0.5, 0.75, 1.0, 1.5]
## a run that loads for longer than this and its measuring together has hung
SLACK_SECONDS = 240


def set_key(text, key, value):
  """the one line that sets a key, set to this; a key written twice ends the engine at start"""
  pattern = re.compile(rf"^{re.escape(key)} = .*$", re.M)
  if len(pattern.findall(text)) != 1:
    raise SystemExit(f"expected one '{key}' line to change")
  return pattern.sub(lambda _: f"{key} = {value}", text)


def read(path):
  with open(os.path.join(REPO_ROOT, path), encoding="utf-8") as f:
    return f.read()


def write(path, text):
  full = os.path.join(REPO_ROOT, path)
  os.makedirs(os.path.dirname(full), exist_ok=True)
  with open(full, "w", newline="\n", encoding="utf-8") as f:
    f.write(text)


def run_one(scale, build, seconds, warmup):
  folder = f"{OUT}/x{scale:.2f}"
  made = dict(gen.HEAVY, out=f"{folder}/stress-arena.oscn", layers=max(1, round(gen.HEAVY["layers"] * scale)))
  objects, bodies = gen.arena(made, scale)

  project = read(PROJECT).replace("tests/harness/stress-project/assets/scenes/stress-arena.oscn", made["out"])
  write(f"{folder}/stress-project.toml", project)

  report = f"{folder}/report.json"
  config = read(CONFIG)
  config = set_key(config, "project-file", f'"{folder}/stress-project.toml"')
  config = set_key(config, "core-log-file", f'"{folder}/stress.log"')
  config = set_key(config, "duration-seconds", f"{seconds:.1f}")
  config = set_key(config, "warmup-seconds", f"{warmup:.1f}")
  config = set_key(config, "report-path", f'"{report}"')
  write(f"{folder}/stress-config.toml", config)

  ## a report left by an earlier run would be read as this one's
  if os.path.exists(os.path.join(REPO_ROOT, report)):
    os.remove(os.path.join(REPO_ROOT, report))
  harness = os.path.abspath(os.path.join(REPO_ROOT, f"build/tests/harness/{build}/other_soak.exe"))
  line = {"scale": scale, "objects": objects, "bodies": bodies}
  try:
    subprocess.run([harness, f"{folder}/stress-config.toml"], cwd=REPO_ROOT, timeout=seconds + SLACK_SECONDS,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
  except subprocess.TimeoutExpired:
    line["failed"] = "the harness did not end"
    return line
  if not os.path.exists(os.path.join(REPO_ROOT, report)):
    line["failed"] = f"no report; see {folder}/stress.log"
    return line

  result = json.loads(read(report))
  times = result["frame-times-ms"]
  line.update({
    "pass": result["pass"],
    "load-seconds": round(result["load-seconds"], 2),
    "avg-ms": round(times["avg"], 2),
    "p95-ms": round(times["p95"], 2),
    "first-ten-seconds-ms": round(result["first-ten-seconds"]["avg"], 2),
    "last-ten-seconds-ms": round(result["last-ten-seconds"]["avg"], 2),
    "fixed-steps-a-frame": round(result["physics"]["fixed-steps-a-frame"], 2),
    "bodies-awake-last": result["physics"]["bodies-awake-last"],
    "most-contacts-a-step": result["physics"]["most-contacts-a-step"],
  })
  return line


def main():
  parser = argparse.ArgumentParser(description="the stress arena at several sizes, one report")
  parser.add_argument("--scales", type=float, nargs="+", default=SCALES, help="how many times the heavy arena's counts, each")
  parser.add_argument("-c", "--config", default="Release", help="the build of the harness to run")
  parser.add_argument("--seconds", type=float, default=40.0, help="how long each size is run, warmup included")
  parser.add_argument("--warmup", type=float, default=10.0, help="seconds at the start that are not measured")
  args = parser.parse_args()

  lines = []
  for scale in args.scales:
    try:
      line = run_one(scale, args.config, args.seconds, args.warmup)
    except SystemExit as refused:
      ## the generator refuses an arena the camera or the engine's limits would cut short
      line = {"scale": scale, "failed": str(refused)}
    lines.append(line)
    print(json.dumps(line), flush=True)

  write(REPORT, json.dumps({"build": args.config, "seconds": args.seconds, "warmup-seconds": args.warmup, "sizes": lines}, indent=2) + "\n")
  print(f"wrote {REPORT}")


if __name__ == "__main__":
  main()
