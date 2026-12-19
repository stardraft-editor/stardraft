"""Window-scoped access to editor features that have no native CLI command."""

from ctypes import Structure, Union, sizeof, windll, wintypes
from io import BytesIO
from pathlib import Path
import time

from mcp.types import Tool
from PIL import ImageGrab
import pywintypes
import win32api
import win32con
import win32gui
import win32process

HANDLE = {"type": "integer", "minimum": 1}
POINT = {"type": "array", "items": {"type": "integer"}, "minItems": 2, "maxItems": 2}
BUTTON = {"type": "string", "enum": ["left", "right", "middle"], "default": "left"}


def tool(name, description, required=(), read_only=False, **properties):
    return Tool(
        name=name, description=description,
        inputSchema={
            "type": "object", "properties": properties, "required": list(required), "additionalProperties": False,
        },
        annotations={"readOnlyHint": read_only, "destructiveHint": not read_only},
    )


TOOLS = {
    item.name: item for item in (
        tool("editor_windows", "List visible windows belonging to the attached StarDraft process.", read_only=True),
        tool("editor_screenshot", "Capture a StarDraft window. Use image pixel coordinates for pointer actions.",
             ("window",), True, window=HANDLE),
        tool("editor_click", "Click within a StarDraft window, including menus and dialog controls.",
             ("window", "point"), window=HANDLE, point=POINT, button=BUTTON,
             count={"type": "integer", "enum": [1, 2], "default": 1},
             modifiers={"type": "array", "items": {"enum": ["ctrl", "shift", "alt"]}, "uniqueItems": True}),
        tool("editor_drag", "Drag through two or more image points within a StarDraft window.",
             ("window", "points"), window=HANDLE, button=BUTTON,
             points={"type": "array", "minItems": 2, "maxItems": 100, "items": POINT},
             modifiers={"type": "array", "items": {"enum": ["ctrl", "shift", "alt"]}, "uniqueItems": True}),
        tool("editor_move", "Move the pointer within a StarDraft window to inspect hover controls.",
             ("window", "point"), window=HANDLE, point=POINT),
        tool("editor_scroll", "Scroll at a point in a StarDraft window. Positive steps scroll up or left.",
             ("window", "point", "steps"), window=HANDLE, point=POINT,
             steps={"type": "integer", "minimum": -100, "maximum": 100},
             axis={"enum": ["vertical", "horizontal"], "default": "vertical"}),
        tool("editor_key", "Press a StarDraft shortcut such as Ctrl+S or Escape.",
             ("window", "key"), window=HANDLE, key={"type": "string", "minLength": 1}),
        tool("editor_type", "Type Unicode text into the focused StarDraft control.",
             ("window", "text"), window=HANDLE, text={"type": "string", "minLength": 1, "maxLength": 8192}),
    )
}

