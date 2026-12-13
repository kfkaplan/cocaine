"""Exercise the actual guest menu publisher and idle action socket, and the
window bridge's publishing of a window's own pixels."""
import base64
import os
from pathlib import Path
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time


GUEST = r'''
import ctypes
objc = ctypes.CDLL("/usr/lib/libobjc.A.dylib")
kit = ctypes.CDLL("/System/Library/Frameworks/AppKit.framework/AppKit")
ptr = ctypes.c_void_p
objc.objc_getClass.argtypes = [ctypes.c_char_p]
objc.objc_getClass.restype = ptr
objc.sel_registerName.argtypes = [ctypes.c_char_p]
objc.sel_registerName.restype = ptr
objc.objc_msgSend.restype = ptr

def msg(obj, name, *args):
    objc.objc_msgSend.argtypes = [ptr, ptr] + [ptr] * len(args)
    return objc.objc_msgSend(obj, objc.sel_registerName(name), *args)

def cls(name):
    return objc.objc_getClass(name)

def text(value):
    return msg(cls("NSString"), "stringWithUTF8String:", value)

def menu(title):
    result = msg(msg(cls("NSMenu"), "alloc"), "initWithTitle:", text(title))
    msg(result, "setAutoenablesItems:", 0)
    return result

def item(title, action, key):
    return msg(msg(cls("NSMenuItem"), "alloc"),
               "initWithTitle:action:keyEquivalent:", text(title),
               objc.sel_registerName(action) if action else 0, text(key))

pool = msg(msg(cls("NSAutoreleasePool"), "alloc"), "init")
app = msg(cls("NSApplication"), "sharedApplication")
bar = menu("Test")
root = item("Test", "", "")
sub = menu("Test")
msg(root, "setSubmenu:", sub)
msg(bar, "addItem:", root)
checked = item("Checked", "", "")
msg(checked, "setState:", 1)
msg(checked, "setEnabled:", 0)
msg(sub, "addItem:", checked)
nested = item("Nested", "", "")
child = menu("Nested")
msg(nested, "setSubmenu:", child)
msg(sub, "addItem:", nested)
quit = item("Quit Bridge", "terminate:", "q")
msg(quit, "setTarget:", app)
msg(quit, "setEnabled:", 1)
msg(child, "addItem:", quit)
msg(app, "setMainMenu:", bar)
msg(app, "activateIgnoringOtherApps:", 1)
msg(app, "run")
'''

CARBON_GUEST = r'''
import ctypes
carbon = ctypes.CDLL("/System/Library/Frameworks/Carbon.framework/Carbon")
libc = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
ptr = ctypes.c_void_p
carbon.CreateNewMenu.argtypes = [ctypes.c_short, ctypes.c_uint32, ptr]
carbon.AppendMenuItemTextWithCFString.argtypes = [ptr, ptr, ctypes.c_uint32,
                                                ctypes.c_uint32, ptr]
carbon.CFStringCreateWithCString.argtypes = [ptr, ctypes.c_char_p, ctypes.c_uint32]
carbon.CFStringCreateWithCString.restype = ptr
carbon.SetMenuTitleWithCFString.argtypes = [ptr, ptr]
carbon.InsertMenu.argtypes = [ptr, ctypes.c_short]
carbon.SetMenuItemHierarchicalMenu.argtypes = [ptr, ctypes.c_uint16, ptr]
carbon.SetItemMark.argtypes = [ptr, ctypes.c_uint16, ctypes.c_uint16]
carbon.SetMenuItemCommandKey.argtypes = [ptr, ctypes.c_uint16, ctypes.c_ubyte,
                                       ctypes.c_uint16]
carbon.GetApplicationEventTarget.restype = ptr
carbon.InstallEventHandler.argtypes = [ptr, ptr, ctypes.c_uint32, ptr, ptr, ptr]
carbon.GetEventParameter.argtypes = [ptr, ctypes.c_uint32, ctypes.c_uint32,
                                    ptr, ctypes.c_uint32, ptr, ptr]
carbon.GetCurrentProcess.argtypes = [ptr]
carbon.TransformProcessType.argtypes = [ptr, ctypes.c_uint32]
carbon.SetFrontProcess.argtypes = [ptr]

def text(value):
    return carbon.CFStringCreateWithCString(0, value, 0x08000100)

def menu(ident, title):
    result = ptr()
    assert carbon.CreateNewMenu(ident, 0, ctypes.byref(result)) == 0
    carbon.SetMenuTitleWithCFString(result, text(title))
    return result

def append(menu, title, attributes, command):
    assert carbon.AppendMenuItemTextWithCFString(menu, text(title), attributes,
                                                 command, 0) == 0

root = menu(100, "Test")
append(root, "Checked", 1, 0)
carbon.SetItemMark(root, 1, 0x12)
append(root, "Nested", 0, 0)
child = menu(101, "Nested")
append(child, "Quit Bridge", 0, 0x71756974)
carbon.SetMenuItemCommandKey(child, 1, 0, ord("q"))
carbon.SetMenuItemHierarchicalMenu(root, 2, child)
carbon.InsertMenu(root, 0)
carbon.DrawMenuBar()
psn = (ctypes.c_uint32 * 2)()
carbon.GetCurrentProcess(psn)
carbon.TransformProcessType(psn, 1)
carbon.SetFrontProcess(psn)

CALLBACK = ctypes.CFUNCTYPE(ctypes.c_int32, ptr, ptr, ptr)
def command(handler, event, context):
    result = (ctypes.c_uint32 * 4)()
    status = carbon.GetEventParameter(event, 0x2d2d2d2d, 0x68636d64,
                                     0, 16, 0, result)
    if status == 0 and result[1] == 0x71756974:
        libc.exit(0)
    return -9874
callback = CALLBACK(command)
event_type = (ctypes.c_uint32 * 2)(0x636d6473, 1)
assert carbon.InstallEventHandler(carbon.GetApplicationEventTarget(),
                                 callback, 1, event_type, 0, 0) == 0
carbon.RunApplicationEventLoop()
'''

