"""Exercise 68k working directories through the real Leopard File Manager."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

from classic_test_support import fork

exe = os.path.abspath(sys.argv[1])
root = os.path.abspath(sys.argv[2])
if not os.path.isfile(os.path.join(root, "usr/bin/python2.5")):
    sys.exit(77)

private_library = os.path.join(root, os.path.expanduser("~/Library").lstrip("/"))
os.makedirs(private_library, exist_ok=True)
directory = os.path.join(private_library, ".classic-wd-test-%d" % os.getpid())
os.mkdir(directory)
try:
    child = os.path.join(directory, "Child")
    os.mkdir(child)
    with open(os.path.join(child, "data"), "wb") as file:
        file.write(b"CHLD")
    with open(os.path.join(child, "data") + "/..namedfork/rsrc", "wb") as resource:
        resource.write(fork(extra=[(7, bytes.fromhex("12345678"), 0)]))
    nested = os.path.join(child, "Nested")
    os.mkdir(nested)
    with open(os.path.join(nested, "data"), "wb") as file:
        file.write(b"NEST")
    with open(os.path.join(directory, "data"), "wb") as file:
        file.write(b"ROOT")
    program = os.path.join(directory, "guest")
    open(program, "wb").close()
    words = []
    failures = []

    def emit(*values):
        words.extend(values)

    def check(branch=0x6600):
        failures.append(len(words))
        emit(branch, 0)

    # PB at 0x101000, Pascal names at 0x101100 and 0x101120.
    emit(0x207c, 0x0010, 0x1000,
         0xa214, 0x4a40)
    check()
    emit(0x2a28, 48,  # D5 = original default directory
         0x23fc, 0x063a, 0x4368, 0x0010, 0x1100,
         0x23fc, 0x696c, 0x6400, 0x0010, 0x1104,
         0x23fc, 0x0464, 0x6174, 0x0010, 0x1120,
         0x13fc, ord("a"), 0x0010, 0x1124,
         0x217c, 0x0010, 0x1100, 18, 0x4268, 22,
         0x217c, 0x4142, 0x4344, 28, 0x42a8, 48,
         0x7001, 0xa060, 0x4a40)
    check()
    emit(0x3628, 22)  # D3 is the working directory reference
    # Reopening with the same identifier must return the same reference.
    emit(0x4268, 22, 0x42a8, 48, 0x7001, 0xa060, 0x4a40)
    check()
    emit(0xb668, 22)
    check()
    # A different user identifier gets a distinct WD.
    emit(0x4268, 22, 0x42a8, 48, 0x217c, 0x4546, 0x4748, 28,
         0x7001, 0xa060, 0x4a40)
    check()
    emit(0x3c28, 22, 0xb668, 22)
    check(0x6700)
    emit(0x7002, 0xa060, 0x4a40)
    check()
    # GetWDInfo returns the actual volume and directory.
    emit(0x3143, 22, 0x42a8, 18, 0x4268, 26, 0x7007, 0xa060, 0x4a40)
    check()
    emit(0x0ca8, 0x4142, 0x4344, 28)
    check()
    emit(0x4aa8, 48)
    check(0x6700)
    emit(0x2828, 48)  # D4 = directory ID
    emit(0x3e28, 32)  # D7 = actual volume reference
    # Standard File's Up navigation reads the directory parent from DirInfo.
    emit(0x217c, 0x0010, 0x1b00, 18, 0x3147, 22,
         0x317c, 0xffff, 28, 0x2144, 48, 0x7009, 0xa260, 0x4a40)
    check()
    emit(0xbaa8, 100)  # ioDrParID equals the original directory
    check()
    emit(0x2028, 100, 0x2140, 48, 0x3147, 22,
         0x317c, 0xffff, 28, 0x7009, 0xa260, 0x4a40)
    check()
    emit(0xbaa8, 48)
    check()
    # The volume root remains identifiable even though it has no navigable parent.
    emit(0x217c, 0, 2, 48, 0x3147, 22, 0x317c, 0xffff, 28,
         0x7009, 0xa260, 0x4a40)
    check()
    emit(0x0ca8, 0, 2, 48)
    check()
    emit(0x217c, 0x0010, 0x1a00, 18, 0x7007, 0xa060, 0x4a40)
    check()
    # A full volume pathname resolves to the root too.
    emit(0x7000, 0x1039, 0x0010, 0x1a00, 0x5280,
         0x43f9, 0x0010, 0x1a00, 0xd3c0, 0x12bc, ord(":"),
         0x5239, 0x0010, 0x1a00, 0x4268, 22, 0x42a8, 48,
         0x7001, 0xa060, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    emit(0x5339, 0x0010, 0x1a00)
    emit(0x42a8, 18)
    emit(0x3147, 22, 0x317c, 1, 26, 0x7007, 0xa060, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    emit(0x317c, 0xcfc7, 22, 0x7007, 0xa060, 0x0c40, 0xffdd)
    check()
    # Index enumeration returns the volume, not the WD reference.
    emit(0x4268, 22, 0x317c, 1, 26, 0x7007, 0xa060, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    # Volume info returns the real volume and the WD directory's valence.
    emit(0x3143, 22, 0x4268, 28, 0x42a8, 18, 0xa207, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    emit(0x0c68, 2, 40)
    check()
    emit(0x13fc, 0x00ff, 0x0010, 0x1b00,
         0x217c, 0x0010, 0x1b00, 18, 0x3143, 22, 0x4268, 28,
         0xa207, 0x4a40)
    check()
    emit(0x4a39, 0x0010, 0x1b00)
    check(0x6700)
    emit(0x42a8, 18)
    # FCB enumeration treats a WD as its underlying volume.
    emit(0x42a8, 18, 0x3143, 22, 0x4268, 24, 0x317c, 1, 28,
         0x7008, 0xa060, 0x4a40)
    check()
    emit(0x0c68, 2, 24)
    check()
    emit(0x3143, 22, 0x4268, 28, 0xa007, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    emit(0x0c68, 2, 40)
    check()
    # Asynchronous calls complete with the standard File Manager callback.
    emit(0x43fa)
    completion_lea = len(words)
    emit(0, 0x2149, 12, 0x42a8, 18, 0x3143, 22, 0x42a8, 48,
         0x217c, 0x4142, 0x4344, 28, 0x7001, 0xa460, 0x4a40)
    check()
    emit(0x0c79, 0x55aa, 0x0010, 0x1900)
    check()
    emit(0xb668, 22)
    check()
    emit(0x42a8, 12)
    emit(0x4268, 26)
    # Opening the volume root returns its real volume reference.
    emit(0x3147, 22, 0x42a8, 18, 0x217c, 0, 2, 48,
         0x7001, 0xa060, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    # Open a file through the WD, then read the actual bytes.
    emit(0x217c, 0x0010, 0x1120, 18, 0x3143, 22,
         0x42a8, 48, 0x117c, 1, 27, 0xa200, 0x4a40)
    check()
    emit(0x217c, 0x0010, 0x1300, 32, 0x217c, 0, 4, 36,
         0x4268, 44, 0xa002, 0x4a40)
    check()
    emit(0x0cb9, 0x4348, 0x4c44, 0x0010, 0x1300)
    check()
    emit(0xa001, 0x4a40)
    check()
    # A nonzero directory ID overrides the WD for ordinary hierarchical opens.
    emit(0x217c, 0x0010, 0x1120, 18, 0x3143, 22,
         0x2145, 48, 0x117c, 1, 27, 0xa200, 0x4a40)
    check()
    emit(0x217c, 0x0010, 0x1300, 32, 0x217c, 0, 4, 36,
         0x4268, 44, 0xa002, 0x4a40)
    check()
    emit(0x0cb9, 0x524f, 0x4f54, 0x0010, 0x1300)
    check()
    emit(0xa001, 0x4a40)
    check()
    # Move from the original directory into the WD with ioNewDirID = 0.
    emit(0x23fc, 0x046d, 0x6f76, 0x0010, 0x1850,
         0x13fc, ord("e"), 0x0010, 0x1854,
         0x217c, 0x0010, 0x1850, 18, 0x3143, 22,
         0x42a8, 28, 0x42a8, 36, 0x2145, 48, 0x7005, 0xa260, 0x4a40)
    check()
    # Basic SetVol/GetVol preserves the WD and returns the directory name.
    emit(0x42a8, 18, 0x3143, 22, 0xa015, 0x4a40)
    check()
    emit(0x217c, 0x0010, 0x1700, 18, 0xa014, 0x4a40)
    check()
    emit(0xb668, 22)
    check()
    emit(0x0cb9, 0x0543, 0x6869, 0x0010, 0x1700)
    check()
    emit(0x0c79, 0x6c64, 0x0010, 0x1704)
    check()
    # FSMakeFSSpec and FSpOpenDF use the same virtual reference.
    emit(0x554f, 0x3f03, 0x42a7, 0x4879, 0x0010, 0x1120,
         0x4879, 0x0010, 0x1400, 0x7001, 0xaa52, 0x301f, 0x4a40)
    check()
    emit(0x0cb9, 0, 0, 0x0010, 0x1402)  # parent ID must not be zero
    check(0x6700)
    emit(0x554f, 0x4879, 0x0010, 0x1400, 0x1f3c, 1,
         0x4879, 0x0010, 0x1500, 0x7002, 0xaa52, 0x301f, 0x4a40)
    check()
    emit(0x3179, 0x0010, 0x1500, 24, 0x217c, 0x0010, 0x1300, 32,
         0x217c, 0, 4, 36, 0x4268, 44, 0xa002, 0x4a40)
    check()
    emit(0x0cb9, 0x4348, 0x4c44, 0x0010, 0x1300)
    check()
    emit(0xa001, 0x4a40)
    check()
    # FSpOpenResFile must also resolve a WD embedded in the FSSpec.
    emit(0x33c3, 0x0010, 0x1400, 0x42b9, 0x0010, 0x1402,
         0x554f, 0x4879, 0x0010, 0x1400, 0x1f3c, 1, 0x700d, 0xaa52,
         0x301f, 0x0c40, 0xffff)
    check(0x6700)
    emit(0x598f, 0x2f3c, 0x4441, 0x5441, 0x3f3c, 7, 0xa9a0,
         0x225f, 0x4a89)
    check(0x6700)
    emit(0x2251, 0x0c91, 0x1234, 0x5678)
    check()
    # HSetVol resolves a partial pathname relative to the WD.
    emit(0x23fc, 0x073a, 0x4e65, 0x0010, 0x1c00,
         0x23fc, 0x7374, 0x6564, 0x0010, 0x1c04,
         0x217c, 0x0010, 0x1c00, 18, 0x3143, 22, 0x42a8, 48,
         0xa215, 0x4a40)
    check()
    emit(0x42a8, 18, 0xa214, 0x4a40)
    check()
    emit(0xb668, 22)
    check()
    emit(0xb8a8, 48)
    check(0x6700)
    emit(0x217c, 0x0010, 0x1120, 18, 0x4268, 22, 0x42a8, 48,
         0x117c, 1, 27, 0xa200, 0x4a40)
    check()
    emit(0x217c, 0x0010, 0x1300, 32, 0x217c, 0, 4, 36,
         0x4268, 44, 0xa002, 0x4a40)
    check()
    emit(0x0cb9, 0x4e45, 0x5354, 0x0010, 0x1300)
    check()
    emit(0xa001, 0x4a40)
    check()
    # HSetVol with a WD ignores the explicit directory ID.
    emit(0x42a8, 18, 0x3143, 22, 0x217c, 0, 2, 48,
         0xa215, 0x4a40)
    check()
    emit(0xa214, 0x4a40)
    check()
    emit(0xb668, 22)
    check()
    emit(0xb8a8, 48)
    check()
    emit(0x0ca8, 0x4142, 0x4344, 28)
    check()
    emit(0x42a8, 18, 0x4268, 22, 0x4268, 26, 0x7007, 0xa060, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    emit(0xb8a8, 48)
    check()
    emit(0x0ca8, 0x4142, 0x4344, 28)
    check()
    emit(0x42a8, 18, 0x4268, 22, 0x4268, 28, 0xa207, 0x4a40)
    check()
    emit(0x0c68, 3, 40)  # default subdirectory contains data, Nested and move
    check()
    emit(0x42a8, 18, 0xa014, 0x4a40)
    check()
    emit(0xbe68, 22)  # GetVol after HSetVol reports the volume, not the WD.
    check()
    # Default-relative open must see Child/data.
    emit(0x217c, 0x0010, 0x1120, 18, 0x4268, 22, 0x42a8, 48,
         0x117c, 1, 27, 0xa200, 0x4a40)
    check()
    emit(0x217c, 0x0010, 0x1300, 32, 0x217c, 0, 4, 36,
         0x4268, 44, 0xa002, 0x4a40)
    check()
    emit(0x0cb9, 0x4348, 0x4c44, 0x0010, 0x1300)
    check()
    emit(0xa001, 0x4a40)
    check()
    # A SetVol volume name overrides a WD and selects the volume root.
    emit(0x217c, 0x0010, 0x1a00, 18, 0x3143, 22, 0xa015, 0x4a40)
    check()
    emit(0x42a8, 18, 0xa214, 0x4a40)
    check()
    emit(0xbe68, 22)
    check()
    emit(0x0ca8, 0, 2, 48)
    check()
    emit(0x3143, 22, 0x42a8, 18, 0x42a8, 48, 0xa215, 0x4a40)
    check()
    emit(0x3143, 22, 0x7002, 0xa060, 0x4a40)
    check()
    emit(0x217c, 0x0010, 0x1120, 18, 0x3143, 22, 0x42a8, 48,
         0xa200, 0x0c40, 0xffdd)  # closed WD cannot open
    check()
    emit(0x7002, 0xa060, 0x0c40, 0xffcd)  # second close: rfNumErr
    check()
    emit(0x4268, 26, 0x7007, 0xa060, 0x0c40, 0xffdd)  # closed WD: nsvErr
    check()
    # Missing and non-directory targets must not create references.
    emit(0x23fc, 0x083a, 0x6d69, 0x0010, 0x1800,
         0x23fc, 0x7373, 0x696e, 0x0010, 0x1804,
         0x13fc, ord("g"), 0x0010, 0x1808,
         0x217c, 0x0010, 0x1800, 18, 0x4268, 22, 0x42a8, 48,
         0x7001, 0xa060, 0x0c40, 0xffd5)
    check()
    emit(0x217c, 0x0010, 0x1120, 18, 0x4268, 22, 0x42a8, 48,
         0x7001, 0xa060, 0x0c40, 0xffd5)
    check()
    emit(0x42a8, 18, 0x3147, 22, 0xa015, 0x4a40)
    check()
    emit(0xa214, 0x4a40)
    check()
    emit(0x0ca8, 0, 2, 48)  # SetVol with a volume selects its root.
    check()
    emit(0xa9f4)
    for branch in failures:
        words[branch + 1] = (len(words) - branch - 1) * 2
        emit(0xafff)
    words[completion_lea] = (len(words) - completion_lea) * 2
    emit(0x33fc, 0x55aa, 0x0010, 0x1900, 0x4e75)
    with open(program + "/..namedfork/rsrc", "wb") as resource:
        resource.write(fork(code1_body=struct.pack(">%dH" % len(words), *words)))
    env = os.environ.copy()
    env.update(COCAINE_CLASSIC_68K="1", COCAINE_CLASSIC_QD_BRIDGE="1",
               COCAINE_NO_VIEWER="1", COCAINE_DISPLAY="640x480",
               PYTHONDONTWRITEBYTECODE="1")
    env.pop("COCAINE_CLASSIC_PRESENT", None)
    for jit in ("0", "1"):
        env["COCAINE_JIT"] = jit
        destination = os.path.join(child, "move")
        if os.path.exists(destination):
            os.unlink(destination)
        with open(os.path.join(directory, "move"), "wb") as file:
            file.write(b"moved")
        result = subprocess.run([exe, "--sysroot", root, "--max-insns", "1000",
                                 *(["--trace"] if os.environ.get("CLASSIC_WD_TRACE") else []), program],
                                env=env, capture_output=True, text=True, timeout=120)
        assert result.returncode == 0, result.stderr
        with open(destination, "rb") as file:
            assert file.read() == b"moved"
    # Resolve a native panel's folder through Leopard, then look up its file
    # using the returned volume and directory ID, as the 68k picker does.
    with tempfile.TemporaryDirectory(prefix="cocaine-classic-panel-", dir="/tmp") as selected:
        selected = os.path.realpath(selected)
        with open(os.path.join(selected, "data"), "wb") as file:
            file.write(b"panel")
        code = """
