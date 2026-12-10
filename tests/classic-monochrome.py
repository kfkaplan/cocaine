"""Exercise packed bitmap drawing through Leopard QuickDraw, without a display."""
import os
import struct
import subprocess
import sys

from classic_test_support import fork


exe = os.path.abspath(sys.argv[1])
sysroot = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "sysroots", "10.5"))
if not os.path.isfile(os.path.join(sysroot, "usr/lib/dyld")):
    print("Classic monochrome test requires a Leopard system root")
    sys.exit(77)

words = []
failures = []


def emit(*values):
    words.extend(value & 0xffff for value in values)


def equal():
    failures.append(len(words))
    emit(0x6600, 0)


def rect(address, top, left, bottom, right):
    emit(0x23fc, top, left, 0, address, 0x23fc, bottom, right, 0, address + 4)


def check_row(row, high, low):
    emit(0x0cab, high, low, row * 4)
    equal()


emit(0x486d, 0xffc0, 0xa86e,  # InitGraf
     0x486d, 0xffe0, 0xa874, 0x246d, 0xffe0)  # GetPort -> A2
emit(0x706c, 0xa11e, 0x2848, 0x2f0c, 0xa86f,  # NewPtr/OpenPort -> A4
     0x700c, 0xa11e, 0x2648, 0x294b, 2,  # NewPtr(12) -> A3, portBits.baseAddr
     0x397c, 4, 6,  # rowBytes
     0x297c, -2, -3, 8, 0x297c, 1, 10, 12,  # bitmap bounds
     0x297c, -2, -3, 16, 0x297c, 1, 6, 20)  # portRect
rect(0x4800, -1, -2, 1, 8)
emit(0x2f2c, 24, 0x3f3c, -2, 0x3f3c, -1, 0x3f3c, 8, 0x3f3c, 1, 0xa8de)
rect(0x4810, -2, 0, 1, 7)
emit(0x4878, 0x4810, 0xa87b)  # ClipRect
rect(0x4820, -2, -3, 1, 10)
for row in range(3):
    emit(0x277c, 0x0005, 0xcafe, row * 4)
emit(0x4878, 0x4820, 0xa8a2)  # PaintRect
check_row(0, 0x0005, 0xcafe)
check_row(1, 0x1f85, 0xcafe)
check_row(2, 0x1f85, 0xcafe)
emit(0x4878, 0x4820, 0xa8a3)  # EraseRect
for row in range(3):
    check_row(row, 0x0005, 0xcafe)
emit(0x4878, 0x4820, 0xa8a4)  # InvertRect
check_row(1, 0x1f85, 0xcafe)
check_row(2, 0x1f85, 0xcafe)
# A full-black source must not overwrite bits outside a partial-byte clip.
emit(0x700c, 0xa11e, 0x2248)
for row in range(3):
    emit(0x237c, 0xffff, 0xffff, row * 4)
emit(0x21c9, 0x4860, 0x31fc, 4, 0x4864)
rect(0x4866, -2, -3, 1, 10)
emit(0x4878, 0x4820, 0xa8a3,
     0x4878, 0x4860, 0x486c, 2, 0x4878, 0x4820, 0x4878, 0x4820,
     0x4267, 0x42a7, 0xa8ec, 0x2078, 0x4860, 0xa01f)
check_row(0, 0x0005, 0xcafe)
check_row(1, 0x1f85, 0xcafe)
check_row(2, 0x1f85, 0xcafe)
# A mono source and destination may alias; CopyBits must snapshot the source.
emit(0x486c, 2, 0x486c, 2, 0x4878, 0x4820, 0x4878, 0x4820,
     0x4267, 0x42a7, 0xa8ec)
check_row(1, 0x1f85, 0xcafe)
# Switching to the indexed screen and back must recreate/reselect the right depth.
emit(0x2f0a, 0xa873, 0x4878, 0x4820, 0xa8a2,
     0x2f0c, 0xa873, 0x4878, 0x4820, 0xa8a4)
check_row(1, 0x0005, 0xcafe)
# Full bitmap draw preserves both tail bits of the odd width and padded bytes.
emit(0x297c, -2, -3, 16, 0x297c, 1, 10, 20,
     0x2f2c, 24, 0x3f3c, -3, 0x3f3c, -2, 0x3f3c, 10, 0x3f3c, 1, 0xa8de,
     0x4878, 0x4820, 0xa87b, 0x4878, 0x4820, 0xa8a2)
