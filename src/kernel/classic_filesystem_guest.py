import ctypes
import os
import struct
import sys


core = ctypes.CDLL(
    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
    "CarbonCore.framework/CarbonCore")

byte = ctypes.c_ubyte
word = ctypes.c_uint16
short = ctypes.c_int16
count = ctypes.c_uint32
offset = ctypes.c_int64
pointer = ctypes.c_void_p

signatures = {
    "FSPathMakeRef": ([ctypes.c_char_p, pointer, pointer], short),
    "FSGetDataForkName": ([pointer], short),
    "FSGetResourceForkName": ([pointer], short),
    "FSOpenFork": ([pointer, word, pointer, byte, pointer], short),
    "FSReadFork": ([short, word, offset, count, pointer, pointer], short),
    "FSWriteFork": ([short, word, offset, count, pointer, pointer], short),
    "FSGetForkSize": ([short, pointer], short),
    "FSSetForkSize": ([short, word, offset], short),
    "FSCloseFork": ([short], short),
    "FSGetCatalogInfo": ([pointer, count, pointer, pointer, pointer, pointer], short),
    "FSNewAlias": ([pointer, pointer, pointer], short),
    "FSNewAliasMinimal": ([pointer, pointer], short),
    "FSResolveAlias": ([pointer, pointer, pointer, pointer], short),
    "FSResolveAliasFile": ([pointer, byte, pointer, pointer], short),
    "FSRefMakePath": ([pointer, pointer, count], short),
    "NewHandle": ([count], pointer),
    "GetHandleSize": ([pointer], count),
    "DisposeHandle": ([pointer], None),
}
for name, signature in signatures.items():
    function = getattr(core, name)
    function.argtypes, function.restype = signature

MAX_PAYLOAD = 1024 * 1024
FSREF_SIZE = 80
descriptors = {}
enumerations = {}
next_enumeration = 1
updates = {}
next_update = 1


def io_error(error):
    return {2: -43, 13: -54, 28: -34, 30: -44}.get(error.errno, -36)


class IOVec(ctypes.Structure):
    _fields_ = [("base", pointer), ("length", count)]


class Message(ctypes.Structure):
    _fields_ = [("name", pointer), ("name_length", count),
                ("iov", pointer), ("iov_count", count),
                ("control", pointer), ("control_length", count), ("flags", count)]


libc = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
libc.recvmsg.argtypes = [ctypes.c_int, pointer, ctypes.c_int]
libc.recvmsg.restype = ctypes.c_int
libc.fgetxattr.argtypes = [ctypes.c_int, ctypes.c_char_p, pointer,
                           count, count, ctypes.c_int]
libc.fgetxattr.restype = ctypes.c_int
libc.fsetxattr.argtypes = [ctypes.c_int, ctypes.c_char_p, pointer,
                           count, count, ctypes.c_int]
libc.fsetxattr.restype = ctypes.c_int
libc.__error.restype = ctypes.POINTER(ctypes.c_int)
libc.syscall.argtypes = [ctypes.c_int, ctypes.c_int, pointer, count, pointer]
libc.syscall.restype = ctypes.c_int
libc.fcntl.argtypes = [ctypes.c_int, ctypes.c_int, pointer]
libc.fcntl.restype = ctypes.c_int


def directory_names(descriptor):
    position = os.lseek(descriptor, 0, os.SEEK_CUR)
    names = []
    try:
        os.lseek(descriptor, 0, os.SEEK_SET)
        buffer = ctypes.create_string_buffer(16384)
        base = ctypes.c_uint64()
        while True:
            length = libc.syscall(344, descriptor, buffer, len(buffer), ctypes.byref(base))
            if length < 0:
                number = libc.__error()[0]
                raise OSError(number, os.strerror(number))
            if not length:
                break
            data = buffer.raw[:length]
            cursor = 0
            while cursor < length:
                if length - cursor < 21:
                    raise RuntimeError("truncated guest directory entry")
                inode, seek, record, name_length, kind = struct.unpack(
                    ">QQHHB", data[cursor:cursor + 21])
                if record < 22 + name_length or record > length - cursor:
                    raise RuntimeError("invalid guest directory entry")
                name = data[cursor + 21:cursor + 21 + name_length]
                if inode and name not in (".", ".."):
                    names.append(name)
                cursor += record
    finally:
        os.lseek(descriptor, position, os.SEEK_SET)
    return names