WINDOW_GUEST = r'''
import ctypes
objc = ctypes.CDLL("/usr/lib/libobjc.A.dylib")
kit = ctypes.CDLL("/System/Library/Frameworks/AppKit.framework/AppKit")
ptr = ctypes.c_void_p
class Rect(ctypes.Structure):
    _fields_ = [("x", ctypes.c_float), ("y", ctypes.c_float),
                ("w", ctypes.c_float), ("h", ctypes.c_float)]
objc.objc_getClass.argtypes = [ctypes.c_char_p]
objc.objc_getClass.restype = ptr
objc.sel_registerName.argtypes = [ctypes.c_char_p]
objc.sel_registerName.restype = ptr
objc.objc_msgSend.restype = ptr

def msg(obj, name, *args):
    objc.objc_msgSend.argtypes = [ptr, ptr] + [type(a) if isinstance(a, Rect) else ptr
                                               for a in args]
    return objc.objc_msgSend(obj, objc.sel_registerName(name), *args)

def cls(name):
    return objc.objc_getClass(name)

pool = msg(msg(cls("NSAutoreleasePool"), "alloc"), "init")
app = msg(cls("NSApplication"), "sharedApplication")
window = msg(msg(cls("NSWindow"), "alloc"), "initWithContentRect:styleMask:backing:defer:",
             Rect(100, 300, 200, 150), 1 | 2 | 8, 2, 0)
msg(window, "setBackgroundColor:", msg(cls("NSColor"), "redColor"))
msg(window, "makeKeyAndOrderFront:", 0)
msg(window, "display")
msg(app, "activateIgnoringOtherApps:", 1)
msg(app, "run")
'''


def read_surface(path):
    data = path.read_bytes()
    if len(data) < 64:
        return None, data
    fields = struct.unpack("<4I2I2i2I3I", data[:52])
    if fields[0] != 0x4E495743 or fields[1] & 1:
        return None, data
    return fields, data


