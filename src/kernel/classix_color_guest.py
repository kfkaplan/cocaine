import struct
import sys
from Carbon import Qd, Res


def read_exact(size):
    parts = []
    while size:
        part = sys.stdin.read(size)
        if not part:
            raise RuntimeError("truncated Color Manager request")
        parts.append(part)
        size -= len(part)
    return "".join(parts)


operation = read_exact(1)
if operation == "I":
    length, resolution = struct.unpack(">Ih", read_exact(6))
    table = Res.Handle(read_exact(length))
    inverse = Res.Handle("\0" * 8)
    Qd.MakeITable(table, inverse, resolution)
    error = Qd.QDError()
    if error:
        raise RuntimeError("Leopard MakeITable failed: %d" % error)
    data = inverse.data
    actual_resolution = struct.unpack(">h", data[4:6])[0]
    if actual_resolution < 3 or actual_resolution > 5:
        raise RuntimeError("invalid Leopard inverse-table resolution")
    used = 6 + (1 << (3 * actual_resolution))
    if len(data) != used + 518:
        raise RuntimeError("invalid Leopard inverse-table size")
    sys.stdout.write(data[:used] + "\0" * 518)
elif operation == "G":
    identifier = struct.unpack(">h", read_exact(2))[0]
    try:
        data = Qd.GetCTable(identifier).data
    except Qd.Error:
        error = Qd.QDError()
        if not error:
            raise
        sys.stdout.write(struct.pack(">h", error))
    else:
        sys.stdout.write(struct.pack(">h", 0) + data)