def resource_size(descriptor):
    size = libc.fgetxattr(descriptor, "com.apple.ResourceFork", None, 0, 0, 0)
    if size < 0:
        error = libc.__error()[0]
        return {2: -43, 13: -54, 28: -34, 30: -44, 93: -39}.get(error, -36), 0
    return 0, size


def catalog_metadata(descriptor):
    # Leopard reports wrong dates and sizes for /dev/fd references, so the
    # descriptor's own path is used once it is shown to name the same node.
    # Result 1 means Leopard can't see that node by path (for example in the
    # host's private Library folder); the caller then reads the descriptor.
    path = ctypes.create_string_buffer(1024)
    if libc.fcntl(descriptor, 50, path) < 0:
        return 1, ""
    try:
        status = os.fstat(descriptor)
    except OSError, error:
        return io_error(error), ""
    try:
        named = os.lstat(path.value)
    except OSError:
        return 1, ""
    if (named.st_dev, named.st_ino) != (status.st_dev, status.st_ino):
        return 1, ""
    reference = (byte * FSREF_SIZE)()
    error = core.FSPathMakeRef(path.value, reference, None)
    if error:
        return error, ""
    info = (byte * 144)()
    # node flags, node ID, creation/modification/backup dates, fork sizes
    error = core.FSGetCatalogInfo(reference, 0x0000c472, info, None, None, None)
    if error:
        return error, ""
    raw = ctypes.string_at(info, 144)
    flags, node = struct.unpack(">H6xI", raw[:12])
    if node != status.st_ino & 0xffffffff:
        return 1, ""
    dates = []
    for start in (16, 24, 48):
        high, low = struct.unpack(">HI", raw[start:start + 6])
        if high:
            return -4, ""
        dates.append(low)
    return 0, struct.pack(">HIII", flags, *dates) + raw[104:136]


def alias_reference(path, device, inode):
    try:
        status = os.lstat(path)
    except OSError, error:
        return io_error(error), None
    if status.st_dev != device or status.st_ino != inode:
        return -43, None
    reference = (byte * FSREF_SIZE)()
    error = core.FSPathMakeRef(path, reference, None)
    if error:
        return error, None
    info = (byte * 144)()
    error = core.FSGetCatalogInfo(reference, 0x0000c472, info, None, None, None)
    if error:
        return error, None
    if struct.unpack(">I", ctypes.string_at(info, 12)[8:12])[0] != inode & 0xffffffff:
        return -43, None
    return 0, reference


def alias_source(payload):
    if len(payload) < 2:
        return -50, None, ""
    length = struct.unpack(">H", payload[:2])[0]
    if not length:
        return 0, None, payload[2:]
    if length > 4095 or len(payload) < 18 + length:
        return -50, None, ""
    device, inode = struct.unpack(">QQ", payload[2:18])
    path = payload[18:18 + length]
    if not path.startswith("/") or "\0" in path:
        return -50, None, ""
    error, reference = alias_reference(path, device, inode)
    return error, reference, payload[18 + length:]


def alias_bytes(handle):
    size = core.GetHandleSize(handle)
    if size < 150 or size > 65535:
        raise RuntimeError("invalid Leopard alias handle size")
    data = ctypes.cast(handle, ctypes.POINTER(pointer))[0]
    if not data:
        raise RuntimeError("empty Leopard alias handle")
    return ctypes.string_at(data, size)


