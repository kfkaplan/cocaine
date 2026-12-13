# Included in classic_filesystem_guest.py: persistent QuickTime objects stay
# in the same Leopard process as their descriptors. No host paths cross this
# interface; an open request carries an already-authorized descriptor.
class QuickTimeService(object):
    def __init__(self):
        self.qt = ctypes.CDLL("/System/Library/Frameworks/QuickTime.framework/QuickTime")
        self.qd = ctypes.CDLL(
            "/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
        self.files = {}
        self.movies = {}
        self.movie_files = {}
        self.retired_files = {}
        self.boxes = {}
        self.controllers = {}
        self.frames = {}
        self.next_id = 1
        self.started = False
        signatures = {
            "EnterMovies": ([], short),
            "ExitMovies": ([], None),
            "GetMoviesError": ([], short),
            "OpenMovieFile": ([pointer, pointer, ctypes.c_byte], short),
            "CloseMovieFile": ([short], short),
            "NewMovieFromFile": ([pointer, short, pointer, pointer, short, pointer], short),
            "DisposeMovie": ([pointer], None),
            "GetMovieBox": ([pointer, pointer], None),
            "SetMovieBox": ([pointer, pointer], None),
            "GetMovieTime": ([pointer, pointer], ctypes.c_int32),
            "GetMoviePreferredRate": ([pointer], ctypes.c_int32),
            "SetMovieTimeValue": ([pointer, ctypes.c_int32], None),
            "PrerollMovie": ([pointer, ctypes.c_int32, ctypes.c_int32], short),
            "StartMovie": ([pointer], None),
            "StopMovie": ([pointer], None),
            "IsMovieDone": ([pointer], byte),
            "MoviesTask": ([pointer, ctypes.c_int32], None),
            "UpdateMovie": ([pointer], None),
            "SetMovieGWorld": ([pointer, pointer, pointer], None),
            "NewMovieController": ([pointer, pointer, ctypes.c_int32], pointer),
            "DisposeMovieController": ([pointer], ctypes.c_int32),
        }
        for name, signature in signatures.items():
            function = getattr(self.qt, name)
            function.argtypes, function.restype = signature
        for name, signature in {
            "NewGWorld": ([pointer, short, pointer, pointer, pointer, ctypes.c_int32], short),
            "DisposeGWorld": ([pointer], None),
            "GetGWorldPixMap": ([pointer], pointer),
            "LockPixels": ([pointer], byte),
            "UnlockPixels": ([pointer], None),
            "GetPixBaseAddr": ([pointer], pointer),
            "GetPixRowBytes": ([pointer], ctypes.c_int32),
        }.items():
            function = getattr(self.qd, name)
            function.argtypes, function.restype = signature

    def identifier(self):
        result = self.next_id
        if result > 0xffffffff:
            raise RuntimeError("QuickTime identifier space exhausted")
        self.next_id += 1
        return result

    def request(self, payload, descriptor):
        if not payload:
            return -50, ""
        command, data = payload[0], payload[1:]
        if command == "I" and not data and descriptor < 0:
            result = self.qt.EnterMovies()
            if not result:
                self.started = True
            return result, ""
        if command == "E" and not data and descriptor < 0:
            # Do not silently destroy objects a client may still hold.
            if self.files or self.movies or self.controllers:
                return -47, ""
            self.qt.ExitMovies()
            self.started = False
            return 0, ""
        if command == "e" and not data and descriptor < 0:
            return self.qt.GetMoviesError(), ""
        if command == "O" and len(data) == 1 and descriptor >= 0:
            # Keep the /dev/fd path valid until all movies using it are gone.
            owned = os.dup(descriptor)
            try:
                ref = (byte * FSREF_SIZE)()
                error = core.FSPathMakeRef("/dev/fd/%d" % owned, ref, None)
                spec = ctypes.create_string_buffer(70)
                if not error:
                    error = core.FSGetCatalogInfo(ref, 0, None, None, spec, None)
                number = short()
                if not error:
                    error = self.qt.OpenMovieFile(spec, ctypes.byref(number), ord(data))
                if error:
                    return error, ""
                key = self.identifier()
                self.files[key] = (number.value, owned)
                owned = -1
                return 0, struct.pack(">I", key)
            finally:
                if owned >= 0:
                    os.close(owned)
        if descriptor >= 0:
            return -50, ""
        if command == "F" and len(data) == 4:
            key = struct.unpack(">I", data)[0]
            if key not in self.files:
                return -51, ""
            number, owned = self.files[key]
            error = self.qt.CloseMovieFile(number)
            if not error:
                del self.files[key]
                if key in self.movie_files.values():
                    self.retired_files[key] = owned
                else:
                    os.close(owned)
            return error, ""
        if command == "N" and len(data) == 8:
            key, resource_id, flags = struct.unpack(">Ihh", data)
            if key not in self.files:
                return -51, ""
            movie, resource_id = pointer(), short(resource_id)
            name = ctypes.create_string_buffer(256)
            changed = byte()
            error = self.qt.NewMovieFromFile(ctypes.byref(movie), self.files[key][0],
                ctypes.byref(resource_id), name, flags, ctypes.byref(changed))
            if error:
                return error, ""
            if not movie.value:
                return -2009, ""
            box = ctypes.create_string_buffer(8)
            self.qt.GetMovieBox(movie, box)
            top, left, bottom, right = struct.unpack(">hhhh", box.raw)
            width, height = right - left, bottom - top
            if width <= 0 or height <= 0 or width > 4095 or height > 4096:
                self.qt.DisposeMovie(movie)
                return -50, ""
            bounds = ctypes.create_string_buffer(struct.pack(">hhhh", 0, 0, height, width), 8)
            world = pointer()
            error = self.qd.NewGWorld(ctypes.byref(world), 32, bounds, None, None, 0)
            if error or not world.value:
                self.qt.DisposeMovie(movie)
                return error or -108, ""
            self.qt.SetMovieGWorld(movie, world, None)
            error = self.qt.GetMoviesError()
            if not error:
                self.qt.SetMovieBox(movie, bounds)
                error = self.qt.GetMoviesError()
            if error:
                self.qt.DisposeMovie(movie)
                self.qd.DisposeGWorld(world)
                return error, ""
            movie_id = self.identifier()
            self.movies[movie_id] = (movie, world, width, height)
            self.movie_files[movie_id] = key
            self.boxes[movie_id] = box.raw
            length = ord(name.raw[0])
            return 0, struct.pack(">IhB", movie_id, resource_id.value, changed.value) + name.raw[:length + 1]
        if len(data) < 4:
            return -50, ""
        key = struct.unpack(">I", data[:4])[0]
        data = data[4:]
        if command == "H" and not data:
            if key not in self.controllers:
                return -50, ""
            movie_id, controller = self.controllers[key]
            error = self.qt.DisposeMovieController(controller)
            if not error:
                del self.controllers[key]
            return 0, struct.pack(">i", error)
        if key not in self.movies:
            return -50, ""
        movie, world, width, height = self.movies[key]
        if command == "X" and not data:
            if any(item[0] == key for item in self.controllers.values()):
                return -47, ""
            self.qt.DisposeMovie(movie)
            self.qd.DisposeGWorld(world)
            del self.movies[key]
            file_id = self.movie_files.pop(key)
            if file_id in self.retired_files and file_id not in self.movie_files.values():
                os.close(self.retired_files.pop(file_id))
            self.boxes.pop(key, None)
            self.frames.pop(key, None)
            return 0, ""
        if command == "B" and not data:
            return 0, self.boxes[key]
        if command == "C" and len(data) == 12:
            rect = ctypes.create_string_buffer(data[:8], 8)
            flags = struct.unpack(">i", data[8:])[0]
            controller = self.qt.NewMovieController(movie, rect, flags)
            error = self.qt.GetMoviesError()
            if not controller:
                return error or -50, ""
            logical_box = ctypes.create_string_buffer(8)
            self.qt.GetMovieBox(movie, logical_box)
            error = self.qt.GetMoviesError()
            if error:
                self.qt.DisposeMovieController(controller)
                return error, ""
            # NewMovieController changes the movie's destination port.
            self.qt.SetMovieGWorld(movie, world, None)
            error = self.qt.GetMoviesError()
            if not error:
                # The guest rectangle is in its destination port's space.
                # Render the whole frame at the GWorld's origin, and return
                # QuickTime's actual controller-adjusted rectangle separately.
                local = ctypes.create_string_buffer(
                    struct.pack(">hhhh", 0, 0, height, width), 8)
                self.qt.SetMovieBox(movie, local)
                error = self.qt.GetMoviesError()
            if error:
                self.qt.DisposeMovieController(controller)
                return error, ""
            self.boxes[key] = logical_box.raw
            controller_id = self.identifier()
            self.controllers[controller_id] = (key, controller)
            return 0, struct.pack(">I", controller_id)
        if command in ("S", "T", "D", "t", "q", "U") and not data:
            if command == "D":
                return 0, struct.pack(">B", bool(self.qt.IsMovieDone(movie)))
            if command == "t":
                return 0, struct.pack(">i", self.qt.GetMovieTime(movie, None))
            if command == "q":
                return 0, struct.pack(">i", self.qt.GetMoviePreferredRate(movie))
            if command == "S":
                self.qt.StartMovie(movie)
            elif command == "T":
                self.qt.StopMovie(movie)
            else:
                self.qt.UpdateMovie(movie)
            return self.qt.GetMoviesError(), ""
        if command == "M" and len(data) == 4:
            self.qt.MoviesTask(movie, struct.unpack(">i", data)[0])
            return self.qt.GetMoviesError(), ""
        if command == "p" and len(data) == 8:
            at, rate = struct.unpack(">ii", data)
            return self.qt.PrerollMovie(movie, at, rate), ""
        if command == "s" and len(data) == 4:
            self.qt.SetMovieTimeValue(movie, struct.unpack(">i", data)[0])
            return self.qt.GetMoviesError(), ""
        if command == "V" and not data:
            pixmap = self.qd.GetGWorldPixMap(world)
            if not pixmap or not self.qd.LockPixels(pixmap):
                return -108, ""
            try:
                rowbytes = self.qd.GetPixRowBytes(pixmap) & 0x3fff
                total = rowbytes * height
                base = self.qd.GetPixBaseAddr(pixmap)
                if not base or rowbytes < width * 4:
                    return -108, ""
                self.frames[key] = (rowbytes, ctypes.string_at(base, total))
                return 0, struct.pack(">III", width, height, rowbytes)
            finally:
                self.qd.UnlockPixels(pixmap)
        if command == "P" and len(data) == 8:
            offset, length = struct.unpack(">II", data)
            if key not in self.frames:
                return -50, ""
            rowbytes, frame = self.frames[key]
            if length > 65536 or offset > len(frame) or length > len(frame) - offset:
                return -50, ""
            return 0, struct.pack(">III", width, height, rowbytes) + frame[offset:offset + length]
        return -4, ""


quicktime_service = None
