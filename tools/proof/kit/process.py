"""What the system says of a running program: its memory, its children, the files it has.

Asked of Windows itself, so that a proof needs nothing but Python.
"""
import ctypes
from ctypes import wintypes

kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
psapi = ctypes.WinDLL('psapi', use_last_error=True)

HANDLE = ctypes.c_void_p
SIZE = ctypes.c_size_t
QUERY_AND_READ = 0x0410
ALL_PROCESSES = 0x2
MAPPED_OR_IMAGE = 0x40000 | 0x1000000
INVALID = HANDLE(-1).value


class Counters(ctypes.Structure):
  _fields_ = [('size', wintypes.DWORD), ('faults', wintypes.DWORD), ('peak_working_set', SIZE), ('working_set', SIZE), ('peak_paged', SIZE), ('paged', SIZE),
              ('peak_unpaged', SIZE), ('unpaged', SIZE), ('page_file', SIZE), ('peak_page_file', SIZE), ('private', SIZE)]


class ProcessEntry(ctypes.Structure):
  _fields_ = [('size', wintypes.DWORD), ('usage', wintypes.DWORD), ('pid', wintypes.DWORD), ('heap', SIZE), ('module', wintypes.DWORD), ('threads', wintypes.DWORD),
              ('parent', wintypes.DWORD), ('priority', wintypes.LONG), ('flags', wintypes.DWORD), ('exe', wintypes.WCHAR * 260)]


class Region(ctypes.Structure):
  _fields_ = [('base', ctypes.c_void_p), ('allocation_base', ctypes.c_void_p), ('allocation_protect', wintypes.DWORD), ('partition', wintypes.WORD),
              ('size', SIZE), ('state', wintypes.DWORD), ('protect', wintypes.DWORD), ('kind', wintypes.DWORD)]


kernel32.OpenProcess.restype = HANDLE
kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
kernel32.CloseHandle.argtypes = [HANDLE]
kernel32.CreateToolhelp32Snapshot.restype = HANDLE
kernel32.CreateToolhelp32Snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
kernel32.Process32FirstW.argtypes = [HANDLE, ctypes.POINTER(ProcessEntry)]
kernel32.Process32NextW.argtypes = [HANDLE, ctypes.POINTER(ProcessEntry)]
kernel32.VirtualQueryEx.restype = SIZE
kernel32.VirtualQueryEx.argtypes = [HANDLE, ctypes.c_void_p, ctypes.POINTER(Region), SIZE]
kernel32.QueryFullProcessImageNameW.argtypes = [HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
psapi.GetProcessMemoryInfo.argtypes = [HANDLE, ctypes.POINTER(Counters), wintypes.DWORD]
psapi.GetMappedFileNameW.argtypes = [HANDLE, ctypes.c_void_p, wintypes.LPWSTR, wintypes.DWORD]


def memory_of(pid):
  """(private bytes, working set) of a process, or None when it is gone"""
  handle = kernel32.OpenProcess(QUERY_AND_READ, False, pid)
  if not handle:
    return None
  counters = Counters()
  counters.size = ctypes.sizeof(Counters)
  got = psapi.GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.size)
  kernel32.CloseHandle(handle)
  return (counters.private, counters.working_set) if got else None


def exe_of(pid):
  """the file a process is run from, or '' when it is gone"""
  handle = kernel32.OpenProcess(QUERY_AND_READ, False, pid)
  if not handle:
    return ''
  name = ctypes.create_unicode_buffer(1024)
  size = wintypes.DWORD(1024)
  got = kernel32.QueryFullProcessImageNameW(handle, 0, name, ctypes.byref(size))
  kernel32.CloseHandle(handle)
  return name.value if got else ''


def every_process():
  """every process there is: [(pid, its parent's pid, the name of its program)]"""
  snapshot = kernel32.CreateToolhelp32Snapshot(ALL_PROCESSES, 0)
  if snapshot in (None, INVALID):
    return []
  entry = ProcessEntry()
  entry.size = ctypes.sizeof(ProcessEntry)
  every = []
  more = kernel32.Process32FirstW(snapshot, ctypes.byref(entry))
  while more:
    every.append((entry.pid, entry.parent, entry.exe))
    more = kernel32.Process32NextW(snapshot, ctypes.byref(entry))
  kernel32.CloseHandle(snapshot)
  return every


def running_as(name):
  """the processes of a program, by its file's name (OpenWith.exe): their pids"""
  return [pid for pid, _, exe in every_process() if exe.lower() == name.lower()]


def children_of(pid):
  """every process started by this one or by one it started: [(pid, the name of its program)]"""
  every = every_process()
  found, parents = [], {pid}
  grew = True
  while grew:
    grew = False
    for child, parent, name in every:
      if parent in parents and child not in parents:
        parents.add(child)
        found.append((child, name))
        grew = True
  return found


def files_of(pid):
  """the files a process has loaded or mapped, lower case, each as the system names its
  device (\\device\\harddiskvolume3\\...): the programs, the libraries and the .NET assemblies"""
  handle = kernel32.OpenProcess(QUERY_AND_READ, False, pid)
  if not handle:
    return []
  found = set()
  region = Region()
  name = ctypes.create_unicode_buffer(1024)
  at = 0
  while kernel32.VirtualQueryEx(handle, ctypes.c_void_p(at), ctypes.byref(region), ctypes.sizeof(region)):
    if region.kind & MAPPED_OR_IMAGE and psapi.GetMappedFileNameW(handle, ctypes.c_void_p(at), name, 1024):
      found.add(name.value.lower())
    at = (region.base or 0) + max(region.size, 0x1000)
  kernel32.CloseHandle(handle)
  return sorted(found)