for row in range(3):
    check_row(row, 0xfffd, 0xcafe)
# Round-trip through the indexed screen, including color-to-monochrome conversion.
rect(0x4830, 0, 0, 3, 13)
emit(0x2f0a, 0xa873, 0x206a, 2, 0x2050,  # screen PixMap -> A0
     0x486c, 2, 0x2f08, 0x4878, 0x4820, 0x4878, 0x4830,
     0x4267, 0x42a7, 0xa8ec,
     0x2f0c, 0xa873, 0x4878, 0x4820, 0xa8a3,
     0x206a, 2, 0x2050,
     0x2f08, 0x486c, 2, 0x4878, 0x4830, 0x4878, 0x4820,
     0x4267, 0x42a7, 0xa8ec)
for row in range(3):
    check_row(row, 0xfffd, 0xcafe)
# RGB pixel access addresses packed bits rather than treating them as bytes.
emit(0x42b8, 0x4840, 0x4278, 0x4844,
     0x3f3c, 9, 0x3f3c, 0, 0x4878, 0x4840, 0xaa17,
     0x4ab8, 0x4840)
equal()
emit(0x23fc, 0xffff, 0xffff, 0, 0x4840, 0x31fc, 0xffff, 0x4844,
     0x3f3c, 9, 0x3f3c, 0, 0x4878, 0x4840, 0xaa16)
check_row(2, 0xfff5, 0xcafe)
emit(0x42b8, 0x4840, 0x4278, 0x4844,
     0x3f3c, 9, 0x3f3c, 0, 0x4878, 0x4840, 0xaa17,
     0x0cb8, 0xffff, 0xffff, 0x4840)
equal()
# SetOrigin shifts bitmap/port/visibility, but leaves the local clip unchanged.
emit(0x3f3c, 5, 0x3f3c, 6, 0xa878)
rect(0x4830, 6, 5, 9, 18)
emit(0x4878, 0x4830, 0xa8a4)
check_row(2, 0xfff5, 0xcafe)
emit(0x4878, 0x4830, 0xa87b, 0x4878, 0x4830, 0xa8a4)
check_row(0, 0x0005, 0xcafe)
check_row(1, 0x0005, 0xcafe)
check_row(2, 0x000d, 0xcafe)
# The shared offscreen cache must distinguish equal-sized 8-bit and 1-bit worlds.
rect(0x4874, 0, 0, 3, 13)
emit(0x558f, 0x4878, 0x4870, 0x3f3c, 8, 0x4878, 0x4874,
     0x42a7, 0x42a7, 0x42a7, 0x203c, 0x0016, 0, 0xab1d, 0x301f, 0x4a40)
equal()
emit(0x2f38, 0x4870, 0xa873, 0x4878, 0x4874, 0xa8a2,
     0x4267, 0x4267, 0x4878, 0x4840, 0xaa17, 0x4ab8, 0x4840)
equal()
emit(0x2f0c, 0xa873, 0x4878, 0x4830, 0xa8a4,
     0x2f38, 0x4870, 0x203c, 0x0004, 4, 0xab1d)
check_row(0, 0xfffd, 0xcafe)
check_row(2, 0xfff5, 0xcafe)
# A color pixel pattern fills a clipped region with its alternating palette colors.
emit(0x2b4b, 0xfff0, 0x2f0a, 0xa873,
     0x23fc, 0xffff, 0xffff, 0, 0x4840, 0x31fc, 0xffff, 0x4844)
for x in (1, 2, 3, 5):
    emit(0x3f3c, x, 0x3f3c, 2, 0x4878, 0x4840, 0xaa16)
rect(0x4880, 2, 2, 4, 5)
emit(0x4878, 0x4880, 0xa87b, 0x598f, 0xa8d8, 0x265f,
     0x2f0b, 0x3f3c, 2, 0x3f3c, 2, 0x3f3c, 6, 0x3f3c, 4, 0xa8de,
     0x598f, 0x3f3c, 128, 0xaa0c, 0x245f,
     0x23fc, 0xffff, 0, 0, 0x4840, 0x4278, 0x4844, 0x4878, 0x4840, 0xaa14)
for callable in (False, True):
    emit(0x2f0b, 0x2f0a)
    if callable:
        emit(0x303c, 0xaa12, 0xa746, 0x4e90)
    else:
        emit(0xaa12)