import ctypes, struct, sys
core = ctypes.CDLL("/System/Library/Frameworks/CoreServices.framework/Frameworks/CarbonCore.framework/CarbonCore")
core.FSPathMakeRef.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_void_p]
core.FSGetCatalogInfo.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
core.PBGetCatInfoSync.argtypes = [ctypes.c_void_p]
ref, isdir, info = ctypes.create_string_buffer(80), ctypes.c_ubyte(), ctypes.create_string_buffer(256)
assert core.FSPathMakeRef(sys.argv[1], ref, ctypes.byref(isdir)) == 0 and isdir.value
assert core.FSGetCatalogInfo(ref, 0x14, info, None, None, None) == 0
volume = struct.unpack_from(">h", info.raw, 2)[0]
directory = struct.unpack_from(">I", info.raw, 8)[0]
assert volume and directory
pb, name = ctypes.create_string_buffer(108), ctypes.create_string_buffer(256)
name.value = "\\x04data"
struct.pack_into(">I", pb, 18, ctypes.addressof(name))
struct.pack_into(">h", pb, 22, volume)
struct.pack_into(">I", pb, 48, directory)
assert core.PBGetCatInfoSync(pb) == 0
assert struct.unpack_from(">I", pb.raw, 100)[0] == directory
"""
        python_env = env.copy()
        python_env.pop("COCAINE_CLASSIC_68K", None)
        python_env.pop("COCAINE_CLASSIC_QD_BRIDGE", None)
        result = subprocess.run(
            [exe, "--arch", "ppc", "--sysroot", root,
             os.path.join(root, "usr/bin/python2.5"), "-c", code, selected],
            env=python_env, capture_output=True, text=True, timeout=120)
        assert result.returncode == 0, result.stderr
    for invalid in (
        [0x207c, 0x0010, 0x1000, 0x217c, 0x0100, 0, 18,
         0x7001, 0xa060, 0xa9f4],  # invalid input name
        [0x207c, 0x0010, 0x1000, 0x217c, 0x0010, 0x1014, 18,
         0x7007, 0xa060, 0xa9f4],  # output name overlaps the PB
        [0x207c, 0x0010, 0x1000, 0x217c, 0x0010, 0x1060, 18,
         0xa207, 0xa9f4],  # volume-info output overlaps the PB
        [0x207c, 0x00ff, 0xfffe, 0x7001, 0xa060, 0xa9f4],
    ):
        with open(program + "/..namedfork/rsrc", "wb") as resource:
            resource.write(fork(code1_body=struct.pack(">%dH" % len(invalid), *invalid)))
        result = subprocess.run([exe, "--sysroot", root, "--max-insns", "100", program],
                                env=env, capture_output=True, text=True, timeout=120)
        assert result.returncode == 126, result.stderr
    print("68k working-directory Leopard integration passed")
finally:
    shutil.rmtree(directory)