def check_window(process, temp, arch):
    """The guest's titled 200x150 red window appears as its own pixels, with
    its frame described, and moves and resizes when the viewer asks."""
    started = time.monotonic()
    found = None
    while time.monotonic() - started < 60 and not found:
        if process.poll() is not None:
            raise AssertionError("guest ended before publishing its window")
        for path in Path(temp).glob("cocaine.session.%d.*/window-*" % process.pid):
            if path.name.count(".tmp"):
                continue
            fields, data = read_surface(path)
            if not fields or fields[4] != 200 or not fields[3] & 8:
                continue
            (magic, sequence, ident, flags, width, height, x, y, capacity, owner,
             frame, title, parent) = fields
            assert owner == process.pid, owner
            assert flags & 1 == (1 if arch == "ppc" else 0), flags
            # The content, the title bar above it.
            assert height > 150 and height < 200, height
            assert x == 100 and 0 < y < 1024, (x, y)
            # Titled, closable and resizable; its title bar is all above the content.
            assert frame == 1 | 2 | 8, frame
            assert title == height - 150 and parent == 0, (title, parent)
            at = 64 + ((height - 75) * width + 100) * 4
            pixel = data[at:at + 4]
            a, r, g, b = pixel if flags & 1 else (pixel[3], pixel[2], pixel[1], pixel[0])
            assert a == 255 and r > 200 and g < 60 and b < 60, pixel
            found = path, ident, height
            break
        time.sleep(0.1)
    if not found:
        raise AssertionError("no published, described window")
    path, ident, height = found
    # The Mac moved and resized the native window: the guest follows.
    request = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    target = str(path.parent / ("menus-%d.input" % process.pid))
    request.sendto(struct.pack("<3I", 0x4D4F5645, ident, 300 << 16 | 200), target)
    request.sendto(struct.pack("<3I", 0x53495A45, ident, 260 << 16 | (height + 40)), target)
    started = time.monotonic()
    while time.monotonic() - started < 20:
        fields, _ = read_surface(path)
        if fields and fields[4:8] == (260, height + 40, 300, 200):
            return True
        time.sleep(0.1)
    raise AssertionError("window not moved and resized: %r" % (fields,))


def main():
    binary, root, arch = sys.argv[1:4]
    flavor = sys.argv[4] if len(sys.argv) > 4 else "cocoa"
    python = Path(root) / "usr/bin/python2.5"
    if not python.exists():
        return 77
    env = dict(os.environ, COCAINE_INTEGRATED="1", COCAINE_NO_VIEWER="1")
    started = time.monotonic()
    with tempfile.TemporaryFile(mode="w+b") as output:
        process = subprocess.Popen(
            [binary, "--sysroot", root, "--arch", arch, "--",
             str(python), "-c", {"carbon": CARBON_GUEST,
                                 "window": WINDOW_GUEST}.get(flavor, GUEST)],
            env=env, stdout=output, stderr=output, start_new_session=True)
        try:
            temp = subprocess.check_output(
                ["getconf", "DARWIN_USER_TEMP_DIR"], text=True).strip()
            if flavor == "window":
                check_window(process, temp, arch)
                print("%s window: its own pixels were published" % arch)
                return 0
            snapshot = None
            record = None
            while time.monotonic() - started < 60:
                if process.poll() is not None:
                    raise AssertionError("guest ended before publishing menus")
                candidates = list(Path(temp).glob(
                    "cocaine.session.%d.*/menus-%d" % (process.pid, process.pid)))
                if candidates:
                    snapshot = candidates[0]
                    lines = snapshot.read_text().splitlines()
                    # "S revision active [ui_mode ui_options]": active is the third field.
                    if lines and len(lines[0].split()) > 2 and lines[0].split()[2] == "1":
                        records = [line.split() for line in lines if line.startswith("M ")]
                        titles = {base64.b64decode(row[6]).decode(): row
                                  for row in records if row[6] != "-"}
                        if "Quit Bridge" in titles:
                            record = titles["Quit Bridge"]
                            checked = titles["Checked"]
                            assert int(checked[3]) == 2, checked
                            assert int(record[3]) == 1, record
                            assert int(record[4]) == ord("q"), record
                            assert int(record[5]) == 1, record
                            assert record[2] == titles["Nested"][1], record
                            break
                time.sleep(0.05)
            assert record is not None, "no active guest menu snapshot"
            # No window events: this must wake the guest's idle run loop itself.
            with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as channel:
                revision = int(lines[0].split()[1])
                # A stale revision must not invoke the action.
                channel.sendto(struct.pack("=II", revision + 1, int(record[1])),
                               str(snapshot) + ".input")
                time.sleep(0.2)
                assert process.poll() is None, "stale selection invoked Quit"
                channel.sendto(struct.pack("=II", revision, int(record[1])),
                               str(snapshot) + ".input")
            assert process.wait(timeout=5) == 0, "guest Quit action failed"
            print("%s %s: menu tree, state, shortcut, stale request and idle Quit passed" %
                  (arch, flavor))
            return 0
        except (AssertionError, subprocess.TimeoutExpired) as error:
            print(error, file=sys.stderr)
            output.seek(0)
            print(output.read().decode(errors="replace")[-12000:], file=sys.stderr)
            return 1
        finally:
            if process.poll() is None:
                os.kill(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    os.kill(process.pid, signal.SIGKILL)
                    process.wait()


if __name__ == "__main__":
    sys.exit(main())
