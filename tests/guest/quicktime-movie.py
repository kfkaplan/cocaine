import ctypes
import os
import sys
import time

core = ctypes.CDLL("/System/Library/Frameworks/CoreServices.framework/CoreServices")
qd = ctypes.CDLL("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
qt = ctypes.CDLL("/System/Library/Frameworks/QuickTime.framework/QuickTime")
pointer = ctypes.c_void_p
short = ctypes.c_short


class Rect(ctypes.Structure):
    _fields_ = [("top", short), ("left", short), ("bottom", short), ("right", short)]


core.FSPathMakeRef.argtypes = [ctypes.c_char_p, pointer, pointer]
core.FSPathMakeRef.restype = short
core.FSGetCatalogInfo.argtypes = [pointer, ctypes.c_uint, pointer, pointer, pointer, pointer]
core.FSGetCatalogInfo.restype = short
qt.EnterMovies.restype = short
qt.OpenMovieFile.argtypes = [pointer, pointer, ctypes.c_byte]
qt.OpenMovieFile.restype = short
qt.NewMovieFromFile.argtypes = [pointer, short, pointer, pointer, short, pointer]
qt.NewMovieFromFile.restype = short
qt.CloseMovieFile.argtypes = [short]
qt.CloseMovieFile.restype = short
qt.GetMovieBox.argtypes = [pointer, pointer]
qt.GetMovieTime.argtypes = [pointer, pointer]
qt.GetMovieTime.restype = ctypes.c_int32
qt.GetMoviesError.restype = short
qt.GetMoviesStickyError.restype = short
qt.SetMovieGWorld.argtypes = [pointer, pointer, pointer]
qt.SetMovieBox.argtypes = [pointer, pointer]
qt.SetMovieTimeValue.argtypes = [pointer, ctypes.c_int32]
qt.PrerollMovie.argtypes = [pointer, ctypes.c_int32, ctypes.c_int32]
qt.PrerollMovie.restype = short
for name in ("UpdateMovie", "StartMovie", "StopMovie", "DisposeMovie"):
    getattr(qt, name).argtypes = [pointer]
qt.MoviesTask.argtypes = [pointer, ctypes.c_int32]
qt.NewMovieController.argtypes = [pointer, pointer, ctypes.c_int32]
qt.NewMovieController.restype = pointer
qt.DisposeMovieController.argtypes = [pointer]
qt.DisposeMovieController.restype = ctypes.c_int32
qd.NewGWorld.argtypes = [pointer, short, pointer, pointer, pointer, ctypes.c_int32]
qd.NewGWorld.restype = short
qd.DisposeGWorld.argtypes = [pointer]
qd.GetGWorldPixMap.argtypes = [pointer]
qd.GetGWorldPixMap.restype = pointer
qd.LockPixels.argtypes = [pointer]
qd.LockPixels.restype = ctypes.c_ubyte
qd.UnlockPixels.argtypes = [pointer]
qd.GetPixBaseAddr.argtypes = [pointer]
qd.GetPixBaseAddr.restype = pointer
qd.GetPixRowBytes.argtypes = [pointer]
qd.GetPixRowBytes.restype = ctypes.c_int

assert qt.EnterMovies() == 0
file_ref = None
movie = pointer()
world = pointer()
pixmap = None
controller = None
descriptor = None
try:
    ref = ctypes.create_string_buffer(80)
    spec = ctypes.create_string_buffer(70)
    path = "/System/Library/Compositions/Fish.mov"
    if len(sys.argv) > 1 and sys.argv[1] == "descriptor":
        descriptor = os.open(path, os.O_RDONLY)
        path = "/dev/fd/%d" % descriptor
    assert core.FSPathMakeRef(path, ref, None) == 0
    assert core.FSGetCatalogInfo(ref, 0, None, None, spec, None) == 0
    number = short()
    assert qt.OpenMovieFile(spec, ctypes.byref(number), 1) == 0
    file_ref = number.value
    resource_id = short(0)
    assert qt.NewMovieFromFile(ctypes.byref(movie), file_ref, ctypes.byref(resource_id),
                               None, 1, None) == 0
    assert movie.value
    box = Rect()
    qt.GetMovieBox(movie, ctypes.byref(box))
    width, height = box.right - box.left, box.bottom - box.top
    assert (width, height) == (640, 480), (width, height)
    bounds = Rect(0, 0, height, width)
    assert qd.NewGWorld(ctypes.byref(world), 32, ctypes.byref(bounds), None, None, 0) == 0
    controller = qt.NewMovieController(movie, ctypes.byref(bounds), 0)
    assert controller
    pixmap = qd.GetGWorldPixMap(world)
    assert pixmap and qd.LockPixels(pixmap)
    base = qd.GetPixBaseAddr(pixmap)
    rowbytes = qd.GetPixRowBytes(pixmap) & 0x3fff
    assert base and rowbytes >= width * 4
    size = rowbytes * height
    ctypes.memset(base, 0x11, size)
    qt.SetMovieGWorld(movie, world, None)
    assert qt.GetMoviesError() == 0
    qt.SetMovieBox(movie, ctypes.byref(bounds))
    assert qt.PrerollMovie(movie, 0, 0x10000) == 0
    qt.SetMovieTimeValue(movie, 3000)
    qt.UpdateMovie(movie)
    qt.MoviesTask(movie, 0)
    first = ctypes.string_at(base, size)
    assert sum(c != "\x11" for c in first) > size / 4
    assert len(set(first[i:i + 4] for i in range(0, size, 4))) > 100

    qt.StartMovie(movie)
    start = qt.GetMovieTime(movie, None)
    changed = False
    for i in range(30):
        time.sleep(0.1)
        qt.MoviesTask(movie, 0)
        frame = ctypes.string_at(base, size)
        if qt.GetMovieTime(movie, None) > start and frame != first:
            changed = True
            break
    assert changed, "movie time or pixels did not advance"
    assert qt.GetMoviesError() == 0 and qt.GetMoviesStickyError() == 0
    qt.StopMovie(movie)
finally:
    if controller:
        qt.DisposeMovieController(controller)
    if movie.value:
        qt.DisposeMovie(movie)
    if pixmap:
        qd.UnlockPixels(pixmap)
    if world.value:
        qd.DisposeGWorld(world)
    if file_ref is not None:
        assert qt.CloseMovieFile(file_ref) == 0
    if descriptor is not None:
        os.close(descriptor)
    qt.ExitMovies()

print "QuickTime movie ok"