MODIFIERS = {"ctrl": win32con.VK_CONTROL, "shift": win32con.VK_SHIFT, "alt": win32con.VK_MENU}
KEYS = {letter.lower(): ord(letter) for letter in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"}
KEYS.update({f"f{n}": win32con.VK_F1 + n - 1 for n in range(1, 25)})
KEYS.update({
    "enter": win32con.VK_RETURN, "escape": win32con.VK_ESCAPE, "backspace": win32con.VK_BACK,
    "delete": win32con.VK_DELETE, "tab": win32con.VK_TAB, "space": win32con.VK_SPACE,
    "left": win32con.VK_LEFT, "right": win32con.VK_RIGHT, "up": win32con.VK_UP, "down": win32con.VK_DOWN,
    "home": win32con.VK_HOME, "end": win32con.VK_END, "pageup": win32con.VK_PRIOR,
    "pagedown": win32con.VK_NEXT, "insert": win32con.VK_INSERT,
    "plus": 0xBB, "minus": 0xBD, "comma": 0xBC, "period": 0xBE, "slash": 0xBF,
    "backslash": 0xDC, "semicolon": 0xBA, "quote": 0xDE, "leftbracket": 0xDB, "rightbracket": 0xDD,
})
EXTENDED = {KEYS[key] for key in ("delete", "insert", "left", "right", "up", "down", "home", "end", "pageup", "pagedown")}
BUTTONS = {
    "left": (win32con.MOUSEEVENTF_LEFTDOWN, win32con.MOUSEEVENTF_LEFTUP),
    "right": (win32con.MOUSEEVENTF_RIGHTDOWN, win32con.MOUSEEVENTF_RIGHTUP),
    "middle": (win32con.MOUSEEVENTF_MIDDLEDOWN, win32con.MOUSEEVENTF_MIDDLEUP),
}


class KeyboardInput(Structure):
    _fields_ = [
        ("vk", wintypes.WORD), ("scan", wintypes.WORD), ("flags", wintypes.DWORD),
        ("time", wintypes.DWORD), ("extra", wintypes.WPARAM),
    ]


class MouseInput(Structure):
    _fields_ = [
        ("x", wintypes.LONG), ("y", wintypes.LONG), ("data", wintypes.DWORD),
        ("flags", wintypes.DWORD), ("time", wintypes.DWORD), ("extra", wintypes.WPARAM),
    ]


class InputValue(Union):
    _fields_ = [("keyboard", KeyboardInput), ("mouse", MouseInput)]


class Input(Structure):
    _fields_ = [("kind", wintypes.DWORD), ("value", InputValue)]


def keyboard(vk, up=False, scan=0):
    flags = (0x0001 if vk in EXTENDED else 0) | (0x0002 if up else 0) | (0x0004 if scan else 0)
    code = scan or windll.user32.MapVirtualKeyW(vk, 0)
    return Input(1, InputValue(keyboard=KeyboardInput(vk, code, flags, 0, 0)))


def mouse(flags, data=0):
    return Input(0, InputValue(mouse=MouseInput(0, 0, data, flags, 0, 0)))


def send(events):
    if not events:
        return
    array = (Input * len(events))(*events)
    if windll.user32.SendInput(len(events), array, sizeof(Input)) != len(events):
        raise OSError("Windows could not deliver all input to StarDraft.")


def find_editor(executable):
    matches = {}

    def inspect(window, _):
        if not win32gui.IsWindowVisible(window):
            return
        try:
            pid = win32process.GetWindowThreadProcessId(window)[1]
            if pid in matches:
                return
            handle = win32api.OpenProcess(win32con.PROCESS_QUERY_INFORMATION | win32con.PROCESS_VM_READ, False, pid)
            try:
                path = Path(win32process.GetModuleFileNameEx(handle, 0))
            finally:
                handle.Close()
            if path == executable:
                matches[pid] = window
        except pywintypes.error:
            return

    win32gui.EnumWindows(inspect, None)
    if len(matches) > 1:
        raise OSError("Multiple windows were launched from the same StarDraft executable. Use --editor-pid to select a process.")
    if not matches:
        raise OSError(f"Start StarDraft from {executable} and try again.")
    return LiveEditor(next(iter(matches)))


class LiveEditor:
    def __init__(self, pid: int):
        # Match image pixels and pointer coordinates even on a scaled display.
        windll.user32.SetProcessDpiAwarenessContext(wintypes.HANDLE(-4))
        self.pid = pid
        self.process = win32api.OpenProcess(
            win32con.PROCESS_QUERY_INFORMATION | win32con.PROCESS_VM_READ | win32con.SYNCHRONIZE, False, pid,
        )
        name = Path(win32process.GetModuleFileNameEx(self.process, 0)).stem.casefold()
        if "stardraft" not in name:
            raise OSError("The supplied PID does not belong to a StarDraft executable.")

    def alive(self):
        return win32process.GetExitCodeProcess(self.process) == 259  # STILL_ACTIVE

    def owns(self, window):
        return (
            self.alive()
            and win32gui.IsWindow(window)
            and win32process.GetWindowThreadProcessId(window)[1] == self.pid
        )

    def bounds(self, window):
        if not self.owns(window) or not win32gui.IsWindowVisible(window) or win32gui.IsIconic(window):
            raise OSError("That StarDraft window is closed, hidden or minimized. List the current editor windows.")
        _, _, width, height = win32gui.GetClientRect(window)
        left, top = win32gui.ClientToScreen(window, (0, 0))
        return left, top, left + width, top + height

    def windows(self):
        found = []
        foreground = win32gui.GetForegroundWindow()

        def collect(window, _):
            if self.owns(window) and win32gui.IsWindowVisible(window):
                _, _, width, height = win32gui.GetClientRect(window)
                if width > 0 and height > 0:
                    found.append({
                        "window": window, "title": win32gui.GetWindowText(window), "foreground": window == foreground,
                        "owner": win32gui.GetWindow(window, win32con.GW_OWNER) or None,
                        "width": width, "height": height, "minimized": bool(win32gui.IsIconic(window)),
                    })

        win32gui.EnumWindows(collect, None)
        return {"ok": True, "windows": found}

    def focus(self, window, activate=False):
        self.bounds(window)
        active_window = window
        # SDL menus can receive pointer input while their owner keeps keyboard focus.
        while win32gui.GetWindowLong(active_window, win32con.GWL_EXSTYLE) & 0x08000000:  # WS_EX_NOACTIVATE
            owner = win32gui.GetWindow(active_window, win32con.GW_OWNER)
            if not self.owns(owner):
                break
            active_window = owner
        if activate and win32gui.GetForegroundWindow() != active_window:
            try:
                win32gui.SetForegroundWindow(active_window)
            except pywintypes.error:
                pass
        if win32gui.GetForegroundWindow() != active_window:
            raise OSError("StarDraft input requires the selected window or its owner to be in the foreground.")

    def pointer(self, window, point):
        left, top, right, bottom = self.bounds(window)
        x, y = point
        if not 0 <= x < right - left or not 0 <= y < bottom - top:
            raise ValueError("Pointer coordinates are outside the StarDraft screenshot.")
        position = (left + x, top + y)
        pointed = win32gui.WindowFromPoint(position)
        if pointed != window and not win32gui.IsChild(window, pointed):
            raise OSError("Another window covers that point. List windows to find the active StarDraft popup.")
        win32api.SetCursorPos(position)

    def run(self, name, args):
        if name == "editor_windows":
            return self.windows(), None
        window = args["window"]
        if name == "editor_screenshot":
            left, top, right, bottom = self.bounds(window)
            image = ImageGrab.grab(window=window)
            if image.size != (right - left, bottom - top):
                raise OSError("The StarDraft window changed size during capture. Capture it again.")
            buffer = BytesIO()
            image.save(buffer, format="PNG")
            return {"ok": True, "window": window, "width": image.width, "height": image.height}, buffer.getvalue()

        self.focus(window, activate=True)
        if name == "editor_key":
            *mods, key = [part.strip().lower() for part in args["key"].split("+")]
            if (key not in KEYS or any(mod not in MODIFIERS for mod in mods) or len(mods) != len(set(mods))
                    or ("alt" in mods and key in {"tab", "escape", "space"})
                    or ("ctrl" in mods and key == "escape")):
                raise ValueError("Use an editor key such as Ctrl+S, Shift+Tab or Escape.")
            keys = [MODIFIERS[mod] for mod in mods] + [KEYS[key]]
            send([keyboard(vk) for vk in keys] + [keyboard(vk, up=True) for vk in reversed(keys)])
        elif name == "editor_type":
            encoded = args["text"].encode("utf-16-le")
            units = [int.from_bytes(encoded[i:i + 2], "little") for i in range(0, len(encoded), 2)]
            if any(not unit for unit in units):
                raise ValueError("Text cannot contain a NUL character.")
            send([keyboard(0, up=up, scan=unit) for unit in units for up in (False, True)])
        elif name in {"editor_move", "editor_scroll"}:
            self.pointer(window, args["point"])
            self.focus(window)
            if name == "editor_scroll":
                horizontal = args.get("axis") == "horizontal"
                flags = win32con.MOUSEEVENTF_HWHEEL if horizontal else win32con.MOUSEEVENTF_WHEEL
                steps = -args["steps"] if horizontal else args["steps"]
                send([mouse(flags, steps * 120)])
        else:
            down, up = BUTTONS[args.get("button", "left")]
            points = args["points"] if name == "editor_drag" else [args["point"]]
            self.pointer(window, points[0])
            self.focus(window)
            mods = [MODIFIERS[mod] for mod in args.get("modifiers", [])]
            if name == "editor_click":
                events = [mouse(down), mouse(up)] * args.get("count", 1)
                send([keyboard(vk) for vk in mods] + events + [keyboard(vk, up=True) for vk in reversed(mods)])
            else:
                try:
                    send([keyboard(vk) for vk in mods] + [mouse(down)])
                    for point in points[1:]:
                        time.sleep(0.03)
                        self.focus(window)
                        self.pointer(window, point)
                    time.sleep(0.03)
                finally:
                    send([mouse(up)] + [keyboard(vk, up=True) for vk in reversed(mods)])
        return {"ok": True, "window": window}, None
