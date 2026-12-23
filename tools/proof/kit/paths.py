"""Where a proof may read and where it may write.

A proof reads anything in the tree and writes only under build/proof: a project is worked
on as a copy, the editor is run on a config of the proof's own, and nothing that is
committed, installed or the user's is changed. Every file the kit writes goes through
write() or is checked by must_be_ours(), which refuse a place outside that folder.
"""
import os

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
PROOF_ROOT = os.path.join(REPO, 'build', 'proof')


class ProofStop(Exception):
  """the proof cannot go on: said as its failure, with no traceback"""


def from_repo(path):
  """the path as the engine is given it: from the tree's root, with forward slashes"""
  return os.path.relpath(path, REPO).replace('\\', '/')


def must_be_ours(path):
  whole = os.path.abspath(path)
  if os.path.commonpath([whole, PROOF_ROOT]) != PROOF_ROOT or whole == PROOF_ROOT:
    raise ProofStop(f'a proof writes only under build/proof, and was about to write {whole}')
  return whole


def read(path):
  with open(path, encoding='utf-8', errors='replace', newline='') as file:
    return file.read()


def write(path, content):
  """a text or bytes written, under build/proof and nowhere else"""
  whole = must_be_ours(path)
  os.makedirs(os.path.dirname(whole), exist_ok=True)
  if isinstance(content, bytes):
    with open(whole, 'wb') as file:
      file.write(content)
    return
  with open(whole, 'w', encoding='utf-8', newline='') as file:
    file.write(content)


def size_of(folder):
  """the bytes of every file under a folder"""
  return sum(os.path.getsize(os.path.join(where, name)) for where, _, names in os.walk(folder) for name in names)
