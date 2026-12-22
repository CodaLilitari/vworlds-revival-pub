"""Keyboard, mouse and windows of the desktop, for clients that can only be used by hand."""
import ctypes
import time
from ctypes import wintypes

user32 = ctypes.windll.user32
user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND] + [ctypes.c_int] * 4 + [wintypes.UINT]
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, ctypes.c_void_p]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
VK_RETURN, VK_CONTROL, VK_END = 0x0D, 0x11, 0x23
WM_GETTEXT, WM_GETTEXTLENGTH, WM_CLOSE = 0x0D, 0x0E, 0x10
HWND_TOPMOST = -1
KEYEVENTF_KEYUP, KEYEVENTF_UNICODE = 2, 4
MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP = 2, 4


class _Keyboard(ctypes.Structure):
    _fields_ = [("vk", wintypes.WORD), ("scan", wintypes.WORD), ("flags", wintypes.DWORD),
                ("time", wintypes.DWORD), ("extra", ctypes.c_size_t)]


class _Mouse(ctypes.Structure):
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG), ("data", wintypes.DWORD),
                ("flags", wintypes.DWORD), ("time", wintypes.DWORD), ("extra", ctypes.c_size_t)]


class _Event(ctypes.Union):
    _fields_ = [("mouse", _Mouse), ("keyboard", _Keyboard)]


class _Input(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("event", _Event)]


def _send(event):
    if user32.SendInput(1, ctypes.byref(event), ctypes.sizeof(_Input)) != 1:
        raise OSError("this desktop takes no input")
    time.sleep(0.02)


def _key(vk, scan, flags):
    _send(_Input(1, _Event(keyboard=_Keyboard(vk, scan, flags, 0, 0))))


def press(vk, holding=None):
    if holding:
        _key(holding, 0, 0)
    _key(vk, 0, 0)
    _key(vk, 0, KEYEVENTF_KEYUP)
    if holding:
        _key(holding, 0, KEYEVENTF_KEYUP)


def type_text(text):
    """Types as an input method or Windows' own emoji panel does, one UTF-16 unit after the other."""
    data = text.encode("utf-16-le")
    for unit in (int.from_bytes(data[i:i + 2], "little") for i in range(0, len(data), 2)):
        _key(0, unit, KEYEVENTF_UNICODE)
        _key(0, unit, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP)


def click(x, y, times=1):
    user32.SetCursorPos(x, y)
    time.sleep(0.1)
    for flags in (MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP) * times:
        _send(_Input(0, _Event(mouse=_Mouse(0, 0, 0, flags, 0, 0))))
    time.sleep(0.3)


class Window:
    def __init__(self, handle):
        self.handle = handle

    def _text(self, get):
        text = ctypes.create_unicode_buffer(300)
        get(self.handle, text, 300)
        return text.value

    title = property(lambda self: self._text(user32.GetWindowTextW))
    kind = property(lambda self: self._text(user32.GetClassNameW))
    wide = property(lambda self: bool(user32.IsWindowUnicode(self.handle)))

    @property
    def text(self):
        """What a control of another program holds."""
        text = ctypes.create_unicode_buffer(user32.SendMessageW(self.handle, WM_GETTEXTLENGTH, 0, None) + 1)
        user32.SendMessageW(self.handle, WM_GETTEXT, len(text), text)
        return text.value

    @property
    def process(self):
        pid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(self.handle, ctypes.byref(pid))
        return pid.value

    @property
    def rect(self):
        r = wintypes.RECT()
        user32.GetWindowRect(self.handle, ctypes.byref(r))
        return r.left, r.top, r.right, r.bottom

    def to_front(self, width=None, height=None):
        """In front of everything, in the desktop's corner if a size is given."""
        user32.SetWindowPos(self.handle, HWND_TOPMOST, 0, 0, width or 0, height or 0, 0 if width else 3)
        user32.SetForegroundWindow(self.handle)
        time.sleep(2)

    def click(self, x, y, times=1):
        """At a place in the window; a negative one counts from the right or from the bottom."""
        left, top, right, bottom = self.rect
        click((left if x >= 0 else right) + x, (top if y >= 0 else bottom) + y, times)

    def close(self):
        user32.PostMessageW(self.handle, WM_CLOSE, 0, 0)

    def children(self):
        return _windows(lambda each: user32.EnumChildWindows(self.handle, each, 0))


def _windows(enumerate_):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(handle, _):
        if user32.IsWindowVisible(handle):
            found.append(Window(handle))
        return True
    enumerate_(each)
    return found


def windows(process):
    """The windows of a program on the desktop."""
    return [w for w in _windows(lambda each: user32.EnumWindows(each, 0)) if w.process == process]