def read_operation():
    if os.environ.get("COCAINE_FILESYSTEM_SOCKET") != "1":
        return os.read(0, 1), -1
    data = ctypes.create_string_buffer(1)
    control = ctypes.create_string_buffer(16)
    iov = IOVec(ctypes.addressof(data), 1)
    message = Message(None, 0, ctypes.addressof(iov), 1,
                      ctypes.addressof(control), 16, 0)
    result = libc.recvmsg(0, ctypes.byref(message), 0)
    if result == 0:
        return "", -1
    if result != 1 or message.flags & 0x20:
        raise RuntimeError("cannot receive Classic filesystem operation")
    descriptor = -1
    if message.control_length:
        if message.control_length < 16:
            raise RuntimeError("truncated Classic filesystem descriptor")
        length, level, kind, descriptor = struct.unpack(">IIIi", control.raw)
        if length != 16 or level != 0xffff or kind != 1 or descriptor < 0:
            raise RuntimeError("invalid Classic filesystem descriptor")
    return data.raw, descriptor


def read_exact(size):
    parts = []
    while size:
        part = os.read(0, size)
        if not part:
            raise RuntimeError("truncated Classic filesystem request")
        parts.append(part)
        size -= len(part)
    return "".join(parts)


def dispatch(operation, payload):
    if operation in ("A", "B", "Z"):
        if len(payload) < 4:
            return -50, ""
        key = struct.unpack(">I", payload[:4])[0]
        if key not in updates:
            return -51, ""
        descriptor, expected, chunks, received = updates[key]
        if operation == "A":
            if len(payload) == 4 or received + len(payload) - 4 > expected:
                return -50, ""
            chunks.append(payload[4:])
            updates[key] = (descriptor, expected, chunks, received + len(payload) - 4)
            return 0, ""
        if len(payload) != 4:
            return -50, ""
        if operation == "Z" and received != expected:
            return -50, ""
        error = 0
        if operation == "Z":
            contents = ctypes.create_string_buffer("".join(chunks))
            if libc.fsetxattr(descriptor, "com.apple.ResourceFork", contents,
                              received, 0, 0) < 0:
                number = libc.__error()[0]
                error = {1: -54, 2: -43, 9: -54, 13: -54, 28: -34, 30: -44}.get(number, -36)
        os.close(descriptor)
        del updates[key]
        return error, ""

    if operation == "J":
        if len(payload) != 4:
            return -50, ""
        key = struct.unpack(">I", payload)[0]
        if key not in enumerations:
            return -51, ""
        names, index = enumerations[key]
        pieces = []
        size = 1
        while index < len(names):
            name = names[index]
            if size + 2 + len(name) > 65536:
                break
            pieces.append(struct.pack(">H", len(name)) + name)
            size += 2 + len(name)
            index += 1
        enumerations[key] = (names, index)
        return 0, struct.pack(">B", index == len(names)) + "".join(pieces)

    if operation == "K":
        if len(payload) != 4:
            return -50, ""
        key = struct.unpack(">I", payload)[0]
        if key not in enumerations:
            return -51, ""
        del enumerations[key]
        return 0, ""

    if operation == "P":
        if not payload or payload[0] != "/" or "\0" in payload or len(payload) > 4095:
            return -50, ""
        reference = (byte * FSREF_SIZE)()
        directory = byte()
        error = core.FSPathMakeRef(payload, reference, ctypes.byref(directory))
        if error:
            return error, ""
        return 0, ctypes.string_at(reference, FSREF_SIZE) + struct.pack(">B", directory.value)

    if operation == "O":
        if len(payload) != FSREF_SIZE + 2:
            return -50, ""
        fork, permission = struct.unpack(">BB", payload[FSREF_SIZE:])
        if fork > 1 or permission > 4:
            return -50, ""
        reference = ctypes.create_string_buffer(payload[:FSREF_SIZE])
        name = (byte * 512)()
        error = (core.FSGetResourceForkName if fork else core.FSGetDataForkName)(name)
        if error:
            return error, ""
        length = ctypes.cast(name, ctypes.POINTER(word))[0]
        if length > 255:
            raise RuntimeError("invalid Leopard fork name")
        result = short()
        error = core.FSOpenFork(reference, length, ctypes.c_void_p(ctypes.addressof(name) + 2), permission,
                                ctypes.byref(result))
        return error, struct.pack(">h", result.value) if not error else ""

    if operation == "C":
        if len(payload) != 2:
            return -50, ""
        reference = struct.unpack(">h", payload)[0]
        entry = descriptors.get(reference)
        error = 0 if entry and entry[1] else core.FSCloseFork(reference)
        if not error and entry:
            os.close(entry[0])
            del descriptors[reference]
        return error, ""

    if operation == "G":
        if len(payload) != 2:
            return -50, ""
        reference = struct.unpack(">h", payload)[0]
        entry = descriptors.get(reference)
        if entry:
            if entry[1] == 2:
                error, size = resource_size(entry[0])
                return error, struct.pack(">q", size) if not error else ""
            try:
                return 0, struct.pack(">q", os.fstat(entry[0]).st_size)
            except OSError, error:
                return io_error(error), ""
        size = offset()
        error = core.FSGetForkSize(reference, ctypes.byref(size))
        return error, struct.pack(">q", size.value) if not error else ""

    if operation == "T":
        if len(payload) != 10:
            return -50, ""
        reference, size = struct.unpack(">hq", payload)
        if size < 0:
            return -50, ""
        entry = descriptors.get(reference)
        if entry and entry[1] == 2:
            return -61, ""
        if entry and entry[1] == 1:
            try:
                os.ftruncate(entry[0], size)
                return 0, ""
            except OSError, error:
                return io_error(error), ""
        return core.FSSetForkSize(reference, 1, size), ""

    if operation in ("R", "W"):
        if len(payload) < 14:
            return -50, ""
        reference, position, size = struct.unpack(">hqI", payload[:14])
        if position < 0 or size > MAX_PAYLOAD - 14:
            return -50, ""
        if len(payload) != 14 + (size if operation == "W" else 0):
            return -50, ""
        entry = descriptors.get(reference)
        if entry and entry[1] == 2:
            if operation == "W":
                return -61, struct.pack(">I", 0)
            error, total = resource_size(entry[0])
            if error:
                return error, struct.pack(">I", 0)
            actual = min(size, max(0, total - position))
            buffer = ctypes.create_string_buffer(actual or 1)
            if actual:
                received = libc.fgetxattr(entry[0], "com.apple.ResourceFork",
                                          buffer, actual, position, 0)
                if received < 0 or received > actual:
                    return -36, struct.pack(">I", 0)
                actual = received
            return (0 if actual == size else -39), (
                struct.pack(">I", actual) + ctypes.string_at(buffer, actual))
        if entry and entry[1] == 1:
            if operation == "R":
                return -54, struct.pack(">I", 0)
            try:
                os.lseek(entry[0], position, os.SEEK_SET)
                actual = os.write(entry[0], payload[14:])
                return 0, struct.pack(">I", actual)
            except OSError, error:
                return io_error(error), struct.pack(">I", 0)
        buffer = ctypes.create_string_buffer(size or 1)
        if operation == "W" and size:
            ctypes.memmove(buffer, payload[14:], size)
        actual = count()
        function = core.FSReadFork if operation == "R" else core.FSWriteFork
        error = function(reference, 1, position, size, buffer, ctypes.byref(actual))
        if actual.value > size:
            raise RuntimeError("invalid Leopard fork transfer count")
        data = ctypes.string_at(buffer, actual.value) if operation == "R" else ""
        return error, struct.pack(">I", actual.value) + data

    return -4, ""


