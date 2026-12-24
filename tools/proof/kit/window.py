"""A program's window: found, pictured, brought forward, clicked, closed.

A picture is taken by asking Windows to draw the window into memory, so the window need
not be in front and the pointer is not touched. A click is another matter: it moves the
real pointer, so the window is brought forward and checked to be the front one first.
"""
import ctypes
import time
from ctypes import wintypes

from kit.paths import ProofStop
from kit.picture import Picture

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32

## a size and a place are asked for in real pixels, whatever the screen's scaling
try:
  ctypes.windll.shcore.SetProcessDpiAwareness(2)
except (AttributeError, OSError):
  pass

HANDLE = ctypes.c_void_p
user32.GetDC.restype, user32.GetDC.argtypes = HANDLE, [HANDLE]
user32.ReleaseDC.argtypes = [HANDLE, HANDLE]
user32.PrintWindow.argtypes = [HANDLE, HANDLE, wintypes.UINT]
user32.GetClientRect.argtypes = [HANDLE, ctypes.POINTER(wintypes.RECT)]
user32.ClientToScreen.argtypes = [HANDLE, ctypes.POINTER(wintypes.POINT)]
user32.GetWindowThreadProcessId.argtypes = [HANDLE, ctypes.POINTER(wintypes.DWORD)]
user32.IsWindowVisible.argtypes = [HANDLE]
user32.SetForegroundWindow.argtypes = [HANDLE]
user32.GetForegroundWindow.restype = HANDLE
user32.PostMessageW.argtypes = [HANDLE, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
gdi32.CreateCompatibleDC.restype, gdi32.CreateCompatibleDC.argtypes = HANDLE, [HANDLE]
gdi32.CreateDIBSection.restype = HANDLE
gdi32.CreateDIBSection.argtypes = [HANDLE, ctypes.c_void_p, wintypes.UINT, ctypes.POINTER(ctypes.c_void_p), HANDLE, wintypes.DWORD]
gdi32.SelectObject.restype, gdi32.SelectObject.argtypes = HANDLE, [HANDLE, HANDLE]
gdi32.DeleteObject.argtypes = [HANDLE]
gdi32.DeleteDC.argtypes = [HANDLE]

WM_CLOSE = 0x0010
## the window's inside only, and what a graphics card drew in it
PRINT_CLIENT_AS_DRAWN = 3

## a key by its name: its code, and whether Windows calls it an extended key
KEYS = {'LEFT': (0x25, 1), 'UP': (0x26, 1), 'RIGHT': (0x27, 1), 'DOWN': (0x28, 1), 'ENTER': (0x0D, 0), 'ESCAPE': (0x1B, 0),
        'SPACE': (0x20, 0), 'TAB': (0x09, 0), 'W': (0x57, 0), 'A': (0x41, 0), 'S': (0x53, 0), 'D': (0x44, 0),
        'SHIFT': (0x10, 0), 'CTRL': (0x11, 0)}


class BitmapHeader(ctypes.Structure):
  _fields_ = [('size', wintypes.DWORD), ('width', wintypes.LONG), ('height', wintypes.LONG), ('planes', wintypes.WORD), ('bits', wintypes.WORD),
              ('compression', wintypes.DWORD), ('image_size', wintypes.DWORD), ('x_density', wintypes.LONG), ('y_density', wintypes.LONG),
              ('colours', wintypes.DWORD), ('colours_needed', wintypes.DWORD)]


def window_of(pid):
  """the program's window as (handle, width, height) of its inside, or None while it has none"""
  found = []

  def each(handle, _):
    owner = wintypes.DWORD()
    user32.GetWindowThreadProcessId(handle, ctypes.byref(owner))
    if owner.value == pid and user32.IsWindowVisible(handle):
      inside = wintypes.RECT()
      user32.GetClientRect(handle, ctypes.byref(inside))
      if inside.right > 300:
        found.append((handle, inside.right, inside.bottom))
    return True

  user32.EnumWindows(ctypes.WINFUNCTYPE(ctypes.c_bool, HANDLE, wintypes.LPARAM)(each), 0)
  ## a tooltip or an open list is a window of its own: the largest is the one meant
  return max(found, key=lambda one: one[1] * one[2]) if found else None


def take(pid):
  """a picture of the inside of the program's window, or None when it has none"""
  window = window_of(pid)
  if window is None:
    return None
  handle, width, height = window
  screen = user32.GetDC(handle)
  memory = gdi32.CreateCompatibleDC(screen)
  ## a negative height asks for the top row first
  header = BitmapHeader(size=ctypes.sizeof(BitmapHeader), width=width, height=-height, planes=1, bits=32)
  pixels = ctypes.c_void_p()
  bitmap = gdi32.CreateDIBSection(memory, ctypes.byref(header), 0, ctypes.byref(pixels), None, 0)
  held = gdi32.SelectObject(memory, bitmap)
  drawn = user32.PrintWindow(handle, memory, PRINT_CLIENT_AS_DRAWN)
  raw = ctypes.string_at(pixels, width * height * 4) if drawn and pixels else None
  gdi32.SelectObject(memory, held)
  gdi32.DeleteObject(bitmap)
  gdi32.DeleteDC(memory)
  user32.ReleaseDC(handle, screen)
  if raw is None:
    return None
  ## Windows gives blue first
  rgb = bytearray(width * height * 3)
  rgb[0::3], rgb[1::3], rgb[2::3] = raw[2::4], raw[1::4], raw[0::4]
  return Picture(width, height, bytes(rgb))


def from_screen(pid, region):
  """a region given as the screen has it (left, top, right, bottom), as the window's picture has it"""
  window = window_of(pid)
  if window is None:
    raise ProofStop('the program has no window')
  corner = wintypes.POINT(0, 0)
  user32.ClientToScreen(window[0], ctypes.byref(corner))
  return region[0] - corner.x, region[1] - corner.y, region[2] - corner.x, region[3] - corner.y


def ask_to_close(pid):
  """what the window's own close button does; false when the program has no window"""
  window = window_of(pid)
  if window is None:
    return False
  user32.PostMessageW(window[0], WM_CLOSE, 0, 0)
  return True


def bring_forward(pid):
  """the program's window made the front one. a click or a key goes to whatever is in
  front, so a proof that cannot have its window there is stopped and not let go on"""
  window = window_of(pid)
  if window is None:
    raise ProofStop('the program has no window to bring forward')
  ## Windows lets a program take the front only after a key of its own: Alt, down and up
  user32.keybd_event(0x12, 0x38, 0, 0)
  user32.keybd_event(0x12, 0x38, 2, 0)
  user32.SetForegroundWindow(window[0])
  time.sleep(1.0)
  if user32.GetForegroundWindow() != window[0]:
    raise ProofStop('the window is not the front one: nothing was clicked or typed')
  return window


def click(pid, x, y, hold=0.15, held=()):
  """a click at a place inside the window. the real pointer is moved. held: the keys, by
  their names in KEYS, that are down while it is made"""
  window = bring_forward(pid)
  corner = wintypes.POINT(0, 0)
  user32.ClientToScreen(window[0], ctypes.byref(corner))
  user32.SetCursorPos(int(corner.x + x), int(corner.y + y))
  ## a nudge each way: a window that draws its own pointer hears of the move
  user32.mouse_event(0x0001, 1, 0, 0, 0)
  user32.mouse_event(0x0001, -1, 0, 0, 0)
  time.sleep(0.4)
  for name in held:
    user32.keybd_event(KEYS[name][0], 0, KEYS[name][1], 0)
  ## the keys are let go whatever happens: one left down is the user's keyboard held
  try:
    time.sleep(0.1 if held else 0)
    user32.mouse_event(0x0002, 0, 0, 0, 0)
    time.sleep(hold)
    user32.mouse_event(0x0004, 0, 0, 0, 0)
    time.sleep(0.1 if held else 0)
  finally:
    for name in held:
      user32.keybd_event(KEYS[name][0], 0, KEYS[name][1] | 2, 0)


def double_click(pid, x, y):
  """two clicks at a place inside the window, as close as a double click's are"""
  click(pid, x, y, hold=0.06)
  time.sleep(0.08)
  user32.mouse_event(0x0002, 0, 0, 0, 0)
  time.sleep(0.06)
  user32.mouse_event(0x0004, 0, 0, 0, 0)


def double_click(pid, x, y):
  """two clicks at a place inside the window, as close as a double click's are"""
  click(pid, x, y, hold=0.06)
  time.sleep(0.08)
  user32.mouse_event(0x0002, 0, 0, 0, 0)
  time.sleep(0.06)
  user32.mouse_event(0x0004, 0, 0, 0, 0)


def press(pid, name, hold=0.08):
  """a key pressed and let go, by its name in KEYS, in the program's window"""
  bring_forward(pid)
  code, extended = KEYS[name]
  user32.keybd_event(code, 0, extended, 0)
  time.sleep(hold)
  user32.keybd_event(code, 0, extended | 2, 0)
