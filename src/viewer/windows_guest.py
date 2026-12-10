# Runs inside the guest with Leopard's Python 2.5, as a normal window server
# client, for the viewer's macOS-integrated mode: it watches the guest's
# on-screen windows through the public CGWindowListCopyWindowInfo and streams
# each changed list to the viewer, front to back, one line a window:
#   S <count>
#   W <id> <layer> <x> <y> <width> <height> <alpha thousandths> <base64 title>
#   E
# Coordinates are guest display pixels with (0, 0) the display's top left.
import base64
import ctypes
import sys
import time

app = ctypes.CDLL(
    "/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
ptr = ctypes.c_void_p


# CGFloat is a 4-byte float everywhere a 32-bit Leopard guest runs.
class Rect(ctypes.Structure):
    _fields_ = [("x", ctypes.c_float), ("y", ctypes.c_float),
                ("w", ctypes.c_float), ("h", ctypes.c_float)]


app.CFStringCreateWithCString.argtypes = [ptr, ctypes.c_char_p, ctypes.c_uint32]
app.CFStringCreateWithCString.restype = ptr
app.CFStringGetCString.argtypes = [ptr, ctypes.c_char_p, ctypes.c_long,
                                   ctypes.c_uint32]
app.CFStringGetCString.restype = ctypes.c_ubyte
app.CFGetTypeID.argtypes = [ptr]
app.CFGetTypeID.restype = ctypes.c_ulong
app.CFStringGetTypeID.restype = ctypes.c_ulong
app.CFRelease.argtypes = [ptr]
app.CFArrayGetCount.argtypes = [ptr]
app.CFArrayGetCount.restype = ctypes.c_long
app.CFArrayGetValueAtIndex.argtypes = [ptr, ctypes.c_long]
app.CFArrayGetValueAtIndex.restype = ptr
app.CFDictionaryGetValue.argtypes = [ptr, ptr]
app.CFDictionaryGetValue.restype = ptr
app.CFNumberGetValue.argtypes = [ptr, ctypes.c_long, ptr]
app.CFNumberGetValue.restype = ctypes.c_ubyte
app.CGWindowListCopyWindowInfo.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
app.CGWindowListCopyWindowInfo.restype = ptr
app.CGRectMakeWithDictionaryRepresentation.argtypes = [ptr, ctypes.POINTER(Rect)]
app.CGRectMakeWithDictionaryRepresentation.restype = ctypes.c_ubyte


def string(value):
    result = app.CFStringCreateWithCString(None, value, 0x08000100)
    if not result:
        raise RuntimeError("cannot create a window list key")
    return result


NUMBER = string("kCGWindowNumber")
LAYER = string("kCGWindowLayer")
BOUNDS = string("kCGWindowBounds")
ALPHA = string("kCGWindowAlpha")
NAME = string("kCGWindowName")
STRING_TYPE = app.CFStringGetTypeID()
SINT32, FLOAT64 = 3, 13  # CFNumber types


def number(info, key, kind, holder):
    value = app.CFDictionaryGetValue(info, key)
    return bool(value and app.CFNumberGetValue(value, kind, ctypes.byref(holder)))


def snapshot():
    windows = app.CGWindowListCopyWindowInfo(1, 0)  # on screen, front to back
    if not windows:
        return None
    lines = []
    try:
        for index in range(app.CFArrayGetCount(windows)):
            info = app.CFArrayGetValueAtIndex(windows, index)
            if not info:
                continue
            ident = ctypes.c_int32()
            layer = ctypes.c_int32()
            alpha = ctypes.c_double(1.0)
            rect = Rect()
            bounds = app.CFDictionaryGetValue(info, BOUNDS)
            if (not number(info, NUMBER, SINT32, ident) or
                    not number(info, LAYER, SINT32, layer) or not bounds or
                    not app.CGRectMakeWithDictionaryRepresentation(
                        bounds, ctypes.byref(rect))):
                continue
            number(info, ALPHA, FLOAT64, alpha)
            name = ""
            title = app.CFDictionaryGetValue(info, NAME)
            if title and app.CFGetTypeID(title) == STRING_TYPE:
                held = ctypes.create_string_buffer(1024)
                if app.CFStringGetCString(title, held, 1024, 0x08000100):
                    name = held.value
            lines.append("W %d %d %d %d %d %d %d %s" % (
                ident.value, layer.value, int(round(rect.x)), int(round(rect.y)),
                int(round(rect.w)), int(round(rect.h)),
                int(round(alpha.value * 1000)), base64.b64encode(name) or "-"))
    finally:
        app.CFRelease(windows)
    return lines


last = None
changed_at = time.time()
while True:
    lines = snapshot()
    now = time.time()
    if lines is not None and lines != last:
        last = lines
        changed_at = now
        try:
            sys.stdout.write("\n".join(["S %d" % len(lines)] + lines + ["E", ""]))
            sys.stdout.flush()
        except IOError:
            break  # the viewer is gone
    # A window being moved or resized changes the list every look: follow it
    # closely while that is happening, and save the guest's CPU while not.
    time.sleep(1.0 / 60 if now - changed_at < 1.0 else 0.05)
