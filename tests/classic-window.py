import os
import struct
import subprocess
import sys
import tempfile

from classic_test_support import fork


exe = sys.argv[1]
sysroot = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "sysroots", "10.5"))
python = os.path.join(sysroot, "System/Library/Frameworks/Python.framework/Versions/2.5",
                      "Resources/Python.app/Contents/MacOS/Python")
if not os.path.isfile(python):
    print("Classic window test requires a Leopard system root")
    sys.exit(77)

window_call = [0x598f, 0x2ebc, 0x1234, 0x5678, 0x3f3c, 129,
               0x42a7, 0x2f3c, 0xffff, 0xffff, 0xaa46]
setup = [0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, *window_call, 0x285f, 0x2f0c, 0xa873]
wind = struct.pack(">hhhhHBBBBiB", 0, 0, 384, 512, 4, 1, 0, 0, 0, 0, 0)
popup = struct.pack(">hhhhHBBBBiB", 30, 40, 80, 100, 4, 1, 0, 0, 0, 0, 0)
hidden = struct.pack(">hhhhHBBBBiB", 30, 40, 80, 100, 4, 0, 0, 0, 0, 0, 0)
picture = (struct.pack(">Hhhhh", 38, 0, 0, 10, 10) + bytes.fromhex("110101") +
           struct.pack(">Hhhhh", 10, 0, 0, 10, 10) + bytes.fromhex("0e0000002131") +
           struct.pack(">hhhh", 0, 0, 10, 10) + b"\xff")
env = os.environ.copy()
env.update(COCAINE_CLASSIC_68K="1", COCAINE_CLASSIC_QD_BRIDGE="1", COCAINE_NO_VIEWER="1",
           COCAINE_DISPLAY="640x480")
env.pop("COCAINE_CLASSIC_PRESENT", None)