elif operation == "P":
    import ctypes

    panels = ctypes.CDLL(
        "/System/Library/Frameworks/Carbon.framework/Frameworks/"
        "CommonPanels.framework/CommonPanels")
    color = ctypes.c_ushort * 3
    names = ("CMY2RGB", "HSL2RGB", "HSV2RGB",
             "RGB2CMY", "RGB2HSL", "RGB2HSV")
    functions = [getattr(panels, name) for name in names]
    panels.Fix2SmallFract.argtypes = [ctypes.c_int32]
    panels.Fix2SmallFract.restype = ctypes.c_ushort
    panels.SmallFract2Fix.argtypes = [ctypes.c_ushort]
    panels.SmallFract2Fix.restype = ctypes.c_int32
    fixed_math = None
    wide_math = None
    date_math = None
    string_compare = None
    munger = None
    while True:
        code = sys.stdin.read(1)
        if not code:
            break
        index = ord(code)
        if index < len(functions):
            source = color(*struct.unpack(">HHH", read_exact(6)))
            result = color()
            functions[index](source, result)
            sys.stdout.write(struct.pack(">HHH", *result))
        elif index == 6:
            value = struct.unpack(">i", read_exact(4))[0]
            sys.stdout.write(struct.pack(">I", panels.Fix2SmallFract(value)))
        elif index == 7:
            value = struct.unpack(">I", read_exact(4))[0]
            sys.stdout.write(struct.pack(">i", panels.SmallFract2Fix(value)))
        elif index in (11, 18, 21, 22, 24, 25):
            if fixed_math is None:
                fixed_math = ctypes.CDLL(
                    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
                    "CarbonCore.framework/CarbonCore")
                for name in ("FixATan2", "FracCos", "FracSin", "FracSqrt",
                             "X2Fix", "X2Frac"):
                    function = getattr(fixed_math, name)
                    function.restype = ctypes.c_int32
                    if name == "FixATan2":
                        function.argtypes = [ctypes.c_int32, ctypes.c_int32]
                    elif name.startswith("X2"):
                        function.argtypes = [ctypes.c_double]
                    else:
                        function.argtypes = [ctypes.c_int32]
            names = {11: "FixATan2", 18: "FracCos", 21: "FracSin",
                     22: "FracSqrt", 24: "X2Fix", 25: "X2Frac"}
            function = getattr(fixed_math, names[index])
            if index in (24, 25):
                result = function(struct.unpack(">d", read_exact(8))[0])
            else:
                first, second = struct.unpack(">ii", read_exact(8))
                result = function(first, second) if index == 11 else function(first)
            sys.stdout.write(struct.pack(">i", result))
        elif 26 <= index <= 35:
            if wide_math is None:
                wide_math = ctypes.CDLL(
                    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
                    "CarbonCore.framework/CarbonCore")
                class Wide(ctypes.Structure):
                    _fields_ = [("high", ctypes.c_int32), ("low", ctypes.c_uint32)]
                pointer = ctypes.POINTER(Wide)
                integer = ctypes.c_int32
                remainder_pointer = ctypes.POINTER(integer)
                signatures = {
                    "WideAdd": ([pointer, pointer], pointer),
                    "WideBitShift": ([pointer, integer], pointer),
                    "WideCompare": ([pointer, pointer], ctypes.c_int16),
                    "WideDivide": ([pointer, integer, remainder_pointer], integer),
                    "WideMultiply": ([integer, integer, pointer], pointer),
                    "WideNegate": ([pointer], pointer),
                    "WideShift": ([pointer, integer], pointer),
                    "WideSquareRoot": ([pointer], ctypes.c_uint32),
                    "WideSubtract": ([pointer, pointer], pointer),
                    "WideWideDivide": ([pointer, integer, remainder_pointer], pointer),
                }
                for name, signature in signatures.items():
                    function = getattr(wide_math, name)
                    function.argtypes, function.restype = signature
            names = ("WideAdd", "WideBitShift", "WideCompare", "WideDivide",
                     "WideMultiply", "WideNegate", "WideShift", "WideSquareRoot",
                     "WideSubtract", "WideWideDivide")
            name = names[index - 26]
            ah, al, bh, bl, scalar, flags = struct.unpack(">IIIIII", read_exact(24))
            first = Wide(ctypes.c_int32(ah).value, al)
            second = Wide(ctypes.c_int32(bh).value, bl)
            value = ctypes.c_int32(scalar).value
            function = getattr(wide_math, name)
            result = 0
            remainder = ctypes.c_int32()
            if name in ("WideAdd", "WideSubtract", "WideCompare"):
                returned = function(ctypes.byref(first), ctypes.byref(second))
                if name == "WideCompare":
                    result = returned
            elif name == "WideMultiply":
                function(value, ctypes.c_int32(flags).value, ctypes.byref(first))
            elif name in ("WideDivide", "WideWideDivide"):
                rem = ctypes.byref(remainder) if flags == 1 else None
                if flags == 2:
                    rem = ctypes.cast(ctypes.c_void_p(0xffffffff), remainder_pointer)
                returned = function(ctypes.byref(first), value, rem)
                if name == "WideDivide":
                    result = returned
            elif name in ("WideShift", "WideBitShift"):
                function(ctypes.byref(first), value)
            else:
                returned = function(ctypes.byref(first))
                if name == "WideSquareRoot":
                    result = returned
            sys.stdout.write(struct.pack(">IIII", first.high & 0xffffffff, first.low,
                                         result & 0xffffffff, remainder.value & 0xffffffff))
        elif index == 36:
            if date_math is None:
                date_math = ctypes.CDLL(
                    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
                    "CarbonCore.framework/CarbonCore")
            class DateTime(ctypes.Structure):
                _fields_ = [(name, ctypes.c_int16) for name in
                            ("year", "month", "day", "hour", "minute", "second", "weekday")]
            date = DateTime()
            raw = read_exact(14)
            ctypes.memmove(ctypes.byref(date), raw, 14)
            seconds = ctypes.c_uint32()
            date_math.DateToSeconds(ctypes.byref(date), ctypes.byref(seconds))
            sys.stdout.write(struct.pack(">I", seconds.value))
        elif index in (37, 38, 39):
            if date_math is None:
                date_math = ctypes.CDLL(
                    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
                    "CarbonCore.framework/CarbonCore")
            long_date = (ctypes.c_ubyte * 28)()
            seconds = ctypes.c_int64()
            if index == 37:
                ctypes.memmove(long_date, read_exact(28), 28)
                date_math.LongDateToSeconds(long_date, ctypes.byref(seconds))
                sys.stdout.write(ctypes.string_at(ctypes.byref(seconds), 8))
            elif index == 38:
                ctypes.memmove(ctypes.byref(seconds), read_exact(8), 8)
                ctypes.memmove(long_date, read_exact(28), 28)
                date_math.LongSecondsToDate(ctypes.byref(seconds), long_date)
                sys.stdout.write(ctypes.string_at(long_date, 28))
            else:
                ctypes.memmove(long_date, read_exact(28), 28)
                flags, present = struct.unpack(">iB", read_exact(5))
                ctypes.memmove(ctypes.byref(seconds), read_exact(8), 8)
                date_math.ValidDate.restype = ctypes.c_int16
                result = date_math.ValidDate(long_date, flags,
                                             ctypes.byref(seconds) if present else None)
                sys.stdout.write(struct.pack(">h", result) +
                                 ctypes.string_at(ctypes.byref(seconds), 8))
        elif index == 40:
            if string_compare is None:
                core = ctypes.CDLL(
                    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
                    "CarbonCore.framework/CarbonCore")
                string_compare = core.EqualString
                string_compare.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
                                           ctypes.c_ubyte, ctypes.c_ubyte]
                string_compare.restype = ctypes.c_ubyte
            case_sensitive, diac_sensitive = struct.unpack(">BB", read_exact(2))
            first = read_exact(1)
            first += read_exact(ord(first))
            second = read_exact(1)
            second += read_exact(ord(second))
            result = string_compare(first, second, case_sensitive, diac_sensitive)
            sys.stdout.write(struct.pack(">B", bool(result)))
        elif index == 41:
            if munger is None:
                munger = ctypes.CDLL(
                    "/System/Library/Frameworks/CoreServices.framework/Frameworks/"
                    "CarbonCore.framework/CarbonCore")
                munger.NewHandle.argtypes = [ctypes.c_int32]
                munger.NewHandle.restype = ctypes.POINTER(ctypes.c_void_p)
                munger.GetHandleSize.argtypes = [ctypes.c_void_p]
                munger.GetHandleSize.restype = ctypes.c_int32
                munger.DisposeHandle.argtypes = [ctypes.c_void_p]
                munger.Munger.argtypes = [ctypes.c_void_p, ctypes.c_int32,
                                          ctypes.c_void_p, ctypes.c_int32,
                                          ctypes.c_void_p, ctypes.c_int32]
                munger.Munger.restype = ctypes.c_int32
                munger.MemError.restype = ctypes.c_int16
            size, offset, search_size, replace_size, flags = struct.unpack(
                ">IiiiB", read_exact(17))
            data = read_exact(size)
            search = read_exact(search_size) if flags & 1 else ""
            replacement = read_exact(replace_size) if flags & 2 else ""
            handle = munger.NewHandle(size)
            if not handle:
                raise RuntimeError("Leopard NewHandle failed for Munger")
            try:
                if size:
                    ctypes.memmove(handle[0], data, size)
                search_buffer = ctypes.create_string_buffer(search) if flags & 1 else None
                replace_buffer = ctypes.create_string_buffer(replacement) if flags & 2 else None
                result = munger.Munger(handle, offset, search_buffer, search_size,
                                       replace_buffer, replace_size)
                error = munger.MemError()
                actual = munger.GetHandleSize(handle)
                capacity = size + (replace_size if flags & 2 else 0)
                if actual < 0 or actual > capacity:
                    raise RuntimeError("invalid Leopard Munger result size")
                data = ctypes.string_at(handle[0], actual) if actual else ""
                sys.stdout.write(struct.pack(">iIh", result, actual, error) +
                                 data + "\0" * (capacity - actual))
            finally:
                munger.DisposeHandle(handle)
        else:
            raise RuntimeError("unknown Classic math/ColorPicker operation")
        sys.stdout.flush()
else:
    raise RuntimeError("unknown Color Manager request")
sys.stdout.flush()