# CLASSIX_QUICKTIME_SERVICE

while True:
    operation, descriptor = read_operation()
    if not operation:
        break
    try:
        size = struct.unpack(">I", read_exact(4))[0]
        if size > MAX_PAYLOAD:
            raise RuntimeError("Classic filesystem request is too large")
        payload = read_exact(size)
        if operation == "x":
            if quicktime_service is None:
                try:
                    quicktime_service = QuickTimeService()
                except (OSError, AttributeError):
                    error, response = -4, ""
            if quicktime_service is not None:
                error, response = quicktime_service.request(payload, descriptor)
        elif operation == "V":
            if descriptor < 0 or len(payload) != 12:
                error, response = -50, ""
            else:
                position, requested = struct.unpack(">qI", payload)
                if position < 0 or requested > 65536:
                    error, response = -50, ""
                else:
                    try:
                        previous = os.lseek(descriptor, 0, os.SEEK_CUR)
                        try:
                            os.lseek(descriptor, position, os.SEEK_SET)
                            response = os.read(descriptor, requested)
                        finally:
                            os.lseek(descriptor, previous, os.SEEK_SET)
                        error = 0 if len(response) == requested else -39
                    except OSError, exception:
                        error, response = io_error(exception), ""
        elif operation == "U":
            if descriptor < 0 or len(payload) != 4:
                error, response = -50, ""
            else:
                expected = struct.unpack(">I", payload)[0]
                while next_update in updates:
                    next_update = next_update % 0xffffffff + 1
                key = next_update
                next_update = next_update % 0xffffffff + 1
                updates[key] = (descriptor, expected, [], 0)
                descriptor = -1
                error, response = 0, struct.pack(">I", key)
        elif operation == "E":
            if descriptor < 0 or payload:
                error, response = -50, ""
            else:
                try:
                    names = directory_names(descriptor)
                    while next_enumeration in enumerations:
                        next_enumeration = next_enumeration % 0xffffffff + 1
                    key = next_enumeration
                    next_enumeration = next_enumeration % 0xffffffff + 1
                    enumerations[key] = (names, 0)
                    error, response = 0, struct.pack(">I", key)
                except OSError, exception:
                    error, response = io_error(exception), ""
        elif operation == "I":
            if descriptor < 0 or payload:
                error, response = -50, ""
            else:
                finder = ctypes.create_string_buffer(32)
                length = libc.fgetxattr(descriptor, "com.apple.FinderInfo",
                                        finder, 32, 0, 0)
                if length < 0:
                    number = libc.__error()[0]
                    error = {2: -43, 13: -54, 93: -39}.get(number, -36)
                    response = ""
                elif length != 32:
                    error, response = -36, ""
                else:
                    error, response = 0, finder.raw
        elif operation == "H":
            error, response = 0, ""
            if descriptor < 0 or len(payload) != 16:
                error = -50
            else:
                finder = ctypes.create_string_buffer(32)
                length = libc.fgetxattr(descriptor, "com.apple.FinderInfo",
                                        finder, 32, 0, 0)
                if length < 0 and libc.__error()[0] != 93:
                    error = io_error(OSError(libc.__error()[0], "fgetxattr"))
                elif length >= 0 and length != 32:
                    error = -36
                else:
                    ctypes.memmove(finder, payload, 16)
                    if libc.fsetxattr(descriptor, "com.apple.FinderInfo",
                                      finder, 32, 0, 0) < 0:
                        number = libc.__error()[0]
                        error = {1: -54, 2: -43, 9: -54, 13: -54,
                                 28: -34, 30: -44}.get(number, -36)
        elif operation in ("N", "L"):
            error, source, remaining = alias_source(payload)
            if not error and (descriptor < 0 or remaining):
                error = -50
            response = ""
            if not error:
                path = ctypes.create_string_buffer(1024)
                try:
                    status = os.fstat(descriptor)
                    if libc.fcntl(descriptor, 50, path) < 0:
                        raise OSError(libc.__error()[0], "F_GETPATH")
                    error, target = alias_reference(path.value, status.st_dev, status.st_ino)
                except OSError, exception:
                    error = io_error(exception)
                if not error:
                    handle = pointer()
                    error = (core.FSNewAliasMinimal(target, ctypes.byref(handle)) if operation == "L"
                             else core.FSNewAlias(source, target, ctypes.byref(handle)))
                    if not error:
                        try:
                            response = alias_bytes(handle)
                        finally:
                            core.DisposeHandle(handle)
        elif operation == "Q":
            error, response = 0, ""
            if descriptor < 0 or len(payload) != 1 or ord(payload[0]) > 1:
                error = -50
            else:
                path = ctypes.create_string_buffer(1024)
                try:
                    status = os.fstat(descriptor)
                    if libc.fcntl(descriptor, 50, path) < 0:
                        raise OSError(libc.__error()[0], "F_GETPATH")
                    error, target = alias_reference(path.value, status.st_dev, status.st_ino)
                except OSError, exception:
                    error = io_error(exception)
                if not error:
                    folder, aliased = byte(), byte()
                    error = core.FSResolveAliasFile(target, ord(payload[0]),
                                                    ctypes.byref(folder), ctypes.byref(aliased))
                    if not error:
                        resolved = ctypes.create_string_buffer(4096)
                        error = core.FSRefMakePath(target, resolved, len(resolved))
                        if not error:
                            try:
                                status = os.lstat(resolved.value)
                                response = (struct.pack(">BBHQQ", folder.value, aliased.value,
                                                        len(resolved.value), status.st_dev,
                                                        status.st_ino) + resolved.value)
                            except OSError, exception:
                                error = io_error(exception)
        elif operation == "Y":
            error, source, alias = alias_source(payload)
            response = ""
            if not error and (descriptor >= 0 or len(alias) < 150 or
                              len(alias) > 65535 or
                              struct.unpack(">H", alias[4:6])[0] != len(alias)):
                error = -50
            if not error:
                handle = core.NewHandle(len(alias))
                if not handle:
                    error = -108
                else:
                    try:
                        data = ctypes.cast(handle, ctypes.POINTER(pointer))[0]
                        ctypes.memmove(data, alias, len(alias))
                        target = (byte * FSREF_SIZE)()
                        changed = byte()
                        error = core.FSResolveAlias(source, handle, target, ctypes.byref(changed))
                        if not error:
                            path = ctypes.create_string_buffer(4096)
                            error = core.FSRefMakePath(target, path, len(path))
                            if not error:
                                try:
                                    status = os.lstat(path.value)
                                    updated = alias_bytes(handle)
                                    response = (struct.pack(">BHQQ", changed.value, len(path.value),
                                                            status.st_dev, status.st_ino) +
                                                path.value + updated)
                                except OSError, exception:
                                    error = io_error(exception)
                    finally:
                        core.DisposeHandle(handle)
        elif operation == "M":
            if descriptor < 0 or payload:
                error, response = -50, ""
            else:
                error, response = catalog_metadata(descriptor)
        elif operation == "D":
            if descriptor < 0 or len(payload) != 2:
                error, response = -50, ""
            elif payload == "\0\2" or payload == "\1\1":
                if payload[0] == "\1":
                    error, _ = resource_size(descriptor)
                else:
                    error = 0
                if error:
                    response = ""
                else:
                    mode = 2 if payload[0] == "\1" else 1
                    for reference in xrange(-32768, 0):
                        if reference not in descriptors:
                            descriptors[reference] = (descriptor, mode)
                            descriptor = -1
                            error, response = 0, struct.pack(">h", reference)
                            break
                    else:
                        error, response = -42, ""
            elif payload[0] == "\0" and ord(payload[1]) <= 4:
                error, response = dispatch("P", "/dev/fd/%d" % descriptor)
                if not error:
                    error, response = dispatch("O", response[:FSREF_SIZE] + payload)
                if not error:
                    reference = struct.unpack(">h", response)[0]
                    if reference in descriptors:
                        raise RuntimeError("duplicate Classic filesystem reference")
                    descriptors[reference] = (descriptor, 0)
                    descriptor = -1
            else:
                error, response = -50, ""
        elif descriptor >= 0:
            raise RuntimeError("unexpected Classic filesystem descriptor")
        else:
            error, response = dispatch(operation, payload)
    finally:
        if descriptor >= 0:
            os.close(descriptor)
    sys.stdout.write(struct.pack(">hI", error, len(response)) + response)
    sys.stdout.flush()