with tempfile.TemporaryDirectory(prefix=".classic-window-", dir=os.getcwd()) as directory:
    program = os.path.join(directory, "guest")
    open(program, "wb").close()

    def run(words, jit="1", **overrides):
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(words), *words),
                                     windows=[(129, wind, 0), (130, popup, 0), (131, hidden, 0)],
                                     pictures=[(130, picture, 0)]))
        return subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1500", program],
                              env={**env, "COCAINE_JIT": jit, **overrides}, capture_output=True,
                              text=True, timeout=90)

    if sys.argv[2:] == ["--integrated-presentation"]:
        for integrated in ("0", "1"):
            result = run([*setup, 0xa9f4], COCAINE_CLASSIC_INTEGRATED=integrated,
                         COCAINE_CLASSIC_PRESENT="1")
            assert result.returncode == 0, result.stderr
            desktop_presented = "Classic display presentation and input" in result.stderr
            assert desktop_presented == (integrated == "0"), result.stderr
        sys.exit(0)

    words = setup[:]
    failures = []

    def emit(*values):
        words.extend(values)

    def equal():
        failures.append(len(words))
        emit(0x6600, 0)

    def point(offset, x, y, expected):
        emit(0x558f, 0x2f3c, y, x, 0x2f2c, offset, 0xa8e8,
             0x101f, 0x0c00, expected)
        equal()

    emit(0x207c, 0x0010, 0x1580, 0x7001, 0xa090, 0x4a80)
    equal()
    emit(0x0c79, 0x0900, 0x0010, 0x1584)
    equal()
    emit(0x0c39, 1, 0x0010, 0x1589)
    equal()

    # WindowRecord exposes independent global structure and content regions.
    emit(0x0c6c, 8, 108)
    equal()
    emit(0x0c2c, 1, 111)
    equal()
    point(114, 15, 15, 1)
    point(118, 15, 15, 1)
    point(28, -1 & 0xffff, -1 & 0xffff, 1)
    # Nested fixed-point calls calculate a port origin without leaking stack slots.
    emit(0x2f3c, 0x1234, 0x5678, 0x598f, 0x598f, 0x598f,
         0x2f3c, 0, 96, 0xa83f, 0x201f,
         0x2f00, 0x2f3c, 0, 0x8000, 0xa868, 0x201f,
         0x2f00, 0xa840, 0x201f, 0x4440, 0x3f00, 0x3f3c, 0, 0xa878,
         0x201f, 0x0c80, 0x1234, 0x5678)
    equal()
    point(24, 10, 30, 1)
    emit(0x23fc, 0xffff, 0, 0x0010, 0x1540, 0x33fc, 0, 0x0010, 0x1544,
         0x3f3c, 10, 0x3f3c, 30, 0x4879, 0x0010, 0x1540, 0xaa16,
         0x3f3c, 10, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
         0x0c79, 0xffff, 0x0010, 0x1550)
    equal()
    emit(0x3f3c, 0, 0x3f3c, 0, 0xa878)
    # Matching color-table seeds preserve indexes despite different RGB entries.
    emit(0x206c, 2, 0x2050, 0x2450,
         0x227c, 0x0010, 0x1000, 0x7032, 0xa02e,
         0x2079, 0x0010, 0x102a, 0x2050,
         0x227c, 0x0010, 0x2000, 0x203c, 0, 2056, 0xa02e,
         0x23fc, 0x0010, 0x2000, 0x0010, 0x1100,
         0x23fc, 0x0010, 0x1100, 0x0010, 0x102a,
         0x23fc, 0x0010, 0x3000, 0x0010, 0x1000,
         0x33fc, 0x8002, 0x0010, 0x1004,
         0x23fc, 0, 0, 0x0010, 0x1006,
         0x23fc, 1, 2, 0x0010, 0x100a,
         0x33fc, 0x2a2b, 0x0010, 0x3000,
         0x23fc, 0, 0, 0x0010, 0x2000 + 10 + 42 * 8,
         0x33fc, 0, 0x0010, 0x2000 + 14 + 42 * 8,
         0x23fc, 0, 0, 0x0010, 0x1200,
         0x23fc, 1, 2, 0x0010, 0x1204,
         0x23fc, 30, 10, 0x0010, 0x1210,
         0x23fc, 31, 12, 0x0010, 0x1214)
    for expected in (42, 255):
        if expected == 255:
            emit(0x52b9, 0x0010, 0x2000)
        emit(0x4879, 0x0010, 0x1000, 0x486c, 2,
             0x4879, 0x0010, 0x1200, 0x4879, 0x0010, 0x1210,
             0x3f3c, 0, 0x42a7, 0xa8ec,
             0x0c2a, expected, 30 * 640 + 10)
        equal()
    emit(0x598f, 0xa8d8, 0x265f,
         0x23fc, 20, 0, 0x0010, 0x1220,
         0x23fc, 60, 40, 0x0010, 0x1224,
         0x23fc, 25, 5, 0x0010, 0x1230,
         0x23fc, 55, 35, 0x0010, 0x1234,
         0xa8da, 0x4879, 0x0010, 0x1220, 0xa8a1,
         0x4879, 0x0010, 0x1230, 0xa8a1, 0x2f0b, 0xa8db)
    for x, expected in ((2, 1), (10, 0)):
        emit(0x558f, 0x2f3c, 30, x, 0x2f0b, 0xa8e8,
             0x101f, 0x0c00, expected)
        equal()
    emit(0x157c, 42, 30 * 640 + 10, 0x2f0b, 0xa8d3,
         0x0c2a, 42, 30 * 640 + 10)
    equal()
    emit(0x0c2a, 255, 30 * 640 + 2)
    equal()
    emit(0xa8da, 0x4879, 0x0010, 0x1220, 0xa8a1,
         0x4879, 0x0010, 0x1220, 0xa8a1, 0x2f0b, 0xa8db,
         0x558f, 0x2f0b, 0xa8e2, 0x101f, 0x0c00, 1)
    equal()
    emit(0x2f2c, 114, 0x2f2c, 118, 0x2f0b, 0xa8e6,
         0x558f, 0x2f0b, 0xa8e2, 0x101f, 0x0c00, 1)
    equal()
    emit(0x2f2c, 114, 0xa8dd)
    point(118, 15, 15, 1)
    emit(0x2f2c, 118, 0x2f2c, 114, 0xa8dc, 0x2f0b, 0xa8d9)
    emit(0x2f0c, 0xa922, 0x2f0c, 0xa923,
         0x598f, 0xa8d8, 0x265f, 0x598f, 0xa8d8, 0x245f,
         0x2f0b, 0x3f3c, 10, 0x3f3c, 10, 0x3f3c, 20, 0x3f3c, 20, 0xa8de,
         0x2f0a, 0x3f3c, 30, 0x3f3c, 40, 0x3f3c, 40, 0x3f3c, 50, 0xa8de,
         0x2f0b, 0x2f0a, 0x2f38, 0x09ee, 0xa8e5,
         0x3f3c, 5, 0x3f3c, 7, 0xa878,
         0x2f2c, 24, 0xa8dd,
         0x42a7, 0x42a7, 0xa90a)
    point(114, 15, 15, 1)
    point(118, 15, 15, 1)
    point(24, 20, 22, 0)
    # An empty damage region still recalculates the starting window.
    emit(0x2f0a, 0xa8dd, 0x303c, 0xa90a, 0xa746, 0x2048,
         0x2f0c, 0x2f0a, 0x4e90)
    point(24, 20, 22, 1)
    point(24, 40, 52, 1)
    point(24, 30, 37, 0)
    point(122, 15, 35, 0)
    emit(0x2f2c, 118, 0x3f3c, 10, 0x3f3c, 10, 0x3f3c, 20, 0x3f3c, 20, 0xa8de,
         0x2f0c, 0x2f0a, 0xa90a)
    point(24, 20, 22, 1)
    point(24, 40, 52, 0)
    point(114, 35, 45, 1)
    emit(0x2f2c, 114, 0x2f2c, 118, 0xa8dc)
    # Hidden windows are not recalculated.
    emit(0x2f0c, 0xa916,
         0x2f2c, 24, 0x3f3c, 0, 0x3f3c, 0, 0x3f3c, 10, 0x3f3c, 10, 0xa8de,
         0x2f0c, 0x2f0a, 0xa90a)
    emit(0x0c2c, 0, 111)
    equal()
    point(24, 5, 5, 1)
    # PaintBehind must leave the visible window alone when starting at nil,
    # then repaint and invalidate the damaged portion when starting there.
    emit(0x2f38, 0x09ee, 0x3f3c, 0, 0x3f3c, 20, 0x3f3c, 640, 0x3f3c, 480, 0xa8de,
         0x2f0c, 0xa915, 0x2f0c, 0xa922, 0x2f0c, 0xa923,
         0x3f3c, 0, 0x3f3c, 0, 0xa878,
         0x2f0b, 0x3f3c, 500, 0x3f3c, 30, 0x3f3c, 516, 0x3f3c, 32, 0xa8de,
         0x23fc, 0xffff, 0, 0x0010, 0x1540, 0x33fc, 0, 0x0010, 0x1544)
    for x in (499, 500):
        emit(0x3f3c, x, 0x3f3c, 30, 0x4879, 0x0010, 0x1540, 0xaa16)
    emit(0x42a7, 0x2f0b, 0xa90d,
         0x3f3c, 500, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
         0x0c79, 0, 0x0010, 0x1552)
    equal()
    point(122, 500, 30, 0)
    emit(0x303c, 0xa90d, 0xa746, 0x2048, 0x2f0c, 0x2f0b, 0x4e90,
         0x3f3c, 500, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
         0x0c79, 0xffff, 0x0010, 0x1552)
    equal()
    emit(0x3f3c, 499, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
         0x0c79, 0, 0x0010, 0x1552)
    equal()
    point(122, 500, 30, 1)
    point(122, 499, 30, 0)
    # Geometry changes update both regions in global, not port coordinates.
    emit(0x3f3c, 0, 0x3f3c, 0, 0xa878)
    emit(0x2f0c, 0x3f3c, 20, 0x3f3c, 30, 0x3f3c, 0, 0xa91b)
    emit(0x4aac, 16)
    equal()
    emit(0x23fc, 0, 0, 0x0010, 0x1560,
         0x4879, 0x0010, 0x1560, 0xa870,
         0x0cb9, 30, 20, 0x0010, 0x1560)
    equal()
    for offset in (114, 118):
        point(offset, 30, 40, 1)
        point(offset, 5, 5, 0)
    emit(0x2f0c, 0x3f3c, 80, 0x3f3c, 60, 0x3f3c, 0x0100, 0xa91d)
    for offset in (114, 118):
        point(offset, 99, 89, 1)
        point(offset, 100, 89, 0)
    emit(0x2f0c, 0x3f3c, 0x00ff, 0xa908)
    emit(0x0c2c, 0, 110)
    equal()
    emit(0x2f0c, 0x3f3c, 0x0100, 0xa908)
    emit(0x0c2c, 1, 110)
    equal()
    point(28, -1 & 0xffff, -1 & 0xffff, 1)
    emit(0x3f3c, -10 & 0xffff, 0x3f3c, -10 & 0xffff, 0xa878,
         0x23fc, -10 & 0xffff, -10 & 0xffff, 0x0010, 0x1560,
         0x23fc, 50, 70, 0x0010, 0x1564,
         0x4879, 0x0010, 0x1560, 0xa8a1)
    for x, y in ((20, 30), (99, 30), (20, 89), (99, 89)):
        emit(0x206c, 2, 0x2050, 0x2050,
             0xd1fc, 0, y * 640 + x, 0x0c10, 255)
        equal()
    emit(0x2f0c, 0xa922, 0x2f0c, 0xa923,
         0x2f0c, 0x3f3c, 90, 0x3f3c, 70, 0x3f3c, 0x0100, 0xa91d)
    point(122, 105, 40, 1)
    emit(0x2f0c, 0x3f3c, 100, 0x3f3c, 80, 0x3f3c, 0x00ff, 0xa91d)
    point(122, 115, 40, 0)
    emit(0x2f0a, 0xa8d9, 0x2f0b, 0xa8d9, 0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit)
        assert result.returncode == 0, result.stderr

    words = setup[:]
    failures = []
    emit(0x2b4f, 0xfff0, 0x206c, 2, 0x2050, 0x2450,
         0x598f, 0x3f3c, 130, 0xa9bc, 0x265f,
         0x2f0c, 0x2f0b, 0xa92e, 0x598f, 0x2f0c, 0xa92f, 0x201f, 0xb08b)
    equal()
    emit(0x598f, 0xa8d8, 0x2c5f, 0x2f0e, 0xa87a,
         0x23fc, 30, 50, 0x0010, 0x1220,
         0x23fc, 50, 70, 0x0010, 0x1224,
         0x23fc, 30, 50, 0x0010, 0x1230,
         0x23fc, 40, 60, 0x0010, 0x1234,
         0x157c, 0, 35 * 640 + 55, 0x157c, 0, 45 * 640 + 65,
         0x4879, 0x0010, 0x1230, 0xa87b,
         0x2f0b, 0x4879, 0x0010, 0x1220, 0xa8f6,
         0x0c2a, 255, 35 * 640 + 55)
    equal()
    emit(0x0c2a, 0, 45 * 640 + 65)
    equal()
    emit(0x2f0e, 0xa879, 0x2f0e, 0xa8d9,
         0x23fc, 0x0454, 0x6573, 0x0010, 0x1250,
         0x13fc, 0x74, 0x0010, 0x1254,
         0x23fc, 0x7e7e, 0x7e7e, 0x0010, 0x1270,
         0x4879, 0x0010, 0x1250, 0x4879, 0x0010, 0x1270, 0xa900,
         0x0cb9, 0, 0x7e7e, 0x0010, 0x1270)
    equal()
    emit(0x558f, 0x3f3c, 0, 0x3f3c, 12, 0xa902, 0x301f,
         0x0240, 0xfeff, 0x4a40)
    equal()
    emit(0x3f3c, 0, 0xa887, 0x3f3c, 12, 0xa88a,
         0x3f3c, 1, 0xa888, 0x3f3c, 1, 0xa889,
         0x4879, 0x0010, 0x1260, 0xa88b,
         0x4a79, 0x0010, 0x1260)
    failures.append(len(words))
    emit(0x6700, 0)
    emit(0x558f, 0x4879, 0x0010, 0x1250, 0xa88c, 0x321f, 0x4a41)
    failures.append(len(words))
    emit(0x6700, 0)
    emit(0x3f3c, 50, 0x3f3c, 80, 0xa893,
         0x4879, 0x0010, 0x1250, 0xa884, 0x0641, 50, 0xb26c, 50)
    equal()
    emit(0x0c6c, 80, 48)
    equal()
    # The overlay owns its regions and picture without replacing the main window.
    emit(0x2f2c, 122, 0xa929,
         0x598f, 0x3f3c, 130, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x2c5f,
         0x2f0e, 0x2f0b, 0xa92e, 0x598f, 0x2f0e, 0xa92f, 0x201f, 0xb08b)
    equal()
    emit(0x558f, 0x2f3c, 40, 50, 0x2f2c, 24, 0xa8e8, 0x101f, 0x0c00, 0)
    equal()
    emit(0x2f0e, 0xa922, 0x2f0e, 0xa923, 0x2f0e, 0xa916)
    point(24, 50, 40, 1)
    emit(0x2f0e, 0xa915, 0x2f0e, 0xa914)
    point(24, 50, 40, 1)
    point(122, 50, 40, 1)
    emit(0x598f, 0xa924, 0x201f, 0xb08c)
    equal()
    emit(0xbfed, 0xfff0)
    equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit)
        assert result.returncode == 0, result.stderr

    words = setup[:]
    failures = []
    emit(0x206c, 2, 0x2050, 0x2450,
         0x23fc, 30, 20, 0x0010, 0x1560,
         0x23fc, 31, 22, 0x0010, 0x1564,
         0x4879, 0x0010, 0x1560, 0xa8a2,
         0x0c2a, 255, 30 * 640 + 21)
    equal()
    emit(0x157c, 42, 30 * 640 + 600, 0x157c, 42, 10 * 640 + 20,
         0x2f0c, 0xa916)
    for offset, expected in ((30 * 640 + 20, 255), (30 * 640 + 21, 0),
                             (30 * 640 + 600, 42), (10 * 640 + 20, 42)):
        emit(0x0c2a, expected, offset)
        equal()
    emit(0x2f0c, 0xa915, 0x4879, 0x0010, 0x1560, 0xa8a2,
         0x0c2a, 255, 30 * 640 + 21)
    equal()
    emit(0x2f0c, 0xa914, 0x0c2a, 0, 30 * 640 + 21)
    equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit)
        assert result.returncode == 0, result.stderr

    words = setup[:]
    failures = []
    emit(0x0c78, 1600, 0x0838)
    equal()
    emit(0x0c78, 2560, 0x083a)
    equal()
    emit(0x0c78, 320, 0x0106)
    equal()
    emit(0x206c, 2, 0x2050, 0x0c68, 1600, 10)
    equal()
    emit(0x0c68, 2560, 12)
    equal()
    emit(0x0c68, 0x8a00, 4)
    equal()
    emit(0x2078, 0x0266, 0x0c10, 0x80)
    equal()
    emit(0x2f0c, 0x3f3c, 2560, 0x3f3c, 1600, 0x3f3c, 0x0100, 0xa91d,
         0x23fc, 0xffff, 0, 0x0010, 0x1540, 0x33fc, 0, 0x0010, 0x1544,
         0x3f3c, 2559, 0x3f3c, 1599, 0x4879, 0x0010, 0x1540, 0xaa16,
         0x3f3c, 2559, 0x3f3c, 1599, 0x4879, 0x0010, 0x1550, 0xaa17,
         0x0cb9, 0xffff, 0, 0x0010, 0x1550)
    equal()
    emit(0x0c79, 0, 0x0010, 0x1554)
    equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit, COCAINE_DISPLAY="2560x1600")
        assert result.returncode == 0, result.stderr

    result = run(setup, COCAINE_DISPLAY="4096x4096")
    assert result.returncode == 126 and "24-bit address space" in result.stderr, result.stderr

    words = setup[:]
    failures = []
    emit(0x2f0c, 0x3f3c, 1280, 0x3f3c, 800, 0x3f3c, 0x0100, 0xa91d)
    for what, pressed in ((1, 1), (2, 0)):
        emit(0x558f, 0x3f3c, 1 << what, 0x4879, 0x0010, 0x1800,
             0x2f3c, 0, 300, 0x42a7, 0xa860,
             0x101f, 0x0c00, 1)
        equal()
        emit(0x0c79, what, 0x0010, 0x1800)
        equal()
        emit(0x0cb9, 700, 1100, 0x0010, 0x180a)
        equal()
        emit(0x558f, 0xa974, 0x101f, 0x0c00, pressed)
        equal()
        emit(0x558f, 0x2f39, 0x0010, 0x180a, 0x4879, 0x0010, 0x1900,
             0xa92c, 0x301f, 0x0c40, 3)
        equal()
        emit(0x2079, 0x0010, 0x1900, 0x0c68, 8, 108)
        equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit, COCAINE_CLASSIC_PRESENT="1", COCAINE_DISPLAY="1280x800",
                     COCAINE_SCRIPT="wait 4; down 1100 700; wait 2; up 1100 700")
        assert result.returncode == 0, result.stderr

    words = setup[:]
    failures = []

    def emit(*values):
        words.extend(values)

    def equal():
        failures.append(len(words))
        emit(0x6600, 0)

    def get_gworld():
        emit(0x2f3c, 0x0010, 0x1b88,
             0x2f3c, 0x0010, 0x1b84,
             0x203c, 0x0008, 0x0005, 0xab1d)

    def get_screen_pixel():
        emit(0x3f3c, 100, 0x3f3c, 100,
             0x2f3c, 0x0010, 0x1b60, 0xaa17)

    # Give the main window a known screen pixel before hiding it with an
    # offscreen GWorld selected.
    emit(0x33fc, 0xffff, 0x0010, 0x1b60,
         0x33fc, 0, 0x0010, 0x1b62,
         0x33fc, 0, 0x0010, 0x1b64,
         0x3f3c, 100, 0x3f3c, 100,
         0x2f3c, 0x0010, 0x1b60, 0xaa16)
    get_screen_pixel()
    for offset, expected in ((0x1b60, 0xffff), (0x1b62, 0), (0x1b64, 0)):
        emit(0x0c79, expected, 0x0010, offset)
        equal()

    # NewGWorld(8) and SetGWorld(0, world), then snapshot both outputs from
    # GetGWorld so MoveWindow must preserve the application's selected world.
    for value, address in ((0, 0x1b78), (0, 0x1b7a), (32, 0x1b7c), (32, 0x1b7e)):
        emit(0x33fc, value, 0x0010, address)
    emit(0x3f3c, 0,
         0x2f3c, 0x0010, 0x1b80,
         0x3f3c, 8,
         0x2f3c, 0x0010, 0x1b78,
         0x2f3c, 0, 0,
         0x2f3c, 0, 0,
         0x2f3c, 0, 0,
         0x203c, 0x0016, 0, 0xab1d)
    emit(0x2f39, 0x0010, 0x1b80,
         0x2f3c, 0, 0,
         0x203c, 0x0008, 0x0006, 0xab1d)
    get_gworld()
    emit(0x2039, 0x0010, 0x1b88, 0xb0b9, 0x0010, 0x1b80)
    equal()
    emit(0x2039, 0x0010, 0x1b84, 0x23c0, 0x0010, 0x1b8c,
         0x2039, 0x0010, 0x1b88, 0x23c0, 0x0010, 0x1b90)
    emit(0x2f0c, 0x3f3c, 150, 0x3f3c, 150, 0x3f3c, 0, 0xa91b)
    get_gworld()
    emit(0x2039, 0x0010, 0x1b88, 0xb0b9, 0x0010, 0x1b90)
    equal()
    emit(0x2039, 0x0010, 0x1b84, 0xb0b9, 0x0010, 0x1b8c)
    equal()

    # Read the newly exposed desktop pixel through the real Leopard QuickDraw
    # bridge; at this patterned desktop coordinate it must be black, not red.
    emit(0x2038, 0x09de, 0x2f00, 0xa873)
    get_screen_pixel()
    for offset in (0x1b60, 0x1b62, 0x1b64):
        emit(0x0c79, 0, 0x0010, offset)
        equal()
    emit(0x2f39, 0x0010, 0x1b80,
         0x2f3c, 0, 0,
         0x203c, 0x0008, 0x0006, 0xab1d)
    get_gworld()
    emit(0x2039, 0x0010, 0x1b88, 0xb0b9, 0x0010, 0x1b90)
    equal()

    # A null GrafPort is also a valid saved state during exposure painting.
    # This reproduces the game's startup path that previously failed validation.
    emit(0x2f0c, 0xa915,
         0x2f3c, 0, 0, 0xa873,
         0x2f0c, 0xa916,
         0x2f3c, 0x0010, 0x1b98, 0xa874,
         0x4ab9, 0x0010, 0x1b98)
    equal()
    get_gworld()
    emit(0x2039, 0x0010, 0x1b88, 0x4a80)
    equal()
    emit(0x2039, 0x0010, 0x1b84, 0xb0b9, 0x0010, 0x1b8c)
    equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit)
        assert result.returncode == 0, result.stderr

    # A new window's local origin is its content's top-left, and CheckUpdate
    # draws its window picture instead of reporting an update event.
    words = setup[:]
    failures = []
    emit(0x206c, 2, 0x2050, 0x2450,
         0x598f, 0x3f3c, 130, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x2c5f,
         0x4aae, 16)
    equal()
    emit(0x0cae, 50, 60, 20)
    equal()
    emit(0x2f0e, 0xa873,
         0x23fc, 0, 0, 0x0010, 0x1560, 0x23fc, 2, 2, 0x0010, 0x1564,
         0x4879, 0x0010, 0x1560, 0xa8a2,
         0x0c2a, 255, 31 * 640 + 41)
    equal()
    emit(0x0c2a, 0, 45 * 640 + 70)
    equal()
    emit(0x598f, 0x3f3c, 130, 0xa9bc, 0x265f, 0x2f0e, 0x2f0b, 0xa92e,
         0x2f0c, 0xa873,
         0x598f, 0xaa32, 0x2a1f,
         0x558f, 0x3f3c, 0x0040, 0x4879, 0x0010, 0x1570, 0xa970, 0x101f, 0x4a00)
    equal()
    for y, x in ((30, 40), (45, 70), (50, 99)):
        emit(0x0c2a, 255, y * 640 + x)
        equal()
    emit(0x4879, 0x0010, 0x1580, 0xa874, 0xb9f9, 0x0010, 0x1580)
    equal()
    emit(0x598f, 0xaa32, 0x201f, 0xb085)
    equal()
    emit(0x558f, 0x2f2e, 122, 0xa8e2, 0x101f, 0x0c00, 1)
    equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit)
        assert result.returncode == 0, (failures, result.stderr)

    # Moving, resizing or disposing an invisible window exposes nothing behind it.
    words = setup[:]
    failures = []
    emit(0x2f0c, 0xa922, 0x2f0c, 0xa923)
    point(122, 50, 40, 0)
    emit(0x598f, 0x3f3c, 131, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xa9bd, 0x2c5f,
         0x4a2e, 110)
    equal()
    emit(0x2f0e, 0x3f3c, 300, 0x3f3c, 200, 0x3f3c, 0, 0xa91b)
    point(122, 50, 40, 0)
    emit(0x2f0e, 0x3f3c, 20, 0x3f3c, 20, 0x3f3c, 0x0100, 0xa91d)
    point(122, 350, 240, 0)
    emit(0x2f0e, 0xa914)
    point(122, 305, 205, 0)
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for jit in ("1", "0"):
        result = run(words, jit)
        assert result.returncode == 0, (failures, result.stderr)

    # Integrated presentation: a window repeatedly moved between the top of the screen, where
    # the menu bar covers its first rows, and an inset place keeps its local port and its
    # visible region below the menu bar.
    words = setup[:]
    failures = []
    for _ in range(6):
        for h, v, width, height in ((0, 0, 640, 480), (52, 36, 536, 408)):
            emit(0x2f0c, 0x3f3c, h, 0x3f3c, v, 0x3f3c, 0x0100, 0xa91b,
                 0x2f0c, 0x3f3c, width, 0x3f3c, height, 0x3f3c, 0x0100, 0xa91d,
                 0x558f, 0x3f3c, 0, 0x4879, 0x0010, 0x1a00, 0x2f3c, 0, 0, 0x42a7, 0xa860,
                 0x101f,
                 0x0c6c, height, 20)
            equal()
            emit(0x0c6c, width, 22)
            equal()
            point(24, 10, 25, 1)
            point(24, 10, 5, 0 if v == 0 else 1)
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    result = run(words, COCAINE_CLASSIC_INTEGRATED="1")
    assert result.returncode == 0, (failures, result.stderr)

    # An app that hides the menu bar (MBarHeight 0, GrayRgn covering the whole screen) owns
    # the top rows: its window sees them, and DrawMenuBar leaves its pixels there alone.
    # Moving a back window out from under a front one doesn't invalidate or erase the front
    # window, which never lost any of its visible area.
    words = setup[:]
    failures = []
    emit(0x206c, 2, 0x2050, 0x2450,
         0x23fc, 0, 0, 0x0010, 0x1a10, 0x23fc, 480, 640, 0x0010, 0x1a14,
         0x2f38, 0x09ee, 0x4879, 0x0010, 0x1a10, 0xa8df, 0x31fc, 0, 0x0baa,
         0x2f0c, 0x3f3c, 10, 0x3f3c, 10, 0x3f3c, 0x0100, 0xa91b,
         0x2f0c, 0x3f3c, 0, 0x3f3c, 0, 0x3f3c, 0x0100, 0xa91b)
    point(24, 10, 5, 1)
    emit(0x157c, 42, 5 * 640 + 10, 0xa930, 0xa937, 0x0c2a, 42, 5 * 640 + 10)
    equal()
    emit(0x2f0c, 0xa922, 0x2f0c, 0xa923,
         0x598f, 0x3f3c, 130, 0x42a7, 0x2f3c, 0xffff, 0xffff, 0xaa46, 0x2c5f,
         0x2f0e, 0xa922, 0x2f0e, 0xa923,
         0x157c, 42, 40 * 640 + 50,
         0x2f0c, 0x3f3c, 200, 0x3f3c, 200, 0x3f3c, 0, 0xa91b,
         0x558f, 0x2f3c, 40, 50, 0x2f2e, 122, 0xa8e8, 0x101f, 0x0c00, 0)
    equal()
    emit(0x0c2a, 42, 40 * 640 + 50)
    equal()
    emit(0xa9f4)
    for at in failures:
        words[at + 1] = (len(words) - at - 1) * 2
        emit(0xafff)
    for overrides in ({}, {"COCAINE_CLASSIC_INTEGRATED": "1"}):
        result = run(words, **overrides)
        assert result.returncode == 0, (overrides, failures, result.stderr)

    for suffix, message in (
            ([0x2f3c, 0, 1, 0x42a7, 0xa90a], "invalid 68k CalcVisBehind window"),
            ([0x2f0c, 0x42a7, 0xa90a], "invalid 68k CalcVisBehind port or damage region"),
            ([0x2f0c, 0xa922, 0x2f0c, 0x42a7, 0xa90a],
             "cannot recalculate 68k window visibility during BeginUpdate")):
        result = run(setup + suffix)
        assert result.returncode == 126 and message in result.stderr, result.stderr