for x, red, blue in ((1, 0xffff, 0xffff), (2, 0xffff, 0),
                     (3, 0, 0xffff), (5, 0xffff, 0xffff)):
    emit(0x3f3c, x, 0x3f3c, 2, 0x4878, 0x4840, 0xaa17,
         0x0c78, red, 0x4840)
    equal()
    emit(0x0c78, blue, 0x4844)
    equal()
emit(0x2f0a, 0xaa08,
     0x23fc, 0xffff, 0xffff, 0, 0x4840, 0x31fc, 0xffff, 0x4844,
     0x4878, 0x4840, 0xaa15,
     0x598f, 0x3f3c, 129, 0xaa0c, 0x245f, 0x2f0b, 0x2f0a, 0xaa12)
for x, blue in ((2, 0), (3, 0xffff), (5, 0xffff)):
    emit(0x3f3c, x, 0x3f3c, 2, 0x4878, 0x4840, 0xaa17,
         0x0c78, 0xffff, 0x4840)
    equal()
    emit(0x0c78, blue, 0x4844)
    equal()
emit(0x2f0a, 0xaa08,
     0x598f, 0x3f3c, 130, 0xaa0c, 0x245f, 0x2f0b, 0x2f0a, 0xaa12)
for x, blue in ((2, 0), (3, 0xffff)):
    emit(0x3f3c, x, 0x3f3c, 2, 0x4878, 0x4840, 0xaa17,
         0x0c78, 0xffff, 0x4840)
    equal()
    emit(0x0c78, blue, 0x4844)
    equal()
emit(0x2f0a, 0xaa08, 0x2f0b, 0xa8d9, 0x266d, 0xfff0)
emit(0x2f0c, 0xa87d, 0x204b, 0xa01f, 0x204c, 0xa01f, 0xa9f4)
failure = len(words)
emit(0xafff)
for branch in failures:
    words[branch + 1] = (failure - branch - 1) * 2

env = {**os.environ, "COCAINE_CLASSIC_68K": "1", "COCAINE_CLASSIC_QD_BRIDGE": "1",
       "COCAINE_CLASSIC_INTEGRATED": "0", "COCAINE_NO_VIEWER": "1"}
env.pop("COCAINE_CLASSIC_PRESENT", None)
program = ".classic-monochrome-" + str(os.getpid())
descriptor = os.open(program, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
os.close(descriptor)
try:
    pixpat = bytearray(28 + 50 + 32 + 8 + 2 * 8)
    struct.pack_into(">HII", pixpat, 0, 1, 28, 78)
    struct.pack_into(">H", pixpat, 32, 0x8004)
    struct.pack_into(">HH", pixpat, 38, 8, 8)
    struct.pack_into(">HHH", pixpat, 60, 4, 1, 4)
    struct.pack_into(">I", pixpat, 70, 110)
    pixpat[78:110] = bytes([0x0f] * 32)
    struct.pack_into(">HH", pixpat, 114, 0, 1)
    struct.pack_into(">HHHHHHHH", pixpat, 118, 0, 0xffff, 0, 0, 15, 0, 0, 0xffff)
    mono_pattern = bytearray(28)
    mono_pattern[20:28] = bytes([0xaa] * 8)
    no_table = bytearray(28 + 50 + 16)
    struct.pack_into(">HII", no_table, 0, 1, 28, 78)
    struct.pack_into(">H", no_table, 32, 0x8002)
    struct.pack_into(">HH", no_table, 38, 8, 8)
    struct.pack_into(">HHH", no_table, 60, 1, 1, 1)
    no_table[78:] = bytes([0xaa, 0] * 8)
    with open(program + "/..namedfork/rsrc", "wb") as resource:
        resource.write(fork(code1_body=struct.pack(">%dH" % len(words), *words),
                            pixel_patterns=[(128, pixpat, 0), (129, mono_pattern, 0),
                                            (130, no_table, 0)]))
    for jit in ("0", "1"):
        result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "3000",
                                 os.path.abspath(program)],
                                env={**env, "COCAINE_JIT": jit}, capture_output=True,
                                text=True, timeout=90)
        if result.returncode:
            print(result.stdout + result.stderr)
            raise SystemExit("packed monochrome QuickDraw failed (JIT=" + jit + ")")
finally:
    os.unlink(program)
print("Leopard packed monochrome drawing, clipping, padding and surface switching passed")
