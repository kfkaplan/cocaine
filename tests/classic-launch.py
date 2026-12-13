import os
import glob
import struct
import subprocess
import sys
import tempfile
import time

from classic_test_support import fork


with tempfile.TemporaryDirectory(prefix="cocaine-classic-launch-", dir="/tmp") as directory:
    program = os.path.join(directory, "guest")
    open(program, "wb").close()
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork())
    env = os.environ.copy()
    env.pop("COCAINE_CLASSIC_68K", None)
    env.pop("COCAINE_CLASSIC_QD_BRIDGE", None)
    exe = sys.argv[1]

    def run(*args):
        return subprocess.run([exe, *args, program], env=env, capture_output=True, text=True)

    info = run("--info")
    assert info.returncode == 0 and "Classic CODE resources" in info.stdout, info.stderr
    disabled = run()
    assert disabled.returncode == 126 and "not supported yet" in disabled.stderr, disabled.stderr
    env["COCAINE_CLASSIC_68K"] = "1"
    enabled = run("--max-insns", "20")
    assert enabled.returncode == 0, enabled.stderr
    bounded = run("--max-insns", "1")
    assert bounded.returncode == 126 and "instruction limit" in bounded.stderr, bounded.stderr
    gworld_failure_words = [
        0x23fc, 0x1234, 0x5678, 0x0010, 0x1000,  # nonzero result pointer
        0x23fc, 0, 0, 0x0010, 0x1010,
        0x23fc, 7, 9, 0x0010, 0x1014,            # nonempty bounds
        0x3f3c, 0x1234,                            # Pascal result slot
        0x4879, 0x0010, 0x1000,                   # GWorldPtr*
        0x3f3c, 8, 0x4879, 0x0010, 0x1010,       # depth and bounds
        0x42a7, 0x42a7, 0x2f3c, 0, 8,            # table, device, flags
        0x203c, 0x0016, 0, 0xab1d,               # NewGWorld
        0x301f, 0x0c40, 0xff94, 0x660a,          # result is memFullErr
        0x4ab9, 0x0010, 0x1000, 0x6602,          # output is nil
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(gworld_failure_words),
                                                         *gworld_failure_words)))
    gworld_failure = run("--max-insns", "100")
    assert gworld_failure.returncode == 0, gworld_failure.stderr
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_attributes=1))
    compressed = run("--max-insns", "20")
    assert compressed.returncode == 126 and "compressed" in compressed.stderr, compressed.stderr
    body = struct.pack(">15H", 0x598f, 0x2f3c, 0x4441, 0x5441, 0x3f3c, 7,
                       0xa9a0, 0x205f, 0x2008, 0x670c, 0x2250, 0x0c91,
                       0x1234, 0x5678, 0x6602) + struct.pack(">HH", 0xa9f4, 0xafff)
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=body,
                                 extra=[(1, b"", 0), (7, bytes.fromhex("12345678"), 0)]))
    resource = run("--max-insns", "40")
    assert resource.returncode == 0, resource.stderr
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=body, extra=[(7, bytes.fromhex("12345678"), 1)]))
    compressed_data = run("--max-insns", "40")
    assert compressed_data.returncode == 126 and "compressed" in compressed_data.stderr, compressed_data.stderr
    broken = bytearray(fork(code1_body=body, extra=[(7, bytes.fromhex("12345678"), 0)]))
    map_offset = struct.unpack_from(">I", broken, 4)[0]
    struct.pack_into(">I", broken, map_offset + 74, 0xffffff)
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(broken)
    malformed = run("--info")
    assert malformed.returncode == 126 and "invalid resource offset" in malformed.stderr, malformed.stderr

    long_fix_words = [
        0x598f, 0x7002, 0x2f00, 0xa83f, 0x201f, 0x0c80, 2, 0, 0x6602,
        0x598f, 0x70ff, 0x2f00, 0xa83f, 0x201f, 0x0c80, 0xffff, 0, 0x6602,
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(long_fix_words),
                                                         *long_fix_words)))
    long_fix = run("--max-insns", "100")
    assert long_fix.returncode == 0, long_fix.stderr

    ratio_words = [
        0x598f, 0x3f3c, 1, 0x3f3c, 2, 0xa869, 0x201f,
        0x0c80, 0, 0x8000, 0x6602,
        0x598f, 0x3f3c, 0xffff, 0x3f3c, 2, 0xa869, 0x201f,
        0x0c80, 0xffff, 0x8000, 0x6602,
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(ratio_words), *ratio_words)))
    ratio = run("--max-insns", "100")
    assert ratio.returncode == 0, ratio.stderr

    fixmul_words = [
        0x598f, 0x2f3c, 0x0001, 0x8000, 0x2f3c, 0, 0x8000,
        0xa868, 0x201f, 0x0c80, 0, 0xc000, 0x6602,
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(fixmul_words),
                                                         *fixmul_words)))
    fixmul = run("--max-insns", "100")
    assert fixmul.returncode == 0, fixmul.stderr

    fix2long_words = [
        0x598f, 0x2f3c, 1, 0x8000, 0xa840, 0x201f,
        0x0c80, 0, 2, 0x6602,
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(fix2long_words),
                                                         *fix2long_words)))
    fix2long = run("--max-insns", "100")
    assert fix2long.returncode == 0, fix2long.stderr

    rect_words = [
        0x2f3c, 0x0010, 0x1000, 0x3f3c, 10, 0x3f3c, 20, 0x3f3c, 30, 0x3f3c, 40,
        0xa8a7,
        0x0c79, 20, 0x0010, 0x1000, 0x6602,
        0x0c79, 10, 0x0010, 0x1002, 0x6602,
        0x0c79, 40, 0x0010, 0x1004, 0x6602,
        0x0c79, 30, 0x0010, 0x1006, 0x6602,
    ]
    rect_words += [
        0x2f3c, 0x0010, 0x1000, 0x3f3c, 3, 0x3f3c, 4, 0xa8a8,
        0x0c79, 24, 0x0010, 0x1000, 0x6602,
        0x0c79, 13, 0x0010, 0x1002, 0x6602,
        0x0c79, 44, 0x0010, 0x1004, 0x6602,
        0x0c79, 33, 0x0010, 0x1006, 0x6602,
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(rect_words), *rect_words)))
    rect = run("--max-insns", "100")
    assert rect.returncode == 0, rect.stderr

    window_call = [0x598f, 0x2ebc, 0x1234, 0x5678, 0x3f3c, 129,
                   0x42a7, 0x2f3c, 0xffff, 0xffff, 0xaa46]
    missing_window = window_call + [0x201f, 0x4a80, 0x6602, 0xa9f4, 0xafff]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(missing_window), *missing_window)))
    missing = run("--max-insns", "100")
    assert missing.returncode == 0 and "WIND ID 129 not in application fork" in missing.stderr, missing.stderr

    wind = struct.pack(">hhhhHBBBBiB", 0, 0, 384, 512, 4, 0, 0, 0, 0, 0, 0)
    window_body = struct.pack(">%dH" % (len(window_call) + 1), *(window_call + [0xa9f4]))
    for data, message in ((wind, "window creation is not supported"),
                          (wind[:-1], "truncated WIND resource")):
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=window_body, windows=[(129, data, 0)]))
        window = run("--max-insns", "100")
        assert window.returncode == 126 and message in window.stderr, window.stderr

    # GetNewCWindow must validate the current handle contents, not a stale fork copy.
    changed = [0x598f, 0x2f3c, 0x5749, 0x4e44, 0x3f3c, 129, 0xa9a0,
               0x205f, 0x2250, 0x137c, 1, 18] + window_call
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(changed), *changed),
                                 windows=[(129, wind, 0)]))
    changed_window = run("--max-insns", "100")
    assert changed_window.returncode == 126 and "truncated WIND resource" in changed_window.stderr, changed_window.stderr

    invalid_handle = [0x598f, 0x2f3c, 0x5749, 0x4e44, 0x3f3c, 129, 0xa9a0,
                      0x205f, 0x4290] + window_call
    for words, message in (
            (invalid_handle, "invalid 68k WIND resource handle"),
            ([0x11fc, 0, 0x0a5e] + window_call, "invalid 68k GetNewCWindow stack or resource state"),
            ([0x2e7c, 0, 1, 0xaa46], "invalid 68k GetNewCWindow stack or resource state")):
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(words), *words),
                                     windows=[(129, wind, 0)]))
        invalid = run("--max-insns", "100")
        assert invalid.returncode == 126 and message in invalid.stderr, invalid.stderr

    color_words = [
        0x486d, 0xffc0, 0xa86e,              # InitGraf
        0x23fc, 0xffff, 0, 0x0010, 0x1000,  # red RGBColor
        0x33fc, 0, 0x0010, 0x1004,
        0x598f, 0x4879, 0x0010, 0x1000, 0xaa33,  # Color2Index
        0x201f, 0x2f00, 0x4879, 0x0010, 0x1010, 0xaa34,  # Index2Color
        0x0c79, 0xffff, 0x0010, 0x1010, 0x6612,
        0x0c79, 0, 0x0010, 0x1012, 0x660a,
        0x0c79, 0, 0x0010, 0x1014, 0x6602,
        0xa9f4, 0xafff,
    ]
    with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
        resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(color_words), *color_words)))
    no_bridge = run("--max-insns", "100")
    assert no_bridge.returncode == 126 and "QuickDraw bridge" in no_bridge.stderr, no_bridge.stderr
    env["COCAINE_CLASSIC_QD_BRIDGE"] = "1"
    env["COCAINE_DISPLAY"] = "640x480"
    env.pop("COCAINE_SYSROOT", None)
    missing_root = run("--max-insns", "100")
    assert missing_root.returncode == 126 and "needs a Leopard system root" in missing_root.stderr, missing_root.stderr
    sysroot = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "sysroots", "10.5"))
    python = os.path.join(sysroot, "System/Library/Frameworks/Python.framework/Versions/2.5",
                          "Resources/Python.app/Contents/MacOS/Python")
    if os.path.isfile(python):
        env["COCAINE_NO_VIEWER"] = "1"
        sound_words = [
            0x21fc, 0, 8, 0x4904,
            0x21fc, 11025, 0, 0x4908,
            0x21fc, 0, 2, 0x490c,
            0x21fc, 0, 6, 0x4910,
            0x31fc, 60, 0x4914,
            0x21fc, 0x0080, 0xff40, 0x4916,
            0x21fc, 0xc080, 0x00ff, 0x491a,
            0x558f, 0x4878, 0x4800, 0x3f3c, 5,
            0x2f3c, 0, 0x8c, 0x42a7, 0xa807, 0x301f,
            0x4a40, 0x6600, 0,
            0x31fc, 81, 0x4a00,
            0x21fc, 0, 0x4900, 0x4a04,
            0x558f, 0x2f38, 0x4800, 0x4878, 0x4a00,
            0xa804, 0x301f, 0x4a40, 0x6600, 0,
            0x558f, 0x2f38, 0x4800, 0x1f3c, 1,
            0xa801, 0x301f, 0x4a40, 0x6600, 0,
            0xa9f4, 0xafff,
        ]
        for index, word in enumerate(sound_words):
            if word == 0x6600:
                sound_words[index + 1] = (len(sound_words) - index - 2) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(
                ">%dH" % len(sound_words), *sound_words)))
        sound_env = env.copy()
        sound_env["COCAINE_CLASSIX_TRACE_SOUND"] = "1"
        sound_pcm = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100",
                                    program], env=sound_env, capture_output=True, text=True)
        assert sound_pcm.returncode == 0, sound_pcm.stderr
        assert ("Sound Manager PCM frames=8 channels=1 bits=8 rate=11025.00 peak=1.0000"
                in sound_pcm.stderr), sound_pcm.stderr
        default_port_words = []
        default_port_failures = []

        def default_port_emit(*values):
            default_port_words.extend(values)

        def default_port_equal():
            default_port_failures.append(len(default_port_words))
            default_port_emit(0x6600, 0)

        default_port_emit(0x486d, 0xffc0, 0xa86e,
                          0x486d, 0xfff4, 0xa874, 0x202d, 0xfff4, 0x4a80)
        default_port_failures.append(len(default_port_words))
        default_port_emit(0x6700, 0)
        default_port_emit(0xa8fe, 0xa912,
                          0x598f, 0x3f3c, 130, 0xa9bc, 0x265f,
                          0x42b9, 0x0010, 0x1030,
                          0x23fc, 10, 10, 0x0010, 0x1034,
                          0x2f0b, 0x4879, 0x0010, 0x1030, 0xa8f6,
                          0x23fc, 0xffff, 0, 0x0010, 0x1010,
                          0x33fc, 0, 0x0010, 0x1014,
                          0x3f3c, 3, 0x3f3c, 4, 0x4879, 0x0010, 0x1010, 0xaa16,
                          0x3f3c, 3, 0x3f3c, 4, 0x4879, 0x0010, 0x1020, 0xaa17,
                          0x0c79, 0xffff, 0x0010, 0x1020)
        default_port_equal()
        default_port_emit(0x486d, 0xffc0, 0xa86e,
                          0x486d, 0xfff0, 0xa874, 0x202d, 0xfff0, 0xb0ad, 0xfff4)
        default_port_equal()
        default_port_emit(0xa9f4)
        default_port_failure = len(default_port_words)
        default_port_emit(0xafff)
        for at in default_port_failures:
            default_port_words[at + 1] = (default_port_failure - at - 1) * 2
        picture = (struct.pack(">Hhhhh", 38, 0, 0, 10, 10) + bytes.fromhex("110101") +
                   struct.pack(">Hhhhh", 10, 0, 0, 10, 10) + bytes.fromhex("0e0000002131") +
                   struct.pack(">hhhh", 0, 0, 10, 10) + b"\xff")
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(
                ">%dH" % len(default_port_words), *default_port_words),
                pictures=[(130, picture, 0)]))
        default_port = subprocess.run(
            [exe, "--sysroot", sysroot, "--max-insns", "100", program],
            env=env, capture_output=True, text=True, timeout=180)
        assert default_port.returncode == 0, default_port.stderr

        directory_id = os.stat(directory).st_ino & 0xffffffff
        volume_words = [
            0x207c, 0x0010, 0x1000,                     # parameter block
            0x217c, 0x0010, 0x1100, 18,                 # volume name buffer
            0xa214, 0x6626,                             # PBHGetVol succeeds
            0x0c68, 0, 16, 0x661e,                     # ioResult
            0x0ca8, directory_id >> 16, directory_id & 0xffff, 48, 0x6612,
            0x4a39, 0x0010, 0x1100, 0x670a,            # nonempty Pascal volume name
            0x42a8, 18, 0xa014, 0x6602,                # PBGetVol with nil name
            0xa9f4, 0xafff,
        ]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(volume_words),
                                                             *volume_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            volume = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert volume.returncode == 0, volume.stderr

        os.mkdir(os.path.join(directory, "Resources"))
        resource_path = os.path.join(directory, "Resources", "Data \u00c4")
        open(resource_path, "wb").close()
        external_resources = bytearray(fork(extra=[(7, bytes.fromhex("12345678"), 0)]))
        external_map = struct.unpack_from(">I", external_resources, 4)[0]
        external_resources[external_map + 30:external_map + 34] = b"JUNK"  # no CODE required
        with open(resource_path + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(external_resources)
        openres_words = [0x2f3c, 0x1122, 0x3344]
        openres_failures = []

        def openres_emit(*values):
            openres_words.extend(values)

        def openres_check():
            openres_failures.append(len(openres_words))
            openres_emit(0x6600, 0)

        def openres_file(name, reference, current, error=0):
            for offset, byte in enumerate(bytes([len(name)]) + name):
                openres_emit(0x13fc, byte, 0x0010, 0x1101 + offset)
            openres_emit(0x558f, 0x4879, 0x0010, 0x1101, 0xa997,
                         0x301f, 0x0c40, reference)
            openres_check()
            openres_emit(0x0c78, error, 0x0a60); openres_check()
            openres_emit(0x0c78, current, 0x0a5a); openres_check()

        openres_file(b":Resources:Data \x80", 3, 3)  # raw MacRoman and Classic colon path
        openres_emit(0x598f, 0x2f3c, 0x4441, 0x5441, 0x3f3c, 7, 0xa9a0, 0x205f,
                     0x2250, 0x0c91, 0x1234, 0x5678)
        openres_check()
        openres_emit(0x2648, 0xa02b, 0x2f0b, 0xa9a2,
                     0x2253, 0x0c91, 0x1234, 0x5678)
        openres_check()  # reload reads the external fork, not the application fork
        openres_file(b"guest", 2, 3)  # reopening the application does not reselect it
        openres_file(b"missing-resource-file", 0xffff, 3, 0xffd5)
        openres_emit(0x201f, 0x0c80, 0x1122, 0x3344); openres_check()
        openres_emit(0xa9f4)
        failure = len(openres_words)
        openres_emit(0xafff)
        for branch in openres_failures:
            openres_words[branch + 1] = (failure - branch - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(openres_words),
                                                             *openres_words),
                                     extra=[(7, bytes.fromhex("87654321"), 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            opened = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert opened.returncode == 0, opened.stderr
        with open(resource_path + "/..namedfork/rsrc", "rb") as resource_fork:
            assert resource_fork.read() == external_resources

        # File Manager traps run on Leopard's own File Manager.
        files_words = []
        files_failures = []

        def files_emit(*values):
            files_words.extend(values)

        def files_check(branch=0x6600):
            files_failures.append(len(files_words))
            files_emit(branch, 0)

        made = os.path.join(directory, "made")
        files_emit(0x23fc, 0x053a, 0x6d61, 0x0010, 0x1100,      # ":made"
                   0x13fc, 0x0064, 0x0010, 0x1104,
                   0x13fc, 0x0065, 0x0010, 0x1105)
        files_emit(0x554f, 0x4267, 0x42a7, 0x4879, 0x0010, 0x1100,
                   0x4879, 0x0010, 0x1400, 0x7001, 0xaa52,          # FSMakeFSSpec
                   0x301f, 0x0c40, 0xffd5); files_check()           # fnfErr
        files_emit(0x554f, 0x4879, 0x0010, 0x1400, 0x2f3c, 0x7474, 0x7874,
                   0x2f3c, 0x5445, 0x5854, 0x4267, 0x7004, 0xaa52,  # FSpCreate
                   0x301f); files_check()
        files_emit(0x554f, 0x4879, 0x0010, 0x1400, 0x1f3c, 3,
                   0x4879, 0x0010, 0x1500, 0x7002, 0xaa52,          # FSpOpenDF
                   0x301f); files_check()
        files_emit(0x0c79, 0x2000, 0x0010, 0x1500); files_check(0x6500)
        files_emit(0x207c, 0x0010, 0x1000,
                   0x42a8, 12, 0x3179, 0x0010, 0x1500, 24,
                   0x23fc, 0x4865, 0x6c6c, 0x0010, 0x1200,           # "Hello"
                   0x13fc, 0x006f, 0x0010, 0x1204,
                   0x217c, 0x0010, 0x1200, 32, 0x217c, 0, 5, 36, 0x4268, 44,
                   0xa003, 0x4a40); files_check()                    # Write
        files_emit(0x0ca8, 0, 5, 40); files_check()
        files_emit(0x317c, 1, 44, 0x42a8, 46, 0xa044, 0x4a40); files_check()  # SetFPos
        files_emit(0x217c, 0x0010, 0x1300, 32, 0x217c, 0, 16, 36, 0x4268, 44,
                   0xa002, 0x0c40, 0xffd9); files_check()           # Read to eofErr
        files_emit(0x0ca8, 0, 5, 40); files_check()
        files_emit(0x0cb9, 0x4865, 0x6c6c, 0x0010, 0x1300); files_check()
        files_emit(0xa011, 0x4a40); files_check()                    # GetEOF
        files_emit(0x0ca8, 0, 5, 28); files_check()
        files_emit(0xa001, 0x4a40); files_check()                    # Close
        files_emit(0xa002, 0x0c40, 0xffcd); files_check()           # closed: rfNumErr
        files_emit(0x217c, 0x0010, 0x1100, 18, 0x4268, 22, 0x4268, 28, 0x42a8, 48,
                   0xa20c, 0x4a40); files_check()                    # HGetFileInfo
        files_emit(0x0ca8, 0x5445, 0x5854, 32); files_check()
        files_emit(0x0ca8, 0x7474, 0x7874, 36); files_check()
        files_emit(0x0ca8, 0, 5, 54); files_check()
        files_emit(0x554f, 0x3f3c, 0x8000, 0x2f3c, 0x7072, 0x6566, 0x4227,
                   0x4879, 0x0010, 0x1600, 0x4879, 0x0010, 0x1604,
                   0x7000, 0xa823, 0x301f); files_check()           # FindFolder
        files_emit(0xa9f4)
        failure = len(files_words)
        files_emit(0xafff)
        for branch in files_failures:
            files_words[branch + 1] = (failure - branch - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(files_words),
                                                             *files_words)))
        for jit in ("1", "0"):
            if os.path.exists(made):
                os.remove(made)
            env["COCAINE_JIT"] = jit
            files = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                   env=env, capture_output=True, text=True, timeout=180)
            assert files.returncode == 0, files.stderr
            with open(made, "rb") as data:
                assert data.read() == b"Hello"

        ctable_words = []
        ctable_failures = []

        def ctable_emit(*values):
            ctable_words.extend(values)

        def ctable_check():
            ctable_failures.append(len(ctable_words))
            ctable_emit(0x6600, 0)

        ctable_emit(0x2f3c, 0x1122, 0x3344)  # stack canary
        ctable_emit(0x598f, 0x3f3c, 72, 0xaa18, 0x265f)
        ctable_emit(0x598f, 0x3f3c, 72, 0xaa18, 0x285f)
        ctable_emit(0x2253, 0x0c69, 1, 6); ctable_check()  # application clut overrides Leopard
        ctable_emit(0x337c, 0xdead, 10, 0x2254, 0x0c69, 0x1111, 10); ctable_check()
        ctable_emit(0x2f0b, 0xaa24, 0x2254, 0x0c69, 0x1111, 10); ctable_check()
        ctable_emit(0x2f0c, 0xaa24)
        for identifier, last in ((4, 15), (8, 255), (40, 255)):
            ctable_emit(0x598f, 0x3f3c, identifier, 0xaa18, 0x205f,
                        0x2250, 0x0c69, last, 6); ctable_check()
            ctable_emit(0x2f08, 0xaa24)
        ctable_emit(0x303c, 0xaa18, 0xa746, 0x2448)
        ctable_emit(0x2f3c, 0xdead, 0xbeef, 0x3f3c, 32767, 0x4e92, 0x201f, 0x4a80)
        ctable_check()  # missing table returns nil, including through a callable stub
        ctable_emit(0x201f, 0x0c80, 0x1122, 0x3344); ctable_check()
        ctable_emit(0xa9f4)
        failure = len(ctable_words)
        ctable_emit(0xafff)
        for branch in ctable_failures:
            ctable_words[branch + 1] = (failure - branch - 1) * 2
        custom_table = struct.pack(">IHH8H", 0x12345678, 0, 1,
                                   0, 0x1111, 0x2222, 0x3333, 1, 0xaaaa, 0xbbbb, 0xcccc)
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(ctable_words),
                                                             *ctable_words),
                                     color_tables=[(72, custom_table, 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            ctable = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "200", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert ctable.returncode == 0, ctable.stderr
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">4H", 0x598f, 0x3f3c, 72, 0xaa18),
                                     color_tables=[(72, custom_table[:8], 0)]))
        ctable = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "50", program],
                                env=env, capture_output=True, text=True, timeout=180)
        assert ctable.returncode == 126 and "invalid 68k GetCTable color table" in ctable.stderr, ctable.stderr
        invalid_ctable_words = [
            0x598f, 0x2f3c, 0x636c, 0x7574, 0x3f3c, 72, 0xa9a0, 0x205f,
            0x20bc, 0x0100, 0, 0x598f, 0x3f3c, 72, 0xaa18,
        ]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(invalid_ctable_words),
                                                             *invalid_ctable_words),
                                     color_tables=[(72, custom_table, 0)]))
        ctable = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "50", program],
                                env=env, capture_output=True, text=True, timeout=180)
        assert ctable.returncode == 126 and "invalid 68k GetCTable resource handle" in ctable.stderr, ctable.stderr

        palette_words = [
            0x486d, 0xffc0, 0xa86e,          # InitGraf
            0x3f3c, 129, 0x42a7,             # NewPalette arguments
            0x4878, 0xffff, 0xaa91,
            0xa025,                          # GetHandleSize
            0x0c80, 0, 0x0820, 0x6602,
            0x2f3c, 0, 0, 0x2f08, 0x3f3c, 0, 0xaa95,
            0xa9f4, 0xafff,
        ]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                             *palette_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                     env=env, capture_output=True, text=True, timeout=180)
            assert palette.returncode == 0, palette.stderr

        palette_words = []
        palette_failures = []

        def palette_emit(*values):
            palette_words.extend(values)

        def palette_check():
            palette_failures.append(len(palette_words))
            palette_emit(0x6600, 0)

        palette_emit(0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912)
        palette_emit(*window_call)
        palette_emit(0x23df, 0x0010, 0x1018)  # window
        for address in (0x1010, 0x1014):
            palette_emit(0x598f, 0x3f3c, 2, 0x42a7, 0x4878, 0xffff, 0xaa91,
                         0x23df, 0x0010, address)
        # Set distinct palettes on the window and application default.
        palette_emit(0x2f39, 0x0010, 0x1018, 0x2f39, 0x0010, 0x1010,
                     0x3f3c, 0, 0xaa95)
        palette_emit(0x4878, 0xffff, 0x2f39, 0x0010, 0x1014,
                     0x3f3c, 0, 0xaa95)
        palette_emit(0x598f, 0x2f39, 0x0010, 0x1018, 0xaa96,
                     0x201f, 0xb0b9, 0x0010, 0x1010)
        palette_check()
        # The callable trap uses the same Pascal result slot.
        palette_emit(0x303c, 0xaa96, 0xa746, 0x598f, 0x4878, 0xffff,
                     0x4e90, 0x201f, 0xb0b9, 0x0010, 0x1014)
        palette_check()
        # A nil window must not alias either explicit association.
        palette_emit(0x598f, 0x42a7, 0xaa96, 0x201f, 0x4a80)
        palette_check()
        palette_emit(0x42a7, 0x2f39, 0x0010, 0x1014, 0x3f3c, 0, 0xaa95)
        palette_emit(0x598f, 0x42a7, 0xaa96, 0x201f, 0xb0b9, 0x0010, 0x1014)
        palette_check()
        # Disposing an assigned handle must not leave a stale association.
        palette_emit(0x2079, 0x0010, 0x1014, 0xa023)
        palette_emit(0x598f, 0x42a7, 0xaa96, 0x201f, 0x4a80)
        palette_check()
        palette_emit(0xa9f4)
        failure = len(palette_words)
        palette_emit(0xafff)
        for branch in palette_failures:
            palette_words[branch + 1] = (failure - branch - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                             *palette_words),
                                     windows=[(129, wind, 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                     env=env, capture_output=True, text=True, timeout=180)
            assert palette.returncode == 0, palette.stderr

        def palette_resource(red):
            return (struct.pack(">H14x", 1) +
                    struct.pack(">HHHhh6x", red, 0x2345, 0x3456, 2, 0x1234))

        # Default fallback, application default, and window-specific resource.
        for resources, default_count, default_red, window_count, window_red in (
                ([], 2, 0xffff, 2, 0xffff),
                ([(0, palette_resource(0x1111), 0)], 1, 0x1111, 1, 0x1111),
                ([(0, palette_resource(0x1111), 0), (129, palette_resource(0x2222), 0)],
                 1, 0x1111, 1, 0x2222)):
            palette_words = []
            palette_failures = []
            palette_emit(0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912)
            palette_emit(0x598f, 0x4878, 0xffff, 0xaa96,
                         0x23df, 0x0010, 0x1010)
            palette_emit(0x2079, 0x0010, 0x1010, 0x2250,
                         0x0c51, default_count)
            palette_check()
            palette_emit(0x0c69, default_red, 16)
            palette_check()
            palette_emit(*window_call)
            palette_emit(0x23df, 0x0010, 0x1018)
            palette_emit(0x598f, 0x2f39, 0x0010, 0x1018, 0xaa96,
                         0x23df, 0x0010, 0x1014)
            palette_emit(0x2039, 0x0010, 0x1014, 0xb0b9, 0x0010, 0x1010)
            palette_failures.append(len(palette_words))
            palette_emit(0x6700, 0)  # window palette is a separate handle
            palette_emit(0x2079, 0x0010, 0x1014, 0x2250,
                         0x0c51, window_count)
            palette_check()
            palette_emit(0x0c69, window_red, 16)
            palette_check()
            palette_emit(0x337c, 0x9876, 16)  # changing window copy leaves default intact
            palette_emit(0x2079, 0x0010, 0x1010, 0x2250,
                         0x0c69, default_red, 16)
            palette_check()
            if resources:
                palette_emit(0x598f, 0x3f3c, 0, 0xaa92, 0x205f, 0x2250,
                             0x0c69, 0x1111, 16)
                palette_check()
            palette_emit(0x598f, 0x3f3c, 42, 0xaa92, 0x201f, 0x4a80)
            palette_check()
            palette_emit(0xa9f4)
            failure = len(palette_words)
            palette_emit(0xafff)
            for branch in palette_failures:
                palette_words[branch + 1] = (failure - branch - 1) * 2
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                                 *palette_words),
                                         windows=[(129, wind, 0)], palettes=resources))
            for jit in ("1", "0"):
                env["COCAINE_JIT"] = jit
                palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                         env=env, capture_output=True, text=True, timeout=180)
                assert palette.returncode == 0, palette.stderr

        # Convert three table entries into a smaller palette, forcing a move.
        palette_words = []
        palette_failures = []
        palette_emit(0x486d, 0xffc0, 0xa86e, 0xaa90)
        palette_emit(0x598f, 0x4878, 0xffff, 0xaa96, 0x23df, 0x0010, 0x1010)
        palette_emit(0x2079, 0x0010, 0x1010, 0x2250,
                     0x23c9, 0x0010, 0x1014)  # original data address
        palette_emit(0x7004, 0xa122)  # allocation prevents in-place growth
        palette_emit(0x23fc, 0x0010, 0x1120, 0x0010, 0x1100,
                     0x23fc, 0, 0, 0x0010, 0x1120,
                     0x23fc, 0, 2, 0x0010, 0x1124,
                     0x23fc, 0x9999, 0x1111, 0x0010, 0x1128,
                     0x23fc, 0x2222, 0x3333, 0x0010, 0x112c,
                     0x23fc, 0x8888, 0x4444, 0x0010, 0x1130,
                     0x23fc, 0x5555, 0x6666, 0x0010, 0x1134,
                     0x23fc, 0x7777, 0xaaaa, 0x0010, 0x1138,
                     0x23fc, 0xbbbb, 0xcccc, 0x0010, 0x113c)
        palette_emit(0x240f, 0x4879, 0x0010, 0x1100, 0x2f39, 0x0010, 0x1010,
                     0x3f3c, 4, 0x3f3c, 0x1234, 0xaa9f, 0xb48f)
        palette_check()
        palette_emit(0x2079, 0x0010, 0x1010, 0xa025, 0x0c80, 0, 64)
        palette_check()
        palette_emit(0x2250, 0x2009, 0xb0b9, 0x0010, 0x1014)
        palette_failures.append(len(palette_words))
        palette_emit(0x6700, 0)
        for offset, value in ((0, 3), (16, 0x1111), (18, 0x2222), (20, 0x3333),
                              (22, 4), (24, 0x1234), (32, 0x4444),
                              (48, 0xaaaa), (50, 0xbbbb), (52, 0xcccc)):
            palette_emit(0x0c69, value, offset)
            palette_check()
        # Callable trap also supports shrinking to a single table entry.
        palette_emit(0x33fc, 0, 0x0010, 0x1126, 0x303c, 0xaa9f, 0xa746,
                     0x4879, 0x0010, 0x1100, 0x2f39, 0x0010, 0x1010,
                     0x3f3c, 2, 0x3f3c, 7, 0x4e90,
                     0x2079, 0x0010, 0x1010, 0xa025, 0x0c80, 0, 32)
        palette_check()
        palette_emit(0x2250, 0x0c51, 1)
        palette_check()
        palette_emit(0x0c69, 2, 22)
        palette_check()
        palette_emit(0x0c69, 7, 24)
        palette_check()
        palette_emit(0xa9f4)
        failure = len(palette_words)
        palette_emit(0xafff)
        for branch in palette_failures:
            palette_words[branch + 1] = (failure - branch - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                             *palette_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                     env=env, capture_output=True, text=True, timeout=180)
            assert palette.returncode == 0, palette.stderr

        palette_words = []
        palette_failures = []
        palette_emit(0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912)
        palette_emit(0x598f, 0x3f3c, 3, 0x42a7, 0x3f3c, 2, 0x3f3c, 7, 0xaa91,
                     0x23df, 0x0010, 0x1010)
        palette_emit(0x2079, 0x0010, 0x1010, 0x2250, 0x0c69, 0, 16)
        palette_check()  # nil color table creates black entries
        palette_emit(0x4878, 0xffff, 0x2f39, 0x0010, 0x1010,
                     0x3f3c, 0, 0xaa95)
        palette_emit(*window_call)
        palette_emit(0x205f, 0x598f, 0x2f08, 0xaa96, 0x205f, 0x2250, 0x0c51, 3)
        palette_check()
        palette_emit(0x0c69, 2, 22)
        palette_check()
        palette_emit(0x0c69, 7, 24)
        palette_check()
        palette_emit(0xa9f4)
        failure = len(palette_words)
        palette_emit(0xafff)
        for branch in palette_failures:
            palette_words[branch + 1] = (failure - branch - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                             *palette_words),
                                     windows=[(129, wind, 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                     env=env, capture_output=True, text=True, timeout=180)
            assert palette.returncode == 0, palette.stderr

        # Animated entries with identical RGB values retain distinct device indexes.
        palette_words = []
        palette_failures = []
        palette_emit(0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912)
        palette_emit(*window_call)
        palette_emit(0x23df, 0x0010, 0x1018)
        palette_emit(0x2f39, 0x0010, 0x1018, 0xa873)
        palette_emit(0x598f, 0x3f3c, 2, 0x42a7, 0x3f3c, 4, 0x3f3c, 0, 0xaa91,
                     0x23df, 0x0010, 0x1010)
        palette_emit(0x23fc, 0xffff, 0, 0x0010, 0x1040, 0x33fc, 0, 0x0010, 0x1044)
        for entry in (0, 1):
            palette_emit(0x2f39, 0x0010, 0x1010, 0x3f3c, entry,
                         0x4879, 0x0010, 0x1040, 0xaa9c)
        palette_emit(0x33fc, 1, 0x0010, 0x1080,
                     0x23fc, 0x1357, 0x2468, 0x0010, 0x1082,
                     0x33fc, 0x369c, 0x0010, 0x1086,
                     0x3f3c, 0xffff, 0x3f3c, 0, 0x4879, 0x0010, 0x1080, 0xaa3f)
        palette_emit(0x2f3c, 0, 1, 0x4879, 0x0010, 0x1070, 0xaa34)
        palette_emit(0x2f39, 0x0010, 0x1018, 0x2f39, 0x0010, 0x1010,
                     0x3f3c, 0, 0xaa95)
        unsupported_index_words = palette_words[:] + [0x3f3c, 0, 0xaa97, 0xa9f4]
        palette_emit(0x598f, 0x3f3c, 0, 0x7000, 0xaaa2, 0x201f, 0x2800)
        palette_emit(0x0c80, 0, 1); palette_check()
        palette_emit(0x598f, 0x3f3c, 1, 0x7000, 0xaaa2, 0x201f, 0x2a00, 0xb084)
        palette_failures.append(len(palette_words))
        palette_emit(0x6700, 0)
        palette_emit(0x23fc, 0, 0xffff, 0x0010, 0x1040)
        palette_emit(0x2f39, 0x0010, 0x1018, 0x3f3c, 0,
                     0x4879, 0x0010, 0x1040, 0xaa99)
        for register, red, green in ((4, 0, 0xffff), (5, 0xffff, 0)):
            palette_emit(0x2f00 + register, 0x4879, 0x0010, 0x1060, 0xaa34)
            palette_emit(0x0c79, red, 0x0010, 0x1060); palette_check()
            palette_emit(0x0c79, green, 0x0010, 0x1062); palette_check()
        palette_emit(0x2f39, 0x0010, 0x1010, 0xaa93)
        palette_emit(0x2f04, 0x4879, 0x0010, 0x1060, 0xaa34)
        palette_emit(0x2039, 0x0010, 0x1070, 0xb0b9, 0x0010, 0x1060); palette_check()
        palette_emit(0x3039, 0x0010, 0x1074, 0xb079, 0x0010, 0x1064); palette_check()
        palette_emit(0xa9f4)
        failure = len(palette_words)
        palette_emit(0xafff)
        for branch in palette_failures:
            palette_words[branch + 1] = (failure - branch - 1) * 2
        visible_palette_window = struct.pack(">hhhhHBBBBiB", 0, 0, 384, 512, 4, 1, 0, 0, 0, 0, 0)
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                             *palette_words),
                                     windows=[(129, visible_palette_window, 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                     env=env, capture_output=True, text=True, timeout=180)
            assert palette.returncode == 0, palette.stderr
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(unsupported_index_words),
                                                             *unsupported_index_words),
                                     windows=[(129, visible_palette_window, 0)]))
        unsupported_index = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                           env=env, capture_output=True, text=True, timeout=180)
        assert unsupported_index.returncode == 126 and "indexed palette foreground" in unsupported_index.stderr, unsupported_index.stderr

        palette_words = []
        palette_failures = []
        palette_emit(0x486d, 0xffc0, 0xa86e, 0xaa90)
        palette_emit(0x598f, 0x3f3c, 2, 0x42a7, 0x3f3c, 2, 0x3f3c, 0, 0xaa91,
                     0x23df, 0x0010, 0x1010)
        palette_emit(0x23fc, 0x1234, 0x5678, 0x0010, 0x1040, 0x33fc, 0x9abc, 0x0010, 0x1044)
        palette_emit(0x2f39, 0x0010, 0x1010, 0x3f3c, 1, 0x4879, 0x0010, 0x1040, 0xaa9c)
        palette_emit(0x2f39, 0x0010, 0x1010, 0x3f3c, 1, 0x4879, 0x0010, 0x1050, 0xaa9b)
        palette_emit(0x0c79, 0x1234, 0x0010, 0x1050); palette_check()
        palette_emit(0x0c79, 0x5678, 0x0010, 0x1052); palette_check()
        palette_emit(0x0c79, 0x9abc, 0x0010, 0x1054); palette_check()
        palette_emit(0x2f39, 0x0010, 0x1010, 0x3f3c, 4, 0x7003, 0xaaa2)
        palette_emit(0x2079, 0x0010, 0x1010, 0xa025, 0x0c80, 0, 80); palette_check()
        palette_emit(0x2f39, 0x0010, 0x1010, 0x3f3c, 0xc000, 0x303c, 0x0616, 0xaaa2)
        palette_emit(0x3f3c, 0, 0x2f39, 0x0010, 0x1010, 0x303c, 0x0417, 0xaaa2,
                     0x301f, 0x0c40, 0xc000); palette_check()
        for boolean, updates in ((0x0108, 0xe000), (0x0008, 0xc000)):
            palette_emit(0x4878, 0xffff, 0x2f39, 0x0010, 0x1010,
                         0x3f3c, boolean, 0xaa95)
            palette_emit(0x558f, 0x2f39, 0x0010, 0x1010, 0x303c, 0x0417, 0xaaa2,
                         0x301f, 0x0c40, updates); palette_check()
        palette_emit(0x7008, 0xa122, 0x23c8, 0x0010, 0x1014)
        palette_emit(0x2f39, 0x0010, 0x1010, 0x2f39, 0x0010, 0x1014, 0xaaa0)
        palette_emit(0x2079, 0x0010, 0x1014, 0x2250, 0x0c69, 3, 6); palette_check()
        palette_emit(0x0c69, 0x1234, 18); palette_check()
        palette_emit(0x2f39, 0x0010, 0x1014, 0xaa24)
        palette_emit(0xa9f4)
        failure = len(palette_words)
        palette_emit(0xafff)
        for branch in palette_failures:
            palette_words[branch + 1] = (failure - branch - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(palette_words),
                                                             *palette_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                     env=env, capture_output=True, text=True, timeout=180)
            assert palette.returncode == 0, palette.stderr

        # A truncated resource or managed color-table handle must fail explicitly.
        bad_palette_words = [0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa9f4]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bad_palette_words),
                                                             *bad_palette_words),
                                     palettes=[(0, b"\x00\x01", 0)]))
        bad_palette = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                     env=env, capture_output=True, text=True, timeout=180)
        assert bad_palette.returncode == 126 and "invalid 68k palette resource header" in bad_palette.stderr, bad_palette.stderr

        bad_table_words = [
            0x486d, 0xffc0, 0xa86e, 0xaa90,
            0x598f, 0x4878, 0xffff, 0xaa96, 0x23df, 0x0010, 0x1010,
            0x7008, 0xa122, 0x2250, 0x337c, 2, 6,  # 8-byte table claims 3 entries
            0x2f08, 0x2f39, 0x0010, 0x1010, 0x42a7, 0xaa9f, 0xa9f4,
        ]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bad_table_words),
                                                             *bad_table_words)))
        bad_table = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                   env=env, capture_output=True, text=True, timeout=180)
        assert bad_table.returncode == 126 and "invalid 68k CTab2Palette color table" in bad_table.stderr, bad_table.stderr

        bridge_words = []
        bridge_failures = []

        def bridge_emit(*values):
            bridge_words.extend(values)

        def bridge_fail(op=0x6600):
            bridge_failures.append(len(bridge_words))
            bridge_emit(op, 0)

        file_id = os.stat(program).st_ino & 0xffffffff
        bridge_emit(0x207c, 0x0010, 0x1000)
        bridge_emit(0x217c, 0x0010, 0x1100, 18, 0x317c, 2, 24)
        bridge_emit(0x7008, 0xa260); bridge_fail()
        bridge_emit(0x0ca8, file_id >> 16, file_id & 0xffff, 32); bridge_fail()
        bridge_emit(0x0ca8, directory_id >> 16, directory_id & 0xffff, 58); bridge_fail()
        bridge_emit(0x0828, 1, 36); bridge_fail(0x6700)
        fcb_size_at = len(bridge_words)
        bridge_emit(0x0ca8, 0, 0, 40); bridge_fail()
        bridge_emit(0x0cb9, 0x0567, 0x7565, 0x0010, 0x1100); bridge_fail()
        bridge_emit(0x0c79, 0x7374, 0x0010, 0x1104); bridge_fail()
        bridge_emit(0x317c, 1, 28, 0x7008, 0xa260); bridge_fail()
        bridge_emit(0x0c68, 2, 24); bridge_fail()
        bridge_emit(0x598f, 0x3f3c, 4, 0xa9b9, 0x205f, 0x2008); bridge_fail(0x6700)
        bridge_emit(0x2b48, 0xfffc, 0x2250, 0x0c51, 0x3f00); bridge_fail()
        bridge_emit(0x558f, 0x2f08, 0xa9a4, 0x301f, 0x4a40); bridge_fail()
        bridge_emit(0x598f, 0x2f3c, 0x4355, 0x5253, 0x3f3c, 4, 0xa9a0, 0x205f)
        bridge_emit(0xb1ed, 0xfffc); bridge_fail()
        bridge_emit(0x2f08, 0xa9a3)
        bridge_emit(0x598f, 0x3f3c, 4, 0xa9b9, 0x205f, 0x2008); bridge_fail(0x6700)
        bridge_emit(0x2250, 0x0c51, 0x3f00); bridge_fail()
        bridge_emit(0x598f, 0x3f3c, 999, 0xa9b9, 0x205f, 0x2008); bridge_fail()
        bridge_emit(0x598f, 0x3f3c, 4, 0xaa1b, 0x205f, 0x2008); bridge_fail()
        bridge_emit(0xa9f4)
        bridge_failure = len(bridge_words)
        bridge_emit(0xafff)
        for at in bridge_failures:
            bridge_words[at + 1] = (bridge_failure - at - 1) * 2
        fork_size = len(fork(code1_body=struct.pack(">%dH" % len(bridge_words), *bridge_words)))
        bridge_words[fcb_size_at + 1] = fork_size >> 16
        bridge_words[fcb_size_at + 2] = fork_size & 0xffff
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bridge_words), *bridge_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            bridge = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "200", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert bridge.returncode == 0, bridge.stderr
        bridge_words = []
        bridge_failures = []
        bridge_emit(0x598f, 0x3f3c, 4, 0xa9b9, 0x205f, 0x2008); bridge_fail(0x6700)
        bridge_emit(0x2250, 0x0c51, 0x1234); bridge_fail()
        bridge_emit(0x558f, 0x2f08, 0xa9a4, 0x301f, 0x0c40, 2); bridge_fail()
        bridge_emit(0x3f3c, 0, 0xa998)
        bridge_emit(0x558f, 0xa9af, 0x301f, 0x4a40); bridge_fail()
        bridge_emit(0x558f, 0xa994, 0x301f, 0x4a40); bridge_fail()
        bridge_emit(0x598f, 0x3f3c, 4, 0xa9b9, 0x205f, 0x2008); bridge_fail(0x6700)
        bridge_emit(0x2250, 0x0c51, 0x3f00); bridge_fail()
        bridge_emit(0x558f, 0x2f08, 0xa9a4, 0x301f, 0x4a40); bridge_fail()
        bridge_emit(0x3f3c, 2, 0xa998)
        bridge_emit(0x598f, 0x3f3c, 4, 0xa9b9, 0x205f, 0x2250, 0x0c51, 0x1234); bridge_fail()
        bridge_emit(0xa9f4)
        bridge_failure = len(bridge_words)
        bridge_emit(0xafff)
        for at in bridge_failures:
            bridge_words[at + 1] = (bridge_failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bridge_words),
                                                             *bridge_words),
                                     cursors=[(4, bytes.fromhex("1234") + bytes(66), 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            override = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                      env=env, capture_output=True, text=True, timeout=180)
            assert override.returncode == 0, override.stderr

        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(color_words), *color_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == 0, result.stderr

        def check_styled_text_edit(offscreen=False):
            styled_words = [
                0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa9cc,
                0x4879, 0x0010, 0x1030, 0xaa48,
                0x2f39, 0x0010, 0x1030, 0xa873,
            ]
            table = struct.pack(">IHH", 0x12345678, 0x8000, 255)
            # Keep canonical endpoints while moving the background and glyph colors.
            colors = [(65535, 65535, 65535), (0xcccc, 0xcccc, 0xcccc),
                      (65535, 0, 0), (0, 0, 65535)] + [(0, 0, 0)] * 252
            for index, rgb in enumerate(colors):
                table += struct.pack(">4H", index, *rgb)
            if offscreen:
                styled_words.extend([
                    0x4879, 0x0010, 0x1064, 0x4879, 0x0010, 0x1068,
                    0x203c, 8, 5, 0xab1d,
                    0x42b9, 0x0010, 0x1040,
                    0x23fc, 180, 420, 0x0010, 0x1044,
                    0x598f, 0x3f3c, 72, 0xaa18, 0x265f,
                    0x558f, 0x4879, 0x0010, 0x1060, 0x3f3c, 8,
                    0x4879, 0x0010, 0x1040, 0x2f0b, 0x42a7,
                    0x42a7, 0x203c, 0x0016, 0, 0xab1d, 0x548f,
                    0x2f39, 0x0010, 0x1060, 0x42a7, 0x203c, 8, 6, 0xab1d,
                    0x23fc, 0xcccc, 0xcccc, 0x0010, 0x1050,
                    0x33fc, 0xcccc, 0x0010, 0x1054,
                    0x4879, 0x0010, 0x1050, 0xaa15,
                ])
            styled_words.extend([
                0x23fc, 20, 20, 0x0010, 0x1000,
                0x23fc, 150, 400, 0x0010, 0x1004,
                0x23fc, 0x4142, 0, 0x0010, 0x1020,
                0x598f, 0x4879, 0x0010, 0x1000,
                0x4879, 0x0010, 0x1000, 0xa83e,
                0x23df, 0x0010, 0x1010,
            ])
            styled_scrap = struct.pack(">h", 2)
            for offset, face, color in ((0, 0, (65535, 0, 0)),
                                         (1, 1, (0, 0, 65535))):
                styled_scrap += struct.pack(">IhhhBBhHHH", offset, 14, 10, 0,
                                             face, 0, 12, *color)
            styled_words.extend([0x7000 | len(styled_scrap), 0xa122,
                                 0x23c8, 0x0010, 0x1014, 0x2250])
            for offset in range(0, len(styled_scrap), 2):
                word = struct.unpack_from(">H", styled_scrap, offset)[0]
                styled_words.extend([0x337c, word, offset])
            styled_words.extend([
                0x4879, 0x0010, 0x1020, 0x2f3c, 0, 2,
                0x2f39, 0x0010, 0x1014, 0x2f39, 0x0010, 0x1010,
                0x3f3c, 7, 0xa83d,
                0x4879, 0x0010, 0x1000, 0x2f39, 0x0010, 0x1010, 0xa9d3,
                0x3f3c, 0, 0x3f3c, 0xffff, 0x2f39, 0x0010, 0x1010, 0xa9dd,
            ])
            failures = []
            if offscreen:
                styled_words.extend([
                    0x3f3c, 100, 0x3f3c, 100, 0x4879, 0x0010, 0x1050, 0xaa17,
                ])
                for offset in (0x1050, 0x1052, 0x1054):
                    styled_words.extend([0x0c79, 0xcccc, 0x0010, offset])
                    failures.append(len(styled_words))
                    styled_words.extend([0x6600, 0])
                styled_words.extend([
                    0x598f, 0x2f39, 0x0010, 0x1060,
                    0x203c, 4, 0x17, 0xab1d,
                    0x205f, 0x598f, 0x2f08, 0x203c, 4, 0x0f, 0xab1d,
                    0x205f, 0x303c, 0xffff,
                ])
                # Require a red glyph pixel, not merely a successful TEUpdate.
                scan = len(styled_words)
                styled_words.extend([0x0c18, 2, 0x6708, 0x51c8])
                styled_words.append((scan - len(styled_words)) * 2 & 0xffff)
                failures.append(len(styled_words))
                styled_words.extend([0x6000, 0])
            styled_words.extend([
                0x598f, 0x2f39, 0x0010, 0x1010, 0xa9cb, 0x205f, 0x2050,
                0x0c50, 0x4142,
            ])
            failures.append(len(styled_words))
            styled_words.extend([
                0x6600, 0,
                0x2f39, 0x0010, 0x1010, 0xa9cd,
                0x2079, 0x0010, 0x1014, 0xa023,
            ])
            if offscreen:
                styled_words.extend([
                    0x2f39, 0x0010, 0x1064, 0x2f39, 0x0010, 0x1068,
                    0x203c, 8, 6, 0xab1d,
                    0x2f39, 0x0010, 0x1060, 0x203c, 4, 4, 0xab1d,
                    0x2f0b, 0xaa24,
                ])
            styled_words.extend([0xa9f4, 0xafff])
            for index, branch in enumerate(failures):
                styled_words[branch + 1] = (len(styled_words) - branch - 1) * 2
                styled_words.append(0xaff0 + index)
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(
                    ">%dH" % len(styled_words), *styled_words),
                    color_tables=[(72, table, 0)] if offscreen else []))
            styled_env = dict(env, COCAINE_JIT="1", COCAINE_CLASSIC_INTEGRATED="0")
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns",
                                     "300000" if offscreen else "1000", program],
                                    env=styled_env, capture_output=True, text=True, timeout=60)
            assert result.returncode == 0, result.stderr

        check_styled_text_edit()
        check_styled_text_edit(offscreen=True)

        def check_palette_inverse_update():
            palette = struct.pack(">H14x", 2)
            for value, usage in ((0xffff, 0), (0x1717, 10)):
                palette += struct.pack(">5H6x", value, value, value, usage, 0)
            words = [
                0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
                0x4879, 0x0010, 0x1030, 0xaa48,
                0x2f39, 0x0010, 0x1030, 0xa873,
                0xaa90, 0x42a7, 0xaa94,
                0x23fc, 0x1717, 0x1717, 0x0010, 0x1050,
                0x33fc, 0x1717, 0x0010, 0x1054,
                0x598f, 0x4879, 0x0010, 0x1050, 0xaa33,
                0x4879, 0x0010, 0x1050, 0xaa34,
            ]
            failures = []
            for offset in (0x1050, 0x1052, 0x1054):
                words.extend([0x0c79, 0x1717, 0x0010, offset])
                failures.append(len(words))
                words.extend([0x6600, 0])
            words.extend([0xa9f4, 0xafff])
            for at in failures:
                words[at + 1] = (len(words) - at - 2) * 2
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(
                    code1_body=struct.pack(">%dH" % len(words), *words),
                    palettes=[(0, palette, 0)]))
            result = subprocess.run(
                [exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                env=dict(env, COCAINE_CLASSIC_INTEGRATED="0", COCAINE_JIT="1"),
                capture_output=True, text=True, timeout=60)
            assert result.returncode == 0, result.stderr

        check_palette_inverse_update()

        for callable_trap, monochrome in ((False, False), (True, False),
                                          (False, True), (True, True)):
            bridge_words = [
                0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
                0x2f3c, 0x1357, 0x2468,
                0x23fc, 0x0341, 0x2042, 0x0010, 0x1000,
                0x558f, 0x4879, 0x0010, 0x1000, 0xa88c, 0x3e1f,
                0x23fc, 1000, 0, 0x0010, 0x1010,
                0x23fc, 0, 1, 0x0010, 0x1014,
            ]
            if monochrome:
                bridge_words.extend([0x4879, 0x0010, 0x1104, 0xa910,
                                     0x2f39, 0x0010, 0x1104, 0xa873])
            bridge_failures = []

            def script_call(selector):
                bridge_emit(0x2f3c, selector >> 16, selector & 0xffff)
                if callable_trap:
                    bridge_emit(0x303c, 0xa8b5, 0xa746, 0x4e90)
                else:
                    bridge_emit(0xa8b5)

            def line_break(text, length, start, end, code=2, offset=None):
                bridge_emit(0x3f3c, 0x55aa,
                            0x2f3c, text >> 16, text & 0xffff,
                            0x2f3c, 0, length, 0x2f3c, 0, start, 0x2f3c, 0, end,
                            0x42a7, 0x4879, 0x0010, 0x1010, 0x4879, 0x0010, 0x1014)
                script_call(0x821cfffe)
                bridge_emit(0x301f, 0x0c40, (code << 8) | 0xaa); bridge_fail()
                bridge_emit(0x0cb9, 0, end if offset is None else offset, 0x0010, 0x1014)
                bridge_fail()

            def text_width(text, offset, length):
                bridge_emit(0x558f, 0x2f3c, text >> 16, text & 0xffff,
                            0x3f3c, offset & 0xffff, 0x3f3c, length)
                if callable_trap:
                    bridge_emit(0x303c, 0xa886, 0xa746, 0x4e90)
                else:
                    bridge_emit(0xa886)
                bridge_emit(0x301f)

            text_width(0x101002, -1, 3)
            bridge_emit(0xbe40); bridge_fail()
            text_width(0, 0, 0)
            bridge_emit(0x4a40); bridge_fail()
            line_break(0x101001, 3, 0, 3)
            bridge_emit(0x2c3c, 1000, 0, 0x7000, 0x3007, 0x4840, 0x9c80,
                        0xbcb9, 0x0010, 0x1010)
            bridge_fail()
            bridge_emit(0x23fc, 0x0241, 0x2000, 0x0010, 0x1030,
                        0x558f, 0x4879, 0x0010, 0x1030, 0xa88c,
                        0x7c00, 0x3c1f, 0x4846, 0x23c6, 0x0010, 0x1010,
                        0x23fc, 0, 1, 0x0010, 0x1014)
            line_break(0x101001, 3, 0, 3, 0, 2)
            bridge_emit(0x3f3c, 50, 0x3f3c, 60, 0xa893,
                        0x4879, 0x0010, 0x1001, 0x3f3c, 3, 0x3f3c, 4)
            script_call(0x8008001e)
            bridge_emit(0x4879, 0x0010, 0x1020, 0xa89a,
                        0x0c79, 60, 0x0010, 0x1020)
            bridge_fail()
            bridge_emit(0x3007, 0x0640, 54, 0xb079, 0x0010, 0x1022); bridge_fail()
            for offset in range(0, 300, 4):
                bridge_emit(0x23fc, 0x4141, 0x4141, 0x0010, 0x1300 + offset)
            text_width(0x101300, 0, 100)
            bridge_emit(0x3c00, 0xdc46, 0xdc40)
            text_width(0x101300, 0, 300)
            bridge_emit(0xbc40); bridge_fail()
            bridge_emit(0x23fc, 30000, 0, 0x0010, 0x1010,
                        0x23fc, 0, 1, 0x0010, 0x1014)
            line_break(0x101300, 300, 10, 300)
            bridge_emit(0x201f, 0x0c80, 0x1357, 0x2468); bridge_fail()
            bridge_emit(0xa9f4)
            failure = len(bridge_words)
            bridge_emit(0xafff)
            for branch in bridge_failures:
                bridge_words[branch + 1] = (failure - branch - 1) * 2
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bridge_words),
                                                                 *bridge_words)))
            for jit in ("1", "0"):
                env["COCAINE_JIT"] = jit
                result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "2000", program],
                                        env=env, capture_output=True, text=True, timeout=180)
                assert result.returncode == 0, (
                    f"ScriptUtil callable={callable_trap} mono={monochrome} jit={jit}: "
                    + result.stderr)

        for callable_trap in (False, True):
            bridge_words = [
                0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
                0x2f3c, 0x1357, 0x2468,
                0x4879, 0x0010, 0x1100, 0xa874,
                0x4879, 0x0010, 0x1104, 0xa910,
                0x2f39, 0x0010, 0x1104, 0xa873,
                0x23fc, 40, 40, 0x0010, 0x1000,
                0x23fc, 44, 44, 0x0010, 0x1004,
                0x23fc, 41, 41, 0x0010, 0x1010,
                0x23fc, 43, 43, 0x0010, 0x1014,
                0x23fc, 0xaa55, 0xaa55, 0x0010, 0x1020,
                0x23fc, 0xaa55, 0xaa55, 0x0010, 0x1024,
                0x23fc, 0x55aa, 0x55aa, 0x0010, 0x1028,
                0x23fc, 0x55aa, 0x55aa, 0x0010, 0x102c,
                0x23fc, 0, 0, 0x0010, 0x1030,
                0x23fc, 0, 0, 0x0010, 0x1034,
            ]
            bridge_failures = []

            def mono_call(trap):
                if callable_trap:
                    bridge_emit(0x303c, trap, 0xa746, 0x4e90)
                else:
                    bridge_emit(trap)

            def mono_rect(trap, address=0x1000):
                bridge_emit(0x4879, 0x0010, address)
                mono_call(trap)

            def mono_pixel(x, y, value):
                bridge_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1040)
                mono_call(0xaa17)
                for component in (0x1040, 0x1042, 0x1044):
                    bridge_emit(0x0c79, value, 0x0010, component)
                    bridge_fail()

            bridge_emit(0x2f3c, 0, 33); mono_call(0xa862)
            bridge_emit(0x2f3c, 0, 30); mono_call(0xa863)
            mono_call(0xa89e)
            mono_rect(0xa8a3)  # Clear before narrowing the clip.
            mono_rect(0xa87b, 0x1010)
            mono_rect(0xa89d, 0x1020)
            mono_rect(0xa8a2)
            mono_pixel(41, 41, 0)
            mono_pixel(42, 41, 0xffff)
            mono_pixel(40, 41, 0xffff)
            mono_rect(0xa87c, 0x1028)
            mono_rect(0xa8a3)
            mono_pixel(41, 41, 0xffff)
            mono_pixel(42, 41, 0)
            mono_rect(0xa87c, 0x1030)
            mono_rect(0xa8a3)
            mono_call(0xa89e)
            bridge_emit(0x3f3c, 40, 0x3f3c, 42); mono_call(0xa893)
            bridge_emit(0x3f3c, 43, 0x3f3c, 42); mono_call(0xa891)
            mono_pixel(41, 42, 0)
            mono_pixel(42, 42, 0)
            mono_pixel(43, 42, 0xffff)
            mono_rect(0xa89a, 0x1050)
            for address, value in ((0x1050, 42), (0x1052, 43)):
                bridge_emit(0x0c79, value, 0x0010, address); bridge_fail()
            mono_rect(0xa8a3)
            bridge_emit(0x598f); mono_call(0xa8d8)
            bridge_emit(0x265f, 0x2f0b, 0x3f3c, 40, 0x3f3c, 40,
                        0x3f3c, 44, 0x3f3c, 44)
            mono_call(0xa8de)
            bridge_emit(0x2f0b); mono_call(0xa8d3)
            mono_pixel(41, 41, 0)
            mono_pixel(40, 41, 0xffff)
            bridge_emit(0x2f0b); mono_call(0xa8d9)
            bridge_emit(0x2f3c, 0, 30); mono_call(0xa862)
            bridge_emit(0x2f3c, 0, 33); mono_call(0xa863)
            mono_rect(0xa8a2)
            mono_pixel(41, 41, 0xffff)
            mono_rect(0xa8a3)
            mono_pixel(41, 41, 0)
            bridge_emit(0x2f39, 0x0010, 0x1100); mono_call(0xa873)
            bridge_emit(0x201f, 0x0c80, 0x1357, 0x2468); bridge_fail()
            bridge_emit(0xa9f4)
            failure = len(bridge_words)
            bridge_emit(0xafff)
            for branch in bridge_failures:
                bridge_words[branch + 1] = (failure - branch - 1) * 2
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bridge_words),
                                                                 *bridge_words)))
            for jit in ("1", "0"):
                env["COCAINE_JIT"] = jit
                result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                        env=env, capture_output=True, text=True, timeout=180)
                assert result.returncode == 0, result.stderr

        new_window_setup = [
            0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912,
            0x23fc, 30, 40, 0x0010, 0x1000,
            0x23fc, 130, 240, 0x0010, 0x1004,
            0x23fc, 0x0454, 0x6573, 0x0010, 0x1010,
            0x13fc, 0x74, 0x0010, 0x1014,
        ]

        def new_window_call(storage=0, rect=0x101000, title=0x101010,
                            visible=0x0100, behind=0xffffffff, go_away=0x0100,
                            callable_trap=False):
            words = [0x598f, 0x2f3c, storage >> 16, storage & 0xffff,
                     0x2f3c, rect >> 16, rect & 0xffff,
                     0x2f3c, title >> 16, title & 0xffff,
                     0x3f3c, visible, 0x3f3c, 2,
                     0x2f3c, behind >> 16, behind & 0xffff,
                     0x3f3c, go_away, 0x2f3c, 0x1122, 0x3344]
            return words + ([0x303c, 0xaa45, 0xa746, 0x4e90] if callable_trap else [0xaa45])

        bridge_words = new_window_setup[:]
        bridge_failures = []
        bridge_emit(0x4879, 0x0010, 0x1130, 0xa874,
                    0x4879, 0x0010, 0x1008, 0xa910,
                    0x4879, 0x0010, 0x100c, 0xaa48,
                    0x2039, 0x0010, 0x1008, 0xb0b9, 0x0010, 0x100c)
        bridge_fail(0x6700)
        bridge_emit(0x303c, 0xaa48, 0xa746, 0x2648,
                    0x4879, 0x0010, 0x1138, 0x4e93,
                    0x2039, 0x0010, 0x1138, 0xb0b9, 0x0010, 0x100c)
        bridge_fail()
        bridge_emit(0x4879, 0x0010, 0x1134, 0xa874,
                    0x2039, 0x0010, 0x1134, 0xb0b9, 0x0010, 0x1130)
        bridge_fail()
        bridge_emit(0x598f, 0x2f39, 0x0010, 0x100c,
                    0x203c, 4, 0x17, 0xab1d, 0x205f, 0x2050, 0x0c68, 8, 32)
        bridge_fail()
        bridge_emit(0x2079, 0x0010, 0x100c, 0x2068, 28, 0x2050, 0x0c68, 20, 2)
        bridge_fail()
        bridge_emit(*new_window_call(), 0x285f, 0x200c)
        bridge_fail(0x6700)
        bridge_emit(0x0c2c, 1, 110); bridge_fail()
        bridge_emit(0x0c2c, 1, 112); bridge_fail()
        for title, callable_trap in ((b"Changed", False), (b"", True), (b"A" * 255, True)):
            encoded = bytes([len(title)]) + title
            padded = encoded + (b"\0" if len(encoded) % 2 else b"")
            for offset in range(0, len(padded), 2):
                bridge_emit(0x33fc, int.from_bytes(padded[offset:offset + 2], "big"),
                            0x0010, 0x1020 + offset)
            if callable_trap:
                bridge_emit(0x303c, 0xa91a, 0xa746, 0x2648)
            bridge_emit(0x2f0c, 0x4879, 0x0010, 0x1020,
                        0x4e93 if callable_trap else 0xa91a,
                        0x4239, 0x0010, 0x1020,
                        0x2f0c, 0x4879, 0x0010, 0x1040, 0xa919,
                        0x0c39, len(title), 0x0010, 0x1040)
            bridge_fail()
            if title:
                bridge_emit(0x0c39, title[0], 0x0010, 0x1041); bridge_fail()
                bridge_emit(0x0c39, title[-1], 0x0010, 0x1040 + len(title)); bridge_fail()
            bridge_emit(0x206c, 134, 0xa025, 0x0c80, 0, len(title) + 1); bridge_fail()
        bridge_emit(0x303c, 0xa919, 0xa746, 0x2648,
                    0x2f0c, 0x4879, 0x0010, 0x1040, 0x4e93,
                    0x0c39, 255, 0x0010, 0x1040)
        bridge_fail()
        bridge_emit(0x558f, 0x3f3c, 0x0100, 0x4879, 0x0010, 0x1800,
                    0xa970, 0x101f, 0x0c00, 1)
        bridge_fail()
        bridge_emit(*new_window_call(), 0x245f,
                    0x2f0c, 0x4879, 0x0010, 0x1040, 0xa91a,
                    0x2f0a, 0x4879, 0x0010, 0x1040, 0xa919,
                    0x0cb9, 0x0454, 0x6573, 0x0010, 0x1040)
        bridge_fail()
        bridge_emit(0x2f0c, 0xa91f, 0x2f0a, 0x1f3c, 1, 0xa91c)
        for callable_trap in (False, True):
            if callable_trap:
                bridge_emit(0x303c, 0xa920, 0xa746, 0x2648)
            bridge_emit(0x2f0a, 0x4e93 if callable_trap else 0xa920,
                        0x598f, 0xa924, 0x205f, 0xb1ca)
            bridge_fail()
            for register in (2, 4):
                bridge_emit(0x0c28 | register, 1, 111); bridge_fail()
            bridge_emit(0x558f, 0x3f3c, 0x0100, 0x4879, 0x0010, 0x1800,
                        0xa970, 0x101f, 0x4a00)
            bridge_fail()
        bridge_emit(0x2f0a, 0xa91f)
        for register, activating in ((4, False), (2, True)):
            bridge_emit(0x558f, 0x3f3c, 0x0100, 0x4879, 0x0010, 0x1800,
                        0xa970, 0x101f, 0x0c00, 1)
            bridge_fail()
            bridge_emit(0x2039, 0x0010, 0x1802, 0x2208 | register, 0xb081)
            bridge_fail()
            bridge_emit(0x0839, 0, 0x0010, 0x180f)
            bridge_fail(0x6700 if activating else 0x6600)
        bridge_emit(0x2f0a, 0xa914,
                    0x2f0c, 0x4879, 0x0010, 0x1040, 0xa919,
                    0x0c39, 255, 0x0010, 0x1040)
        bridge_fail()
        bridge_emit(0x2b4f, 0xfff0)
        for hilited in (False, True):
            for callable_trap in (False, True):
                if callable_trap:
                    bridge_emit(0x303c, 0xa91c, 0xa746, 0x2648)
                bridge_emit(0x2f0c, 0x3f3c, 0x0100 if hilited else 0,
                            0x4e93 if callable_trap else 0xa91c,
                            0x0c2c, int(hilited), 111)
                bridge_fail()
                bridge_emit(0x2f0c, 0xa915, 0x0c2c, int(hilited), 111)
                bridge_fail()
                bridge_emit(0x0c2c, 1, 110); bridge_fail()
                bridge_emit(0x598f, 0xa924, 0x205f, 0xb1cc); bridge_fail()
                bridge_emit(0xbfed, 0xfff0); bridge_fail()
                bridge_emit(0x2f0c, 0xa91f, 0x0c2c, 1, 111); bridge_fail()
        bridge_emit(0x0cac, 0x1122, 0x3344, 152); bridge_fail()
        bridge_emit(0x226c, 118, 0x2251)
        for offset, value in ((2, 30), (4, 40), (6, 130), (8, 240)):
            bridge_emit(0x0c69, value, offset); bridge_fail()
        bridge_emit(0x2f0c, 0xa914)
        bridge_emit(*new_window_call(visible=0x00ff, behind=0, go_away=0x00ff, callable_trap=True),
                    0x285f, 0x200c)
        bridge_fail(0x6700)
        bridge_emit(0x0c2c, 0, 110); bridge_fail()
        bridge_emit(0x0c2c, 0, 112); bridge_fail()
        bridge_emit(0x2f0c, 0xa915, 0x0c2c, 1, 110); bridge_fail()
        bridge_emit(0x2f0c, 0xa914, 0xa9f4)
        bridge_failure = len(bridge_words)
        bridge_emit(0xafff)
        for at in bridge_failures:
            bridge_words[at + 1] = (bridge_failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bridge_words), *bridge_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "800", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == 0, result.stderr

        bridge_words = new_window_setup[:]
        bridge_failures = []
        bridge_emit(*new_window_call(), 0x285f,
                    0x23fc, 30, 140, 0x0010, 0x1000,
                    0x23fc, 130, 340, 0x0010, 0x1004,
                    *new_window_call(), 0x245f,
                    0x23fc, 30, 240, 0x0010, 0x1000,
                    0x23fc, 130, 440, 0x0010, 0x1004,
                    *new_window_call(), 0x265f,
                    0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1560,
                    0x2f08, 0x3f3c, 50, 0x3f3c, 40,
                    0x3f3c, 300, 0x3f3c, 60, 0xa8de,
                    0x23fc, 0xffff, 0, 0x0010, 0x1540,
                    0x33fc, 0, 0x0010, 0x1544)

        def paint_point(register, h, expected):
            bridge_emit(0x558f, 0x2f3c, 50, h, 0x2f28 | register, 122,
                        0xa8e8, 0x101f, 0x0c00, expected)
            bridge_fail()

        for callable_trap in (False, True):
            for register, h, left in ((4, 80, 40), (2, 180, 140), (3, 260, 240)):
                bridge_emit(0x2f08 | register, 0xa922, 0x2f08 | register, 0xa923,
                            0x2f08 | register, 0xa873,
                            0x3f3c, left, 0x3f3c, 30, 0xa878,
                            0x3f3c, h, 0x3f3c, 50,
                            0x4879, 0x0010, 0x1540, 0xaa16)
            bridge_emit(0x4879, 0x0010, 0x1570, 0xa874)
            if callable_trap:
                bridge_emit(0x303c, 0xa90d, 0xa746)
            bridge_emit(0x2f0a, 0x2f39, 0x0010, 0x1560,
                        0x4e90 if callable_trap else 0xa90d)
            bridge_emit(0x4879, 0x0010, 0x1574, 0xa874,
                        0x2039, 0x0010, 0x1574, 0xb0b9, 0x0010, 0x1570)
            bridge_fail()
            for register, h, expected in ((4, 80, 1), (4, 180, 0),
                                          (2, 180, 1), (2, 260, 0), (3, 260, 0)):
                paint_point(register, h, expected)
            for register, h in ((4, 80), (2, 180), (3, 260)):
                bridge_emit(0x2f08 | register, 0xa873,
                            0x3f3c, h, 0x3f3c, 50,
                            0x4879, 0x0010, 0x1550, 0xaa17,
                            0x0c79, 0xffff, 0x0010, 0x1550)
                bridge_fail()
                bridge_emit(0x0c79, 0, 0x0010, 0x1552)
                bridge_fail()
        for register in (4, 2, 3):
            bridge_emit(0x2f08 | register, 0xa922, 0x2f08 | register, 0xa923)
        bridge_emit(0x2f0a, 0xa916, 0x2f0a, 0x2f39, 0x0010, 0x1560, 0xa90d)
        for register, h, expected in ((4, 80, 1), (4, 180, 1),
                                      (2, 180, 0), (3, 260, 0)):
            paint_point(register, h, expected)
        bridge_emit(0xa9f4)
        bridge_failure = len(bridge_words)
        bridge_emit(0xafff)
        for at in bridge_failures:
            bridge_words[at + 1] = (bridge_failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bridge_words), *bridge_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == 0, result.stderr

        for words, message in (
                (new_window_setup + new_window_call(storage=1), "invalid or unsupported 68k caller window storage"),
                (new_window_setup + new_window_call(behind=0x101020), "requires a valid insertion point"),
                (new_window_setup + new_window_call(rect=1), "invalid 68k NewCWindow bounds or title"),
                (new_window_setup + new_window_call(title=0), "invalid 68k NewCWindow bounds or title"),
                (new_window_setup + [0x42a7, 0x4267, 0xa91c],
                 "invalid 68k HiliteWindow stack or window"),
                (new_window_setup + [0x2e7c, 0, 1, 0xa91c],
                 "invalid 68k HiliteWindow stack or window"),
                (new_window_setup + [0x42a7, 0xa920],
                 "invalid 68k BringToFront window"),
                (new_window_setup + [0x42a7, 0xaa48],
                 "invalid 68k GetCWMgrPort destination or uninitialized manager"),
                (new_window_setup + [0x4879, 0x0010, 0x100c, 0xaa48,
                                     0x2f39, 0x0010, 0x100c, 0xaa02],
                 "cannot close the 68k Window Manager color port"),
                (new_window_setup + [0x4879, 0x0010, 0x100c, 0xaa48,
                                     0x2f39, 0x0010, 0x100c, 0xa87d],
                 "cannot close the 68k Window Manager color port"),
                (new_window_setup + [0x2e7c, 0, 1, 0xa920],
                 "invalid 68k BringToFront stack or window state"),
                (new_window_setup + new_window_call() + [0x42a7, 0xa91a],
                 "invalid 68k window title string"),
                (new_window_setup + [0x42a7, 0x4879, 0x0010, 0x1010, 0xa91a],
                 "invalid 68k window title stack or window"),
                (new_window_setup + [0x33fc, 130, 0x0010, 0x1000] + new_window_call(),
                 "invalid 68k color window bounds")):
            words += [0xa9f4]
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(words), *words)))
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == 126 and message in result.stderr, result.stderr

        window_words = [0x203c, 0x7164, 0x2020, 0xa1ad,
                        0x2008, 0x0c80, 0, 0x0220]
        gestalt_check = len(window_words)
        window_words += [0x6600, 0]
        window_words += [0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912] + window_call
        window_words += [0x201f, 0x2040, 0x2840, 0x0ca8, 0x1122, 0x3344, 0x0098]
        initial_refcon_check = len(window_words)
        window_words += [0x6600, 0, 0x598f, 0x2f0c, 0xa917,
                         0x201f, 0x0c80, 0x1122, 0x3344]
        initial_get_check = len(window_words)
        window_words += [0x6600, 0, 0x2f0c, 0x2f3c, 0x5566, 0x7788, 0xa918,
                         0x0ca8, 0x5566, 0x7788, 0x0098]
        changed_refcon_check = len(window_words)
        window_words += [0x6600, 0, 0x303c, 0xa917, 0xa746, 0x2648,
                         0x598f, 0x2f0c, 0x4e93, 0x201f, 0x0c80, 0x5566, 0x7788]
        changed_get_check = len(window_words)
        window_words += [0x6600, 0, 0x297c, 0xdead, 0xbeef, 0x0098,
                         0x598f, 0x2f0c, 0xa917, 0x201f, 0x0c80, 0xdead, 0xbeef]
        direct_edit_check = len(window_words)
        window_words += [0x6600, 0, 0x2f0c, 0xa915, 0x598f, 0xa924,
                         0x201f, 0x2f00, 0xa915, 0x2f00, 0xa916, 0xa9f4]
        window_failure = len(window_words)
        window_words += [0xafff]
        window_words[gestalt_check + 1] = (window_failure - gestalt_check - 1) * 2
        window_words[initial_refcon_check + 1] = (window_failure - initial_refcon_check - 1) * 2
        window_words[initial_get_check + 1] = (window_failure - initial_get_check - 1) * 2
        window_words[changed_refcon_check + 1] = (window_failure - changed_refcon_check - 1) * 2
        window_words[changed_get_check + 1] = (window_failure - changed_get_check - 1) * 2
        window_words[direct_edit_check + 1] = (window_failure - direct_edit_check - 1) * 2
        window_wind = struct.pack(">hhhhHBBBBiB", 0, 0, 384, 512, 4, 0, 0, 0, 0,
                                  0x11223344, 0)
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(window_words),
                                                             *window_words),
                                     windows=[(129, window_wind, 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            window = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert window.returncode == 0, window.stderr

        update_words = []
        update_failures = []

        def update_emit(*words):
            update_words.extend(words)

        def update_equal():
            update_failures.append(len(update_words))
            update_emit(0x6600, 0)

        def update_event(expected, trap=0xa970, mask=0x40):
            update_emit(0x558f, 0x3f3c, mask, 0x4879, 0x0010, 0x1800, trap,
                        0x101f, 0x0c00, expected)
            update_equal()
            if expected:
                update_emit(0x0c79, 6, 0x0010, 0x1800); update_equal()
                update_emit(0x2039, 0x0010, 0x1802, 0xb08c); update_equal()

        def update_point(handle_offset, x, y, expected):
            update_emit(0x558f, 0x2f3c, y, x, 0x2f2c, handle_offset,
                        0xa8e8, 0x101f, 0x0c00, expected)
            update_equal()

        update_emit(0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, *window_call,
                    0x285f, 0x2f0c, 0xa873)
        update_event(1, 0xa971)
        update_event(1)
        update_event(1)
        update_event(0, mask=0x02)
        update_emit(0x2f0c, 0xa922)
        update_event(0)
        update_emit(0x2f0c, 0xa923)
        # Two disjoint areas remain a complex region; validation removes one.
        update_emit(0x23fc, 20, 10, 0x0010, 0x1510,
                    0x23fc, 30, 20, 0x0010, 0x1514,
                    0x4879, 0x0010, 0x1510, 0xa928,
                    0x23fc, 40, 30, 0x0010, 0x1520,
                    0x23fc, 50, 40, 0x0010, 0x1524,
                    0x598f, 0xa8d8, 0x265f,
                    0x2f0b, 0x4879, 0x0010, 0x1520, 0xa8df,
                    0x2f0b, 0xa927)
        update_point(122, 15, 25, 1)
        update_point(122, 35, 45, 1)
        update_point(122, 25, 35, 0)
        update_emit(0x2f0b, 0xa929)
        update_point(122, 35, 45, 0)
        update_emit(0x23fc, 0, 0, 0x0010, 0x1530,
                    0x23fc, 60, 50, 0x0010, 0x1534,
                    0x23fc, 0xffff, 0xffff, 0x0010, 0x1540,
                    0x33fc, 0xffff, 0x0010, 0x1544,
                    0x4879, 0x0010, 0x1540, 0xaa14,
                    0x4879, 0x0010, 0x1530, 0xa8a2,
                    0x4879, 0x0010, 0x1520, 0xa928,
                    0x2f0c, 0xa922,
                    0x23fc, 0xffff, 0, 0x0010, 0x1540,
                    0x33fc, 0, 0x0010, 0x1544,
                    0x4879, 0x0010, 0x1540, 0xaa14,
                    0x4879, 0x0010, 0x1530, 0xa8a2,
                    0x3f3c, 15, 0x3f3c, 25, 0x4879, 0x0010, 0x1550, 0xaa17,
                    0x0c79, 0, 0x0010, 0x1552)
        update_equal()
        update_emit(0x3f3c, 25, 0x3f3c, 35, 0x4879, 0x0010, 0x1550, 0xaa17,
                    0x0c79, 0xffff, 0x0010, 0x1552)
        update_equal()
        update_point(24, 15, 25, 1)
        update_point(24, 35, 45, 1)
        update_point(24, 25, 35, 0)
        update_point(24, 15, 15, 0)
        update_event(0)
        # Invalidations made during drawing survive EndUpdate.
        update_emit(0x4879, 0x0010, 0x1510, 0xa928,
                    0x3f3c, 5, 0x3f3c, 7, 0xa878,
                    0x2f0c, 0xa923)
        update_point(24, 12, 27, 1)
        update_point(24, 25, 35, 1)
        update_event(1)
        update_emit(0x2f0c, 0xa922)
        update_point(24, 20, 32, 1)
        update_point(24, 35, 35, 0)
        update_emit(0x2f0c, 0xa923, 0x2f0b, 0xa8d9,
                    0x2f0c, 0xa916)
        update_event(0)
        update_emit(0x2f0c, 0xa915)
        update_event(1)
        update_emit(0x2f0c, 0xa922, 0x2f0c, 0xa923)
        update_event(0)
        # PaintBehind starts at the specified window, clips desktop damage
        # around it, and marks only repainted window content for updating.
        update_emit(0x3f3c, 0, 0x3f3c, 0, 0xa878,
                    0x598f, 0xa8d8, 0x265f,
                    0x2f0b, 0x3f3c, 500, 0x3f3c, 30,
                    0x3f3c, 516, 0x3f3c, 32, 0xa8de,
                    0x23fc, 0xffff, 0, 0x0010, 0x1540,
                    0x33fc, 0, 0x0010, 0x1544)
        for x in (499, 500):
            update_emit(0x3f3c, x, 0x3f3c, 30, 0x4879, 0x0010, 0x1540, 0xaa16)
        for save_update, paint_white, callable_trap in (
                (0, 0, False), (0xffff, 0, True),
                (0, 0xffff, True), (0xffff, 0xffff, False),
                (1, 0xffff, False)):
            update_emit(0x3f3c, 500, 0x3f3c, 30,
                        0x4879, 0x0010, 0x1540, 0xaa16,
                        0x31fc, save_update, 0x09da,
                        0x31fc, paint_white, 0x09dc)
            if callable_trap:
                update_emit(0x303c, 0xa90c, 0xa746, 0x2048,
                            0x2f0c, 0x2f0b, 0x4e90)
            else:
                update_emit(0x2f0c, 0x2f0b, 0xa90c)
            update_emit(0x0c78, save_update, 0x09da); update_equal()
            update_emit(0x0c78, paint_white, 0x09dc); update_equal()
            update_emit(0x206d, 0xffc0, 0xb1f8, 0x09de); update_equal()
            update_emit(0x2f0c, 0xa873,
                        0x3f3c, 500, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
                        0x0c79, 0xffff, 0x0010, 0x1550)
            update_equal()
            update_emit(0x0c79, 0xffff if paint_white else 0, 0x0010, 0x1552)
            update_equal()
            update_emit(0x3f3c, 499, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
                        0x0c79, 0, 0x0010, 0x1552)
            update_equal()
            update_point(122, 500, 30, int(bool(save_update & 0xff00)))
            update_point(122, 499, 30, 0)
            update_emit(0x2f0c, 0xa922, 0x2f0c, 0xa923)
        update_emit(0x3f3c, 500, 0x3f3c, 30,
                    0x4879, 0x0010, 0x1540, 0xaa16)
        update_emit(0x42a7, 0x2f0b, 0xa90d,
                    0x3f3c, 500, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
                    0x0c79, 0, 0x0010, 0x1552)
        update_equal()
        update_event(0)
        update_emit(0x303c, 0xa90d, 0xa746, 0x2048, 0x2f0c, 0x2f0b, 0x4e90,
                    0x3f3c, 500, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
                    0x0c79, 0, 0x0010, 0x1552)
        update_equal()
        update_emit(0x3f3c, 499, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
                    0x0c79, 0, 0x0010, 0x1552)
        update_equal()
        update_point(122, 500, 30, 1)
        update_point(122, 499, 30, 0)
        update_point(122, 514, 30, 0)
        update_emit(0x2f0c, 0xa922, 0x2f0c, 0xa923, 0x2f0c, 0xa916,
                    0x2f0c, 0x2f0b, 0xa90d,
                    0x3f3c, 500, 0x3f3c, 30, 0x4879, 0x0010, 0x1550, 0xaa17,
                    0x0c79, 0, 0x0010, 0x1552)
        update_equal()
        update_point(122, 500, 30, 0)
        update_emit(0x2f0c, 0xa915, 0x2f0c, 0xa922, 0x2f0c, 0xa923, 0x2f0b, 0xa8d9)
        update_event(0)
        # Pending damage follows a moved window; resizing invalidates exposed content.
        update_emit(0x4879, 0x0010, 0x1510, 0xa928,
                    0x2f0c, 0x3f3c, 20, 0x3f3c, 30, 0x3f3c, 0, 0xa91b)
        update_point(122, 30, 50, 1)
        update_point(122, 10, 10, 0)
        update_emit(0x2f0c, 0xa922, 0x2f0c, 0xa923)
        update_event(0)
        update_emit(0x2f0c, 0x3f3c, 520, 0x3f3c, 400, 0x3f3c, 0x0100, 0xa91d)
        update_point(122, 535, 40, 1)
        update_point(122, 25, 35, 0)
        update_event(1)
        update_emit(0xa9f4)
        for at in update_failures:
            update_words[at + 1] = (len(update_words) - at - 1) * 2
            update_emit(0xafff)
        visible_wind = struct.pack(">hhhhHBBBBiB", 0, 0, 384, 512, 4, 1, 0, 0, 0,
                                   0x11223344, 0)
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(update_words),
                                                             *update_words),
                                     windows=[(129, visible_wind, 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "2500", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == 0, (result.stderr, update_failures)
        setup = [0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, *window_call, 0x285f]
        for suffix, message in (
                ([0x2f0c, 0xa923], "unbalanced 68k EndUpdate"),
                ([0x2f0c, 0xa922, 0x2f0c, 0xa922], "unbalanced 68k BeginUpdate"),
                ([0x2f0c, 0xa922, 0x2f0c, 0xa916],
                 "cannot change 68k window visibility during BeginUpdate")):
            words = setup + suffix
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(words), *words),
                                         windows=[(129, visible_wind, 0)]))
            result = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "200", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert result.returncode == 126 and message in result.stderr, result.stderr

        menu_words = [0x486d, 0xffc0, 0xa86e, 0xa8fe, 0xa912, 0xa930,
                      0x598f, 0x3f3c, 128, 0xa9c0, 0xa93c, 0xa937]
        event_loop = len(menu_words)
        menu_words += [0x558f, 0x3f3c, 2, 0x4879, 0x0010, 0x1800, 0xa970,
                       0x301f, 0x4a40]
        branch_loop = len(menu_words)
        menu_words += [0x6700, (event_loop - branch_loop - 1) * 2 & 0xffff]
        menu_words += [0x558f, 0x2f39, 0x0010, 0x180a, 0x4879, 0x0010, 0x1900,
                       0xa92c, 0x301f, 0x0c40, 1]
        check_part = len(menu_words)
        menu_words += [0x6600, 0, 0x598f, 0x2f39, 0x0010, 0x180a, 0xa93d,
                       0x201f, 0x0c80, 5, 1]
        check_selection = len(menu_words)
        menu_words += [0x6600, 0, 0x3f3c, 0, 0xa938, 0xa9f4]
        menu_failure = len(menu_words)
        menu_words += [0xafff]
        for at in (check_part, check_selection):
            menu_words[at + 1] = (menu_failure - at - 1) * 2
        menu = bytes([0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff,
                      4, *b"File", 4, *b"Open", 0, ord("O"), 0, 0, 0])
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(menu_words), *menu_words),
                                     menus=[(128, menu, 0)],
                                     menu_bars=[(128, struct.pack(">HH", 1, 128), 0)]))
        before = os.path.join(directory, "menu-before.raw")
        during = os.path.join(directory, "menu-during.raw")
        menu_env = env.copy()
        menu_env.update(COCAINE_CLASSIC_PRESENT="1", COCAINE_DISPLAY="640x480",
                        COCAINE_SCRIPT="wait 4; shot " + before +
                        "; down 16 10; wait 2; shot " + during +
                        "; dragto 16 28; wait 1; up 16 28")
        selected = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000000000", program],
                                  env=menu_env, capture_output=True, text=True, timeout=60)
        assert selected.returncode == 0, selected.stderr
        assert os.path.isfile(before) and os.path.isfile(during), selected.stderr
        with open(before, "rb") as image:
            before_pixels = image.read()
        with open(during, "rb") as image:
            during_pixels = image.read()
        assert len(before_pixels) == len(during_pixels) == 640 * 480 * 4
        changed = [(x, y) for y in range(480) for x in range(640)
                   if before_pixels[(y * 640 + x) * 4:(y * 640 + x + 1) * 4] !=
                   during_pixels[(y * 640 + x) * 4:(y * 640 + x + 1) * 4]]
        assert any(10 <= x < 100 and 20 <= y < 38 for x, y in changed), (
            selected.stderr, len(changed), changed[:20])
        disabled_menu = bytearray(menu)
        disabled_menu[13] &= ~2
        edit_menu = bytes([0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff,
                           4, *b"Edit", 4, *b"Copy", 0, ord("C"), 0, 0, 0])
        for menus, bar, expected, script in (
                ([(128, disabled_menu, 0)], struct.pack(">HH", 1, 128), (0, 0),
                 "wait 4; drag 16 10 16 28 3 100"),
                ([(128, menu, 0), (129, edit_menu, 0)], struct.pack(">HHH", 2, 128, 129),
                 (6, 1), "wait 4; down 16 10; wait 1; dragto 55 10; wait 1; "
                         "dragto 55 28; wait 1; up 55 28")):
            words = menu_words.copy()
            words[check_selection - 2:check_selection] = expected
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(words), *words),
                                         menus=menus, menu_bars=[(128, bar, 0)]))
            menu_env["COCAINE_SCRIPT"] = script
            selected = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000000000", program],
                                      env=menu_env, capture_output=True, text=True, timeout=60)
            assert selected.returncode == 0, selected.stderr

        cursor_words = [0x486d, 0xffc0, 0xa86e, 0xa850,
                        0x598f, 0x3f3c, 128, 0xaa1b, 0x265f, 0x2f0b, 0xaa1c,
                        0xa852, 0xa852]
        for operation in (0xa853, 0xa853, 0xa9f4):
            event_loop = len(cursor_words)
            cursor_words += [0x558f, 0x3f3c, 8, 0x4879, 0x0010, 0x1800, 0xa970,
                             0x301f, 0x4a40]
            branch_loop = len(cursor_words)
            cursor_words += [0x6700, (event_loop - branch_loop - 1) * 2 & 0xffff, operation]
        color_cursor = bytearray(242)
        struct.pack_into(">HII", color_cursor, 0, 0x8001, 96, 146)
        color_cursor[52] = 0xc0
        struct.pack_into(">HH", color_cursor, 84, 3, 4)
        struct.pack_into(">H", color_cursor, 100, 0x8004)
        struct.pack_into(">HH", color_cursor, 106, 16, 16)
        struct.pack_into(">HHH", color_cursor, 128, 2, 1, 2)
        struct.pack_into(">I", color_cursor, 138, 210)
        color_cursor[146] = 0x60
        struct.pack_into(">H", color_cursor, 216, 2)
        struct.pack_into(">HH", color_cursor, 226, 1, 0xffff)
        struct.pack_into(">H", color_cursor, 234, 2)
        struct.pack_into(">H", color_cursor, 238, 0xffff)
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(cursor_words),
                                                             *cursor_words),
                                     color_cursors=[(128, color_cursor, 0)]))
        first = os.path.join(directory, "cursor-first.raw")
        second = os.path.join(directory, "cursor-second.raw")
        cursor_env = env.copy()
        cursor_env.update(COCAINE_CLASSIC_PRESENT="1", COCAINE_DISPLAY="640x480",
                          COCAINE_SCRIPT="wait 4; key 0 97; wait 1; shot " + first +
                          "; wait 3; key 0 97; wait 1; shot " + second +
                          "; wait 3; key 0 97")
        temporary = subprocess.check_output(["getconf", "DARWIN_USER_TEMP_DIR"], text=True).strip()
        with tempfile.TemporaryFile(mode="w+t") as output:
            child = subprocess.Popen([exe, "--sysroot", sysroot, "--max-insns", "1000000000", program],
                                     env=cursor_env, stdout=output, stderr=output)
            try:
                control = None
                deadline = time.monotonic() + 40
                for marker, hidden in ((first, True), (second, False)):
                    while not os.path.exists(marker) and child.poll() is None and time.monotonic() < deadline:
                        time.sleep(0.1)
                    output.flush()
                    assert os.path.exists(marker), ("cursor test did not reach " + marker + "\n" +
                                                     os.pread(output.fileno(), 65536, 0).decode(errors="replace"))
                    if control is None:
                        matches = glob.glob(os.path.join(temporary, "cocaine.session.%d.*" % child.pid,
                                                         "gl-pacing"))
                        assert len(matches) == 1, matches
                        control = matches[0]
                    with open(control, "rb") as state:
                        value, generation, hotspot = struct.unpack("=III", state.read(12))
                        rgba = state.read(1024)
                    assert bool(value & 2) == hidden, (marker, value)
                    assert generation & 0x80000000 and not generation & 1, generation
                    assert hotspot == (3 << 16 | 4), hotspot
                    assert rgba[:12] == bytes([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 0, 0]), rgba[:12]
                assert child.wait(timeout=15) == 0
            finally:
                if child.poll() is None:
                    child.terminate()
                    child.wait(timeout=10)

        blue_words = color_words.copy()
        blue_words[4] = blue_words[24] = 0
        blue_words[9] = blue_words[34] = 0xffff
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(blue_words),
                                                             *blue_words)))
        blue = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                              env=env, capture_output=True, text=True, timeout=180)
        assert blue.returncode == 0, blue.stderr

        device_words = []
        failures = []

        def emit(*values):
            device_words.extend(values)

        def require_equal():
            failures.append(len(device_words))
            emit(0x6600, 0)

        emit(0x486d, 0xffc0, 0xa86e)       # InitGraf
        emit(0x598f, 0xaa2a, 0x205f)       # GetMainDevice -> a0
        emit(0x2648)                        # save handle in a3
        emit(0x598f, 0xaa29, 0x205f, 0xb1cb); require_equal()
        emit(0x23fc, 0, 0, 0x0010, 0x1000, 0x23fc, 10, 10, 0x0010, 0x1004)
        emit(0x598f, 0x4879, 0x0010, 0x1000, 0xaa27, 0x205f, 0xb1cb); require_equal()
        emit(0x23fc, 30000, 30000, 0x0010, 0x1000,
             0x23fc, 30010, 30010, 0x0010, 0x1004)
        emit(0x303c, 0xaa27, 0xa746, 0x2448)  # callable GetMaxDevice
        emit(0x598f, 0x4879, 0x0010, 0x1000, 0x4e92, 0x205f, 0xb1cb); require_equal()
        emit(0x42b9, 0x0010, 0x1000, 0x42b9, 0x0010, 0x1004)
        emit(0x598f, 0x4879, 0x0010, 0x1000, 0xaa27, 0x205f, 0xb1cb); require_equal()
        emit(0x598f, 0x4878, 0x082a, 0xaa27, 0x205f, 0xb1cb); require_equal()
        emit(0x2f0b, 0xaa31, 0x598f, 0xaa32, 0x205f, 0xb1cb); require_equal()
        emit(0x2250)                        # dereference
        emit(0x0c69, 0xe801, 20); require_equal()
        emit(0x2429, 22, 0x2242, 0x2251)   # PixMap handle -> d2; dereference
        emit(0x0c69, 0x8280, 4); require_equal()
        emit(0x0c69, 8, 32); require_equal()
        emit(0x2069, 42, 0x2050)           # color table
        emit(0x0c68, 255, 6); require_equal()
        emit(0x0828, 15, 4)                 # table has device flag
        failures.append(len(device_words))
        emit(0x6700, 0)
        emit(0x558f, 0x2f0b, 0x3f3c, 15, 0xaa2c, 0x101f)
        emit(0x0c00, 1); require_equal()   # device is active
        emit(0x2f0b, 0x3f3c, 1, 0x1f3c, 1, 0xaa2d)
        emit(0x558f, 0x2f0b, 0x3f3c, 1, 0xaa2c, 0x101f, 0x0c00, 1); require_equal()
        emit(0x303c, 0xaa2d, 0xa746, 0x2448)
        emit(0x2f0b, 0x3f3c, 1, 0x1f3c, 0, 0x4e92)
        emit(0x558f, 0x2f0b, 0x3f3c, 1, 0xaa2c, 0x101f, 0x0c00, 0); require_equal()
        emit(0x703e, 0xa122, 0x2848, 0x2254, 0x337c, 0x4200, 20)
        emit(0x2f0c, 0x4267, 0x1f3c, 1, 0xaa2d, 0x2254, 0x0c69, 0x4201, 20); require_equal()
        emit(0x558f, 0x2f0c, 0x4267, 0xaa2c, 0x101f, 0x0c00, 1); require_equal()
        emit(0x2f0c, 0xaa31, 0x598f, 0xaa32, 0x205f, 0xb1cc); require_equal()
        emit(0x2f0b, 0xaa31)
        emit(0x204c, 0xa023)
        emit(0x2f04, 0x2253, 0x2269, 22, 0x2251, 0x2469, 42)
        emit(0x7008, 0xa122, 0x2848)
        for resolution, size, callable_trap in ((3, 1036, False), (4, 4620, True)):
            if callable_trap:
                emit(0x303c, 0xaa39, 0xa746, 0x2808)
            emit(0x2f0a, 0x2f0c, 0x3f3c, resolution)
            if callable_trap:
                emit(0x2044, 0x4e90)
            else:
                emit(0xaa39)
            emit(0x204c, 0xa025, 0x0c80, 0, size); require_equal()
            emit(0x2254, 0x0c69, resolution, 4); require_equal()
            emit(0x2252, 0x2011, 0x2254, 0xb091); require_equal()
        emit(0x204c, 0xa023, 0x281f)
        emit(0x2253, 0x2269, 22, 0x2251, 0x2069, 42, 0x2050)
        emit(0x598f, 0x2f0b, 0xaa2b, 0x201f, 0x4a80); require_equal()

        emit(0x2f00, 0x2f08, 0x2f0a)
        emit(0x2f3c, 0x1122, 0x3344)       # stack canary below Pascal results
        emit(0x303c, 0xaaa2, 0xa746, 0x2448)  # callable PaletteDispatch -> a2
        for depth, flags, supported, callable_trap in (
                (8, 1, True, False), (16, 1, False, False),
                (8, 0, False, False), (8, 1, True, True)):
            emit(0x3f3c, 0xdead, 0x2f0b, 0x3f3c, depth, 0x4267, 0x3f3c, flags,
                 0x203c, 0x1234, 0x0a14, 0x4e92 if callable_trap else 0xaaa2,
                 0x301f, 0x4a40)
            failures.append(len(device_words))
            emit(0x6700 if supported else 0x6600, 0)
        emit(0x201f, 0x0c80, 0x1122, 0x3344); require_equal()
        emit(0x245f, 0x205f, 0x201f)

        # A full-screen CGrafPort using the device's PixMap and rectangular regions.
        emit(0x49f9, 0x0010, 0x1100, 0x2b4c, 0xffc0, 0x2942, 2)
        emit(0x397c, 0xc000, 6, 0x397c, 480, 20, 0x397c, 640, 22)
        emit(0x23fc, 0x0010, 0x1210, 0x0010, 0x1200)
        emit(0x33fc, 10, 0x0010, 0x1210)
        emit(0x33fc, 480, 0x0010, 0x1216, 0x33fc, 640, 0x0010, 0x1218)
        emit(0x297c, 0x0010, 0x1200, 24, 0x297c, 0x0010, 0x1200, 28)
        emit(0x23fc, 0xffff, 0, 0x0010, 0x1000, 0x33fc, 0, 0x0010, 0x1004)
        emit(0x598f, 0x4879, 0x0010, 0x1000, 0xaa33, 0x201f)  # red index
        emit(0x2200, 0xe789, 0x43e8, 8, 0xd3c1)  # ColorSpec for the returned index
        emit(0x0c69, 0xffff, 2); require_equal()
        emit(0x0c69, 0, 4); require_equal()
        emit(0x0c69, 0, 6); require_equal()
        emit(0x3f3c, 3, 0x3f3c, 4, 0x4879, 0x0010, 0x1000, 0xaa16)
        emit(0x2242, 0x2251, 0x2451, 0xb02a, 2563); require_equal()
        # Write the blue index directly in 68k memory; GetCPixel must see it.
        emit(0x23fc, 0, 0, 0x0010, 0x1020, 0x33fc, 0xffff, 0x0010, 0x1024)
        emit(0x598f, 0x4879, 0x0010, 0x1020, 0xaa33, 0x201f)
        emit(0x2200, 0xe789, 0x43e8, 8, 0xd3c1)
        emit(0x0c69, 0, 2); require_equal()
        emit(0x0c69, 0, 4); require_equal()
        emit(0x0c69, 0xffff, 6); require_equal()
        emit(0x1540, 2563)
        emit(0x3f3c, 3, 0x3f3c, 4, 0x4879, 0x0010, 0x1030, 0xaa17)
        emit(0x0c79, 0, 0x0010, 0x1030); require_equal()
        emit(0x0c79, 0, 0x0010, 0x1032); require_equal()
        emit(0x0c79, 0xffff, 0x0010, 0x1034); require_equal()
        emit(0x2800)  # blue index
        emit(0x598f, 0x4879, 0x0010, 0x1000, 0xaa33, 0x201f, 0x2600)  # red index
        emit(0x4879, 0x0010, 0x1000, 0xaa14)  # RGBForeColor red
        emit(0x4879, 0x0010, 0x1020, 0xaa15)  # RGBBackColor blue
        emit(0x0c6c, 0xffff, 36); require_equal()
        emit(0x0c6c, 0xffff, 46); require_equal()
        emit(0xb6ac, 80); require_equal()
        emit(0xb8ac, 84); require_equal()
        emit(0x4879, 0x0010, 0x1030, 0xaa19)  # GetForeColor
        emit(0x0c79, 0xffff, 0x0010, 0x1030); require_equal()
        emit(0x558f, 0x4879, 0x0010, 0x1030, 0xaa36, 0x301f)
        emit(0x0c40, 1); require_equal()
        emit(0x4879, 0x0010, 0x1030, 0xaa35)  # InvertColor
        emit(0x0c79, 0, 0x0010, 0x1030); require_equal()
        emit(0x0c79, 0xffff, 0x0010, 0x1032); require_equal()
        emit(0x0c79, 0xffff, 0x0010, 0x1034); require_equal()
        emit(0x4879, 0x0010, 0x1030, 0xaa1a)  # GetBackColor
        emit(0x0c79, 0, 0x0010, 0x1030); require_equal()
        emit(0x0c79, 0xffff, 0x0010, 0x1034); require_equal()
        emit(0x23fc, 0x1234, 0x5678, 0x0010, 0x1030, 0x33fc, 0x9abc, 0x0010, 0x1034)
        emit(0x558f, 0x4879, 0x0010, 0x1030, 0xaa36, 0x301f)
        emit(0x0c40, 0); require_equal()
        emit(0x23fc, 0x0010, 0x1060, 0x0010, 0x1040)
        emit(0x33fc, 2, 0x0010, 0x1044, 0x42b9, 0x0010, 0x1046)
        emit(0x33fc, 1, 0x0010, 0x104a, 0x33fc, 8, 0x0010, 0x104c)
        emit(0x33fc, 0x8000, 0x0010, 0x1060)
        emit(0x42b9, 0x0010, 0x1070, 0x23fc, 1, 8, 0x0010, 0x1074)
        emit(0x23fc, 5, 6, 0x0010, 0x1080, 0x23fc, 6, 14, 0x0010, 0x1084)
        emit(0x4879, 0x0010, 0x1040, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1070, 0x4879, 0x0010, 0x1080)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)  # CopyBits
        emit(0xb62a, 3206); require_equal()
        emit(0xb82a, 3207); require_equal()
        emit(0xb82a, 2563); require_equal()  # previous direct pixel survived
        emit(0x23fc, 6, 10, 0x0010, 0x1080, 0x23fc, 8, 26, 0x0010, 0x1084)
        emit(0x303c, 0xa8ec, 0xa746, 0x2648)  # callable CopyBits
        emit(0x4879, 0x0010, 0x1040, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1070, 0x4879, 0x0010, 0x1080)
        emit(0x3f3c, 0, 0x42a7, 0x4e93)
        emit(0xb62a, 3850); require_equal()
        emit(0xb62a, 3851); require_equal()
        emit(0xb82a, 3852); require_equal()
        # An 8-bit source PixMap using the screen's color table.
        emit(0x23fc, 0x0010, 0x1400, 0x0010, 0x1300)
        emit(0x33fc, 0x8002, 0x0010, 0x1304)
        emit(0x42b9, 0x0010, 0x1306, 0x23fc, 1, 2, 0x0010, 0x130a)
        emit(0x33fc, 8, 0x0010, 0x1320, 0x33fc, 1, 0x0010, 0x1322)
        emit(0x33fc, 8, 0x0010, 0x1324)
        emit(0x2242, 0x2251, 0x2029, 42, 0x23c0, 0x0010, 0x132a)
        emit(0x13c3, 0x0010, 0x1400, 0x13c4, 0x0010, 0x1401)
        emit(0x42b9, 0x0010, 0x1410, 0x23fc, 1, 2, 0x0010, 0x1414)
        emit(0x23fc, 10, 10, 0x0010, 0x1420, 0x23fc, 11, 12, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 6410); require_equal()
        emit(0xb82a, 6411); require_equal()
        emit(0xb82a, 2563); require_equal()
        emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        emit(0x0c79, 0xffff, 0x0010, 0x1030); require_equal()
        emit(0x0c79, 0, 0x0010, 0x1032); require_equal()
        emit(0x0c79, 0, 0x0010, 0x1034); require_equal()
        # Empty or inverted source and destination rectangles leave pixels unchanged.
        for src, dst, callable_trap in [
            ((0, 5, 1, 2), (10, 10, 11, 12), False),
            ((0, 0, 0, 2), (10, 10, 11, 12), True),
            ((0, 0, 1, 2), (10, 12, 11, 10), False),
            ((0, 0, 1, 2), (10, 10, 10, 12), True),
        ]:
            for address, rect in ((0x1410, src), (0x1420, dst)):
                emit(0x23fc, rect[0], rect[1], 0x0010, address,
                     0x23fc, rect[2], rect[3], 0x0010, address + 4)
            if callable_trap:
                emit(0x303c, 0xa8ec, 0xa746, 0x2648)
            emit(0x4879, 0x0010, 0x1300, 0x486c, 2,
                 0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420,
                 0x3f3c, 0, 0x42a7, 0x4e93 if callable_trap else 0xa8ec)
            emit(0xb62a, 6410); require_equal()
            emit(0xb82a, 6411); require_equal()
        # Overlapping screen copies must retain the original source pixels.
        emit(0x23ca, 0x0010, 0x1300, 0x33fc, 0x8280, 0x0010, 0x1304)
        emit(0x23fc, 480, 640, 0x0010, 0x130a)
        emit(0x23fc, 10, 10, 0x0010, 0x1410, 0x23fc, 11, 12, 0x0010, 0x1414)
        emit(0x23fc, 10, 11, 0x0010, 0x1420, 0x23fc, 11, 13, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 6411); require_equal()
        emit(0xb82a, 6412); require_equal()
        # A destination partly offscreen must clip to the visible pixels.
        emit(0x23fc, 0x0010, 0x1400, 0x0010, 0x1300)
        emit(0x33fc, 0x8002, 0x0010, 0x1304, 0x23fc, 1, 2, 0x0010, 0x130a)
        emit(0x42b9, 0x0010, 0x1410, 0x23fc, 1, 2, 0x0010, 0x1414)
        emit(0x23fc, 11, 0xffff, 0x0010, 0x1420, 0x23fc, 12, 1, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb82a, 7040); require_equal()
        # Scale the indexed source in both axes.
        emit(0x23fc, 12, 20, 0x0010, 0x1420, 0x23fc, 14, 24, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 7700); require_equal()
        emit(0xb62a, 7701); require_equal()
        emit(0xb82a, 7702); require_equal()
        emit(0xb82a, 7703); require_equal()
        emit(0xb62a, 8340); require_equal()
        emit(0xb82a, 8342); require_equal()
        # Leopard samples a 2-pixel source as red, red, blue at width 3,
        # and chooses the second source pixel when shrinking to width 1.
        emit(0x23fc, 16, 20, 0x0010, 0x1420, 0x23fc, 17, 23, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 10260); require_equal()
        emit(0xb62a, 10261); require_equal()
        emit(0xb82a, 10262); require_equal()
        emit(0x23fc, 17, 20, 0x0010, 0x1420, 0x23fc, 18, 21, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb82a, 10900); require_equal()
        # Boolean transfer modes are delegated to Leopard with neutral colors.
        emit(0x70aa, 0x1540, 12820, 0x7055, 0x13c0, 0x0010, 0x1400)
        emit(0x23fc, 1, 1, 0x0010, 0x1414)
        emit(0x23fc, 20, 20, 0x0010, 0x1420, 0x23fc, 21, 21, 0x0010, 0x1424)
        for expected in (0xff, 0xaa):
            emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
            emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 2, 0x42a7, 0xa8ec)
            emit(0x0c2a, expected, 12820); require_equal()
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 4, 0x42a7, 0xa8ec)
        emit(0x0c2a, 130, 12820); require_equal()
        emit(0x13c3, 0x0010, 0x1400, 0x23fc, 1, 2, 0x0010, 0x1414)
        # A rectangular mask intersects the destination without changing scaling.
        emit(0x1544, 11540, 0x1544, 11541, 0x1544, 11542)
        emit(0x23fc, 0x0010, 0x1550, 0x0010, 0x1540, 0x33fc, 10, 0x0010, 0x1550)
        emit(0x23fc, 18, 21, 0x0010, 0x1552, 0x23fc, 19, 22, 0x0010, 0x1556)
        emit(0x23fc, 18, 20, 0x0010, 0x1420, 0x23fc, 19, 23, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x4879, 0x0010, 0x1540, 0xa8ec)
        emit(0xb82a, 11540); require_equal()
        emit(0xb62a, 11541); require_equal()
        emit(0xb82a, 11542); require_equal()
        # A two-entry source color table is translated into the screen palette.
        emit(0x23fc, 0x0010, 0x2000, 0x0010, 0x1380)
        emit(0x23fc, 0x0010, 0x1380, 0x0010, 0x132a)
        emit(0x42b9, 0x0010, 0x2000, 0x23fc, 0, 1, 0x0010, 0x2004)
        emit(0x33fc, 0, 0x0010, 0x2008, 0x23fc, 0xffff, 0, 0x0010, 0x200a)
        emit(0x33fc, 0, 0x0010, 0x200e, 0x33fc, 1, 0x0010, 0x2010)
        emit(0x42b9, 0x0010, 0x2012, 0x33fc, 0xffff, 0x0010, 0x2016)
        emit(0x33fc, 1, 0x0010, 0x1400)
        emit(0x23fc, 19, 20, 0x0010, 0x1420, 0x23fc, 20, 22, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 12180); require_equal()
        emit(0xb82a, 12181); require_equal()
        emit(0x42b9, 0x0010, 0x200a, 0x33fc, 0xffff, 0x0010, 0x200e)
        emit(0x23fc, 0xffff, 0, 0x0010, 0x2012, 0x33fc, 0, 0x0010, 0x2016)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb82a, 12180); require_equal()
        emit(0xb62a, 12181); require_equal()
        # Packed indexed PixMaps retain their source depth and color table.
        for depth, packed in ((1, 0x4000), (2, 0x1000), (4, 0x0100)):
            emit(0x33fc, depth, 0x0010, 0x1320, 0x33fc, depth, 0x0010, 0x1324)
            emit(0x33fc, packed, 0x0010, 0x1400)
            emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
            emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
            emit(0xb82a, 12180); require_equal()
            emit(0xb62a, 12181); require_equal()
        # Direct 16-bit RGB555 and 32-bit xRGB convert to the screen palette.
        emit(0x33fc, 16, 0x0010, 0x131e, 0x33fc, 3, 0x0010, 0x1322)
        for depth, component, pixels in ((16, 5, (0x7c00, 0x001f)),
                                          (32, 8, (0x00ff, 0, 0, 0x00ff))):
            emit(0x33fc, 0x8000 | (depth // 4), 0x0010, 0x1304)
            emit(0x33fc, depth, 0x0010, 0x1320, 0x33fc, component, 0x0010, 0x1324)
            for i, word in enumerate(pixels):
                emit(0x33fc, word, 0x0010, 0x1400 + 2 * i)
            emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
            emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
            emit(0xb62a, 12180); require_equal()
            emit(0xb82a, 12181); require_equal()
        emit(0x33fc, 0x8002, 0x0010, 0x1304, 0x33fc, 0, 0x0010, 0x131e)
        emit(0x33fc, 8, 0x0010, 0x1320, 0x33fc, 1, 0x0010, 0x1322)
        emit(0x33fc, 8, 0x0010, 0x1324)
        emit(0x2242, 0x2251, 0x2029, 42, 0x23c0, 0x0010, 0x132a)
        emit(0x13c3, 0x0010, 0x1400, 0x13c4, 0x0010, 0x1401)
        # Clipping a scaled destination must preserve its source mapping.
        emit(0x23fc, 14, 0xffff, 0x0010, 0x1420, 0x23fc, 15, 3, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 8960); require_equal()
        emit(0xb82a, 8961); require_equal()
        emit(0xb82a, 8962); require_equal()
        # Scaled overlapping screen copies must read the original pixels.
        emit(0x23ca, 0x0010, 0x1300, 0x33fc, 0x8280, 0x0010, 0x1304)
        emit(0x23fc, 480, 640, 0x0010, 0x130a)
        emit(0x23fc, 12, 21, 0x0010, 0x1410, 0x23fc, 13, 23, 0x0010, 0x1414)
        emit(0x23fc, 12, 21, 0x0010, 0x1420, 0x23fc, 13, 25, 0x0010, 0x1424)
        emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        emit(0xb62a, 7701); require_equal()
        emit(0xb62a, 7702); require_equal()
        emit(0xb82a, 7703); require_equal()
        emit(0xb82a, 7704); require_equal()
        emit(0xa9f4)
        failure = len(device_words)
        emit(0xafff)
        for at in failures:
            device_words[at + 1] = (failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(device_words),
                                                             *device_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            device = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                    env=env, capture_output=True, text=True, timeout=180)
            assert device.returncode == 0, device.stderr

        world_words = []
        world_failures = []

        def world_emit(*values):
            world_words.extend(values)

        def world_equal():
            world_failures.append(len(world_words))
            world_emit(0x6600, 0)

        world_emit(0x486d, 0xffc0, 0xa86e)       # InitGraf
        world_emit(0x706c, 0xa11e, 0x2848, 0x2f0c, 0xaa00)  # screen-backed color port
        world_emit(0x4879, 0x0010, 0x1610, 0x4879, 0x0010, 0x1614,
                   0x203c, 8, 5, 0xab1d)         # save port and device
        world_emit(0x598f, 0x2f0c, 0x203c, 4, 0x17, 0xab1d, 0x205f,
                   0xb1ec, 2)
        world_equal()
        world_emit(0x23c8, 0x0010, 0x1628,
                   0x558f, 0x2f08, 0x203c, 4, 1, 0xab1d, 0x301f, 0x0c40, 1)
        world_equal()
        world_emit(0x598f, 0x2f39, 0x0010, 0x1628, 0x203c, 4, 0x0f, 0xab1d,
                   0x205f, 0x226c, 2, 0x2251, 0xb1d1)
        world_equal()
        world_emit(0x2f39, 0x0010, 0x1628, 0x203c, 4, 2, 0xab1d,
                   0x598f, 0x2f0c, 0x203c, 4, 0x12, 0xab1d, 0x205f,
                   0xb1f9, 0x0010, 0x1614)
        world_equal()
        world_emit(0xa061, 0x4a80)
        world_failures.append(len(world_words)); world_emit(0x6700, 0)
        for legacy, rgb in ((205, (0xffff, 0, 0)),
                            (30, (0xffff, 0xffff, 0xffff)), (0, (0, 0, 0))):
            for setter, getter in ((0xa862, 0xaa19), (0xa863, 0xaa1a)):
                world_emit(0x2f3c, 0, legacy)
                if setter == 0xa863:
                    world_emit(0x303c, setter, 0xa746, 0x4e90)
                else:
                    world_emit(setter)
                world_emit(0x4879, 0x0010, 0x1810, getter)
                for index, component in enumerate(rgb):
                    world_emit(0x0c79, component, 0x0010, 0x1810 + index * 2)
                    world_equal()
        world_emit(0x2f3c, 0, 33, 0xa862, 0x2f3c, 0, 30, 0xa863)
        world_emit(0x23fc, 10, 20, 0x0010, 0x1700,
                   0x23fc, 19, 37, 0x0010, 0x1704)  # odd-width, nonzero bounds
        world_emit(0x42b9, 0x0010, 0x1720, 0x23fc, 481, 641, 0x0010, 0x1724)
        for result, bounds in ((0x1600, 0x1700), (0x1604, 0x1720)):
            world_emit(0x558f, 0x4879, 0x0010, result, 0x3f3c, 8,
                       0x4879, 0x0010, bounds, 0x42a7, 0x42a7,
                       0x2f3c, 0, 8, 0x203c, 0x0016, 0, 0xab1d,
                       0x301f, 0x4a40)
            world_equal()
        world_emit(0x598f, 0x3f3c, 72, 0xaa18, 0x265f)
        world_emit(0x303c, 0xab1d, 0xa746, 0x2448)  # callable QDExtensions
        world_emit(0x558f, 0x4879, 0x0010, 0x160c, 0x3f3c, 8,
                   0x4879, 0x0010, 0x1700, 0x2f0b, 0x42a7,
                   0x2f3c, 0, 8, 0x203c, 0x0016, 0, 0x4e92,
                   0x301f, 0x4a40)
        world_equal()
        world_emit(0x598f, 0x2f39, 0x0010, 0x160c, 0x203c, 4, 0x17, 0xab1d,
                   0x205f, 0x23c8, 0x0010, 0x1624,
                   0x2050, 0x2268, 42, 0xb3cb)
        world_failures.append(len(world_words)); world_emit(0x6700, 0)
        world_emit(0x2049, 0xa025, 0x0c80, 0, 24); world_equal()
        world_emit(0x2251, 0x0c91, 0x1357, 0x2468); world_equal()
        world_emit(0x0ca9, 0x8000, 1, 4); world_equal()
        world_emit(0x0ca9, 1, 0xffff, 16); world_equal()
        for device_world in (None, 0x160c):
            if device_world is None:
                world_emit(0x23f9, 0x0010, 0x1614, 0x0010, 0x1634)
            else:
                world_emit(0x598f, 0x2f39, 0x0010, device_world,
                           0x203c, 4, 0x12, 0xab1d, 0x23df, 0x0010, 0x1634)
            world_emit(0x2079, 0x0010, 0x1634, 0x2050,
                       0x23e8, 34, 0x0010, 0x1640,
                       0x23e8, 38, 0x0010, 0x1644,
                       0x558f, 0x4879, 0x0010, 0x1630, 0x3f3c, 8,
                       0x4879, 0x0010, 0x1700, 0x2f0b,
                       0x2f39, 0x0010, 0x1634, 0x2f3c, 0, 0x0a,
                       0x203c, 0x0016, 0, 0xab1d, 0x301f, 0x4a40)
            world_equal()
            world_emit(0x598f, 0x2f39, 0x0010, 0x1630,
                       0x203c, 4, 0x12, 0xab1d, 0x205f,
                       0xb1f9, 0x0010, 0x1634)
            world_equal()
            world_emit(0x598f, 0x2f39, 0x0010, 0x1630,
                       0x203c, 4, 0x17, 0xab1d, 0x205f,
                       0x2050, 0x2068, 42, 0x2050,
                       0x2279, 0x0010, 0x1634, 0x2251, 0x2269, 22,
                       0x2251, 0x2269, 42, 0x2251,
                       0x3029, 6, 0xb068, 6)
            world_equal()
            world_emit(0x2011, 0xb090); world_equal()
            world_emit(0x2f39, 0x0010, 0x1630, 0x42a7, 0x203c, 8, 6, 0xab1d,
                       0x4879, 0x0010, 0x1638, 0x4879, 0x0010, 0x163c,
                       0x203c, 8, 5, 0xab1d,
                       0x2039, 0x0010, 0x163c, 0xb0b9, 0x0010, 0x1634)
            world_equal()
            world_emit(0x2f39, 0x0010, 0x1610, 0x2f39, 0x0010, 0x1614,
                       0x203c, 8, 6, 0xab1d,
                       0x2f39, 0x0010, 0x1630, 0x203c, 4, 4, 0xab1d,
                       0x2079, 0x0010, 0x1634, 0x2050,
                       0x2028, 34, 0xb0b9, 0x0010, 0x1640)
            world_equal()
            world_emit(0x2028, 38, 0xb0b9, 0x0010, 0x1644)
            world_equal()
        for depth, flags in ((0, 0x0a), (8, 8)):
            world_emit(0x558f, 0x4879, 0x0010, 0x1630, 0x3f3c, depth,
                       0x4879, 0x0010, 0x1700)
            world_emit(*(0x4878, 0x1234) if depth == 0 else (0x2f0b,))
            world_emit(0x4878, 0x1234, 0x2f3c, 0, flags,
                       0x203c, 0x0016, 0, 0xab1d, 0x301f, 0x4a40)
            world_equal()
            world_emit(0x598f, 0x2f39, 0x0010, 0x1630, 0x203c, 4, 0x12,
                       0xab1d, 0x205f, 0xb1f9, 0x0010, 0x1614)
            world_failures.append(len(world_words))
            world_emit(0x6600 if depth == 0 else 0x6700, 0)
            world_emit(0x2f39, 0x0010, 0x1630, 0x203c, 4, 4, 0xab1d)
        world_emit(0x558f, 0x4879, 0x0010, 0x1630, 0x3f3c, 8,
                   0x4879, 0x0010, 0x1700, 0x2f0b, 0x4878, 0x1234,
                   0x2f3c, 0, 0x0a, 0x203c, 0x0016, 0, 0xab1d,
                   0x301f, 0x0c40, 0xffce)
        world_equal()
        world_emit(0x4ab9, 0x0010, 0x1630); world_equal()
        world_emit(0x2053, 0x317c, 0, 18, 0x2f0b, 0xaa24)  # modify and dispose source table
        world_emit(0x598f, 0x2f39, 0x0010, 0x1600, 0x203c, 4, 0x17, 0xab1d,
                   0x205f, 0x23c8, 0x0010, 0x1608)  # GetGWorldPixMap
        world_emit(0x558f, 0x2f08, 0x203c, 4, 1, 0xab1d, 0x301f, 0x0c40, 1)
        world_equal()                             # LockPixels
        world_emit(0x598f, 0x2f39, 0x0010, 0x1608, 0x203c, 4, 0x0f, 0xab1d,
                   0x205f, 0x2008, 0x4a80)
        world_failures.append(len(world_words)); world_emit(0x6700, 0)  # nonnil base
        world_emit(0x23fc, 0xffff, 0, 0x0010, 0x1800,
                   0x33fc, 0, 0x0010, 0x1804)   # red
        world_emit(0x2f39, 0x0010, 0x1600, 0x42a7, 0x203c, 8, 6, 0xab1d)
        world_emit(0x23fc, 10, 20, 0x0010, 0x1730,
                   0x23fc, 11, 21, 0x0010, 0x1734)
        world_emit(0x4879, 0x0010, 0x1730, 0xa87b,  # clip to first pixel
                   0x4879, 0x0010, 0x1800, 0xaa14,  # RGBForeColor red
                   0x4879, 0x0010, 0x1700, 0xa8a2)  # PaintRect
        world_emit(0x3f3c, 21, 0x3f3c, 10, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1812); world_equal()  # clipped white
        world_emit(0x2f39, 0x0010, 0x1604, 0x42a7, 0x203c, 8, 6, 0xab1d)
        world_emit(0x3f3c, 0, 0x3f3c, 0, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()  # initial white
        world_emit(0x2f39, 0x0010, 0x1600, 0x42a7, 0x203c, 8, 6, 0xab1d)
        world_emit(0x3f3c, 20, 0x3f3c, 10, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1812); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1814); world_equal()
        world_emit(0x2f39, 0x0010, 0x1610, 0x2f39, 0x0010, 0x1614,
                   0x203c, 8, 6, 0xab1d)         # restore screen
        # Two non-current color ports can be copied without applying the current
        # screen's clip; the current port and its surface must remain selected.
        world_emit(0x42b9, 0x0010, 0x1740, 0x23fc, 1, 1, 0x0010, 0x1744,
                   0x4879, 0x0010, 0x1740, 0xa87b)
        world_emit(0x23fc, 50, 50, 0x0010, 0x1750,
                   0x23fc, 51, 51, 0x0010, 0x1754)
        for callable_trap in (False, True):
            if callable_trap:
                world_emit(0x303c, 0xa8ec, 0xa746, 0x2648)
            world_emit(0x2079, 0x0010, 0x1600, 0x4868, 2,
                       0x2079, 0x0010, 0x1604)
            world_emit(*(0x2068, 2, 0x2050, 0x2f08) if callable_trap else (0x4868, 2))
            world_emit(0x4879, 0x0010, 0x1730, 0x4879, 0x0010, 0x1750,
                       0x3f3c, 0, 0x42a7, 0x4e93 if callable_trap else 0xa8ec)
        world_emit(0x4879, 0x0010, 0x1760, 0xa874,
                   0x2039, 0x0010, 0x1760, 0xb0b9, 0x0010, 0x1610)
        world_equal()
        world_emit(0x598f, 0x2f39, 0x0010, 0x1608, 0x203c, 4, 0x0f, 0xab1d,
                   0x205f, 0x1010, 0x13c0, 0x0010, 0x1764,
                   0x598f, 0x2f39, 0x0010, 0x1604, 0x203c, 4, 0x17, 0xab1d,
                   0x205f, 0x598f, 0x2f08, 0x203c, 4, 0x0f, 0xab1d,
                   0x205f, 0x1039, 0x0010, 0x1764, 0xb028, 32150)
        world_equal()
        world_emit(0x42b9, 0x0010, 0x1740, 0x23fc, 480, 640, 0x0010, 0x1744,
                   0x4879, 0x0010, 0x1740, 0xa87b)
        world_emit(0x42b9, 0x0010, 0x1710, 0x23fc, 9, 17, 0x0010, 0x1714)
        world_emit(0x2079, 0x0010, 0x1608, 0x2050, 0x2f08,
                   0x206c, 2, 0x2050, 0x2f08,
                   0x4879, 0x0010, 0x1700, 0x4879, 0x0010, 0x1710,
                   0x3f3c, 0, 0x42a7, 0xa8ec)  # CopyBits to screen
        world_emit(0x3f3c, 0, 0x3f3c, 0, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1812); world_equal()
        # A CGrafPort's portBits is an indirect PixMap, not inline pixel data.
        world_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1800,
                   0x33fc, 0xffff, 0x0010, 0x1804,
                   0x3f3c, 0, 0x3f3c, 0, 0x4879, 0x0010, 0x1800, 0xaa16,
                   0x2079, 0x0010, 0x1600, 0x4868, 2, 0x486c, 2,
                   0x4879, 0x0010, 0x1700, 0x4879, 0x0010, 0x1710,
                   0x3f3c, 0, 0x42a7, 0xa8ec,
                   0x3f3c, 0, 0x3f3c, 0, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1812); world_equal()
        world_emit(0x2f39, 0x0010, 0x160c, 0x42a7, 0x203c, 8, 6, 0xab1d)
        world_emit(0x23fc, 0xffff, 0, 0x0010, 0x1800, 0x33fc, 0, 0x0010, 0x1804,
                   0x4879, 0x0010, 0x1800, 0xaa14,
                   0x4879, 0x0010, 0x1730, 0xa8a2)
        world_emit(0x3f3c, 20, 0x3f3c, 10, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1812); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1814); world_equal()
        world_emit(0x598f, 0x2f39, 0x0010, 0x1624, 0x203c, 4, 0x0f, 0xab1d,
                   0x205f, 0x0c10, 1)
        world_equal()  # red uses custom index 1, not the screen palette's index
        world_emit(0x2f39, 0x0010, 0x1610, 0x2f39, 0x0010, 0x1614,
                   0x203c, 8, 6, 0xab1d)
        world_emit(0x2079, 0x0010, 0x1624, 0x2050, 0x2f08, 0x486c, 2,
                   0x4879, 0x0010, 0x1700, 0x4879, 0x0010, 0x1710,
                   0x3f3c, 0, 0x42a7, 0xa8ec,
                   0x3f3c, 0, 0x3f3c, 0, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1812); world_equal()
        world_emit(0x2f39, 0x0010, 0x1600, 0x42a7, 0x203c, 8, 6, 0xab1d,
                   0x3f3c, 20, 0x3f3c, 10, 0x4879, 0x0010, 0x1810, 0xaa17)
        world_emit(0x0c79, 0xffff, 0x0010, 0x1810); world_equal()
        world_emit(0x0c79, 0, 0x0010, 0x1812); world_equal()
        world_emit(0x2f39, 0x0010, 0x1610, 0x2f39, 0x0010, 0x1614,
                   0x203c, 8, 6, 0xab1d)
        world_emit(0x2f39, 0x0010, 0x1608, 0x203c, 4, 2, 0xab1d)
        for result in (0x1600, 0x1604, 0x160c):
            world_emit(0x2f39, 0x0010, result, 0x203c, 4, 4, 0xab1d)
        world_emit(0xa9f4)
        world_failure = len(world_words)
        world_emit(0xafff)
        for at in world_failures:
            world_words[at + 1] = (world_failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(world_words),
                                                             *world_words),
                                     color_tables=[(72, struct.pack(">IHH8H", 0x13572468, 0x8000, 1,
                                                                    0, 0xffff, 0xffff, 0xffff,
                                                                    1, 0xffff, 0, 0), 0)]))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            world = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                   env=env, capture_output=True, text=True, timeout=180)
            assert world.returncode == 0, world.stderr

        for size, last, depth, diagnostic in (
                (8, 1, 8, "invalid 68k color table entries"),
                (2064, 256, 8, "NewGWorld color table exceeds 8-bit depth"),
                (8, 1, 0, None)):
            table_words = [
                0x486d, 0xffc0, 0xa86e,
                0x203c, 0, size, 0xa122, 0x2648, 0x2250, 0x337c, last, 6,
                0x42b9, 0x0010, 0x1700, 0x23fc, 8, 8, 0x0010, 0x1704,
                0x558f, 0x4879, 0x0010, 0x1600, 0x3f3c, depth,
                0x4879, 0x0010, 0x1700, 0x2f0b, 0x42a7,
                0x2f3c, 0, 10 if depth == 0 else 8, 0x203c, 0x0016, 0, 0xab1d,
                0x301f, 0x4a40, 0x6602, 0xa9f4, 0xafff,
            ]
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(table_words),
                                                                 *table_words)))
            table_world = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                         env=env, capture_output=True, text=True, timeout=180)
            if diagnostic:
                assert table_world.returncode == 126 and diagnostic in table_world.stderr, table_world.stderr
            else:
                assert table_world.returncode == 0, table_world.stderr  # depth 0 ignores cTable

        for callable_protection in (False, True):
            protection_words = [0x486d, 0xffc0, 0xa86e,
                                0x598f, 0xaa2a, 0x205f, 0x2050, 0x2068, 22,
                                0x2050, 0x2468, 42, 0x2452,
                                0x3c2a, 48, 0x282a, 50, 0x3a2a, 54, 0x2e0f]
            protection_failures = []

            def protection_equal(*words):
                protection_words.extend(words)
                protection_failures.append(len(protection_words))
                protection_words.extend((0x6600, 0))

            def protect(index, enabled, trap=0xaa3d):
                protection_words.extend((0x3f3c, index, 0x3f3c, enabled))
                if callable_protection:
                    protection_words.extend((0x303c, trap, 0xa746, 0x4e90))
                else:
                    protection_words.append(trap)
                protection_equal(0xbfc7)

            protect(5, 0x0100)
            protection_equal(0x3006, 0x0040, 0x8000, 0xb06a, 48)
            protect(5, 0x0100)
            protection_equal(0x554f, 0xaa40, 0x301f, 0x0c40, 0xff66)
            protect(5, 0)
            protection_equal(0xbc6a, 48)
            protection_equal(0x554f, 0xaa40, 0x301f, 0x0c40, 0xff66)
            protection_equal(0xb8aa, 50)
            protection_equal(0xba6a, 54)
            protect(256, 0x0100)
            protection_equal(0x554f, 0xaa40, 0x301f, 0x0c40, 0xff67)
            protect(0xffff, 0x0100)
            protection_equal(0x554f, 0xaa40, 0x301f, 0x0c40, 0xff67)
            protection_words.extend((0x2612,))
            protect(5, 0x0100, 0xaa3e)
            protection_equal(0x302a, 48, 0x0240, 0x4000, 0x0c40, 0x4000)
            protection_words.extend((0xb692,))
            protection_failures.append(len(protection_words))
            protection_words.extend((0x6700, 0))
            protection_equal(0x554f, 0xaa40, 0x301f, 0x4a40)
            protect(5, 0x0100, 0xaa3e)
            protection_equal(0x554f, 0xaa40, 0x301f, 0x0c40, 0xff66)
            protect(5, 0, 0xaa3e)
            protection_equal(0x302a, 48, 0x0240, 0x4000, 0x4a40)
            protection_equal(0x554f, 0xaa40, 0x301f, 0x4a40)
            protection_equal(0xb8aa, 50)
            protection_equal(0xba6a, 54)
            protection_words.append(0xa9f4)
            protection_failure = len(protection_words)
            protection_words.append(0xafff)
            for branch in protection_failures:
                protection_words[branch + 1] = (protection_failure - branch - 1) * 2
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(
                    ">%dH" % len(protection_words), *protection_words)))
            for jit in ("1", "0"):
                env["COCAINE_JIT"] = jit
                protected = subprocess.run(
                    [exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                    env=env, capture_output=True, text=True, timeout=180)
                assert protected.returncode == 0, protected.stderr

        port_words = []
        port_failures = []

        def port_emit(*values):
            port_words.extend(values)

        def port_equal():
            port_failures.append(len(port_words))
            port_emit(0x6600, 0)

        port_emit(0x486d, 0xffc0, 0xa86e)       # InitGraf
        # A desktop repaint initializes the 8-bit screen even before device lookup.
        port_emit(0xa8fe, 0xa912)
        port_emit(0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1580)
        port_emit(0x2f08, 0x3f3c, 3, 0x3f3c, 19, 0x3f3c, 13, 0x3f3c, 23, 0xa8de)
        port_emit(0x42a7, 0x2f39, 0x0010, 0x1580, 0xa90d)
        port_emit(0x598f, 0xaa2a, 0x205f, 0x2250, 0x2629, 22)  # screen PixMap handle -> d3
        port_emit(0x706c, 0xa11e, 0x2848, 0x2408)  # NewPtr(108) -> a4 and d2
        port_emit(0x2f0c, 0xaa00)              # OpenCPort
        # An application can install its own 8-bit pixels in an OpenCPort PixMap.
        port_emit(0x226c, 2, 0x2251, 0x237c, 0x0010, 0x1800, 0,
                  0x337c, 0x8004, 4, 0x42a9, 6, 0x237c, 2, 4, 10)
        port_emit(0x42ac, 16, 0x297c, 2, 4, 20)
        port_emit(0x42b9, 0x0010, 0x1800, 0x42b9, 0x0010, 0x1804)
        port_emit(0x42b9, 0x0010, 0x1600, 0x23fc, 2, 2, 0x0010, 0x1604)
        port_emit(0x4879, 0x0010, 0x1600, 0xa8a2)
        port_emit(0x4a39, 0x0010, 0x1800)
        port_failures.append(len(port_words)); port_emit(0x6700, 0)
        port_emit(0x0c39, 0, 0x0010, 0x1803); port_equal()
        port_emit(0x2f0c, 0xaa01)              # restore the screen-backed port
        port_emit(0x4879, 0x0010, 0x1700, 0x4879, 0x0010, 0x1704,
                  0x203c, 8, 5, 0xab1d)
        port_emit(0x2039, 0x0010, 0x1700, 0xb082); port_equal()
        port_emit(0x598f, 0xaa32, 0x201f, 0xb0b9, 0x0010, 0x1704); port_equal()
        port_emit(0x206c, 2, 0xa025, 0x0c80, 0, 50); port_equal()  # port PixMap size
        port_emit(0x206c, 28, 0xa025, 0x0c80, 0, 10); port_equal()  # clipping region size
        port_emit(0x3f3c, 3, 0x3f3c, 20, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0cb9, 0xffff, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        # Repeat after device lookup, preserving pixels outside the damage.
        port_emit(0x2043, 0x2050, 0x2050, 0x117c, 0x7f, 20 * 640 + 2)
        port_emit(0x42a7, 0x2f39, 0x0010, 0x1580, 0xa90d)
        port_emit(0x2043, 0x2050, 0x2050, 0x0c28, 0x7f, 20 * 640 + 2); port_equal()
        port_emit(0x3f3c, 3, 0x3f3c, 20, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0cb9, 0xffff, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 4, 0x3f3c, 20, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0cb9, 0, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0, 0x0010, 0x1034); port_equal()
        # Complex desktop damage synchronizes only its bands to the color screen.
        port_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1020,
                  0x33fc, 0xffff, 0x0010, 0x1024)
        for x, y in ((2, 30), (12, 30), (2, 31), (12, 31)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1584)
        port_emit(0x2f39, 0x0010, 0x1580, 0x3f3c, 0, 0x3f3c, 30,
                  0x3f3c, 8, 0x3f3c, 31, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1584, 0x3f3c, 8, 0x3f3c, 31,
                  0x3f3c, 16, 0x3f3c, 32, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1580, 0xa8e5)
        port_emit(0x21fc, 0xffff, 0xffff, 0x0a3c, 0x21fc, 0xffff, 0xffff, 0x0a40)
        port_emit(0x42a7, 0x2f39, 0x0010, 0x1580, 0xa90d)
        for x, y, blue in ((2, 30, 0), (12, 30, 0xffff),
                           (2, 31, 0xffff), (12, 31, 0)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, blue, 0x0010, 0x1034); port_equal()
        port_emit(0x2f39, 0x0010, 0x1584, 0xa8d9)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8d9)
        # Allocate, populate, copy and dispose rectangular region handles.
        port_emit(0x303c, 0xa8d8, 0xa746, 0x2648, 0x598f, 0x4e93, 0x205f)
        port_emit(0x23c8, 0x0010, 0x1580, 0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1584)
        port_emit(0x2f39, 0x0010, 0x1580, 0x3f3c, 10, 0x3f3c, 20)
        port_emit(0x3f3c, 30, 0x3f3c, 40, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584, 0xa8dc)
        port_emit(0x2079, 0x0010, 0x1584, 0x2050)
        port_emit(0x0ca8, 20, 10, 2); port_equal()
        port_emit(0x0ca8, 40, 30, 6); port_equal()
        port_emit(0x2f39, 0x0010, 0x1584, 0x3f3c, 30, 0x3f3c, 20,
                  0x3f3c, 40, 0x3f3c, 40, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1584, 0xa8e5)
        port_emit(0x2079, 0x0010, 0x1584, 0x2050)
        port_emit(0x0ca8, 20, 10, 2); port_equal()
        port_emit(0x0ca8, 40, 40, 6); port_equal()
        port_emit(0x558f, 0x2f39, 0x0010, 0x1584, 0xa8e2, 0x101f, 0x0c00, 0); port_equal()
        port_emit(0x2f39, 0x0010, 0x1584, 0xa8dd)
        port_emit(0x558f, 0x2f39, 0x0010, 0x1584, 0xa8e2, 0x101f, 0x0c00, 1); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1584, 0xa8e5)
        port_emit(0x2079, 0x0010, 0x1584, 0x2050)
        port_emit(0x0ca8, 20, 10, 2); port_equal()
        port_emit(0x0ca8, 40, 30, 6); port_equal()
        port_emit(0x23fc, 22, 23, 0x0010, 0x1530, 0x23fc, 24, 25, 0x0010, 0x1534)
        port_emit(0x2f39, 0x0010, 0x1584, 0x4879, 0x0010, 0x1530, 0xa8df)
        port_emit(0x2079, 0x0010, 0x1584, 0x2050)
        port_emit(0x0ca8, 22, 23, 2); port_equal()
        port_emit(0x0ca8, 24, 25, 6); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1580, 0xa8e5)
        port_emit(0x2079, 0x0010, 0x1580, 0x2050)
        port_emit(0x0ca8, 20, 10, 2); port_equal()
        port_emit(0x0ca8, 40, 30, 6); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1580, 0xa8e4)
        port_emit(0x2079, 0x0010, 0x1580, 0x2050)
        port_emit(0x0ca8, 22, 23, 2); port_equal()
        port_emit(0x0ca8, 24, 25, 6); port_equal()
        # A nonrectangular union grows a handle without changing its identity.
        port_emit(0x2f39, 0x0010, 0x1580, 0x3f3c, 0, 0x3f3c, 0,
                  0x3f3c, 10, 0x3f3c, 10, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1584, 0x3f3c, 5, 0x3f3c, 5,
                  0x3f3c, 15, 0x3f3c, 15, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1580, 0xa8e5)
        port_emit(0x2079, 0x0010, 0x1580, 0xa025, 0x0c80, 0, 44); port_equal()
        port_emit(0x2050, 0x0c50, 44); port_equal()
        port_emit(0x0ca8, 15, 15, 6); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584, 0xa8dc)
        port_emit(0x2079, 0x0010, 0x1584, 0xa025, 0x0c80, 0, 44); port_equal()
        # A translated complex region clips Leopard drawing in its new coordinates.
        port_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1020,
                  0x33fc, 0xffff, 0x0010, 0x1024)
        for x, y in ((22, 22), (32, 22), (22, 32), (32, 32)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x2f39, 0x0010, 0x1580, 0x3f3c, 20, 0x3f3c, 20, 0xa8e0)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa879)
        port_emit(0x23fc, 0xffff, 0, 0x0010, 0x1000, 0x33fc, 0, 0x0010, 0x1004)
        port_emit(0x4879, 0x0010, 0x1000, 0xaa14)
        port_emit(0x23fc, 20, 20, 0x0010, 0x1510,
                  0x23fc, 35, 35, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        for x, y, blue in ((22, 22, 0), (32, 22, 0xffff),
                           (22, 32, 0xffff), (32, 32, 0)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, blue, 0x0010, 0x1034); port_equal()
        port_emit(0x23fc, 0x8000, 0x8000, 0x0010, 0x1530,
                  0x23fc, 0x7fff, 0x7fff, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x2f39, 0x0010, 0x1580, 0x3f3c, 0xffec, 0x3f3c, 0xffec, 0xa8e0)
        # A complex clip preserves holes for both pixel and Leopard shape drawing.
        port_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1020,
                  0x33fc, 0xffff, 0x0010, 0x1024)
        for x, y in ((2, 2), (12, 2), (12, 12), (2, 12)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x23fc, 0xffff, 0, 0x0010, 0x1000,
                  0x33fc, 0, 0x0010, 0x1004)
        port_emit(0x4879, 0x0010, 0x1000, 0xaa14)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa879)
        port_emit(0x2f39, 0x0010, 0x1584, 0xa87a)
        port_emit(0x2079, 0x0010, 0x1584, 0xa025, 0x0c80, 0, 44); port_equal()
        port_emit(0x3f3c, 12, 0x3f3c, 2, 0x4879, 0x0010, 0x1000, 0xaa16)
        port_emit(0x42b9, 0x0010, 0x1510, 0x23fc, 15, 15, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        for x, y, blue in ((2, 2, 0), (12, 2, 0xffff), (12, 12, 0), (2, 12, 0xffff)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, blue, 0x0010, 0x1034); port_equal()
        port_emit(0x23fc, 0x8000, 0x8000, 0x0010, 0x1530,
                  0x23fc, 0x7fff, 0x7fff, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        # A nonrectangular CopyBits mask has the same pixel-exact boundary.
        for x, y in ((2, 2), (12, 2), (12, 12), (2, 12)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x23fc, 0x0010, 0x1600, 0x0010, 0x1300,
                  0x33fc, 2, 0x0010, 0x1304, 0x42b9, 0x0010, 0x1306,
                  0x23fc, 16, 16, 0x0010, 0x130a,
                  0x33fc, 0xffff, 0x0010, 0x1604,
                  0x33fc, 0xffff, 0x0010, 0x1618,
                  0x42b9, 0x0010, 0x1410, 0x23fc, 15, 15, 0x0010, 0x1414,
                  0x42b9, 0x0010, 0x1420, 0x23fc, 15, 15, 0x0010, 0x1424)
        port_emit(0x4879, 0x0010, 0x1300, 0x486c, 2,
                  0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420,
                  0x3f3c, 0, 0x2f39, 0x0010, 0x1580, 0xa8ec)
        for x, y, blue in ((2, 2, 0), (12, 2, 0xffff), (12, 12, 0), (2, 12, 0xffff)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, blue, 0x0010, 0x1034); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8dd)
        port_emit(0x2079, 0x0010, 0x1580, 0xa025, 0x0c80, 0, 10); port_equal()
        port_emit(0x2f39, 0x0010, 0x1584, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1580, 0xa8e4)
        port_emit(0x2079, 0x0010, 0x1580, 0xa025, 0x0c80, 0, 44); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8d9, 0x2f39, 0x0010, 0x1584, 0xa8d9)
        port_emit(0x4879, 0x0010, 0x1500, 0xa874)
        port_emit(0x2039, 0x0010, 0x1500, 0xb082); port_equal()
        port_emit(0x202c, 2, 0xb083)           # independent PixMap handle
        port_failures.append(len(port_words))
        port_emit(0x6700, 0)
        port_emit(0x2040, 0x2050, 0x226c, 2, 0x2251)
        port_emit(0x0c68, 8, 32); port_equal()
        port_emit(0x2243, 0x2251, 0x2028, 42, 0xb0a9, 42); port_equal()
        port_emit(0x0c6c, 0xc000, 6); port_equal()
        port_emit(0x0c6c, 480, 20); port_equal()
        port_emit(0x0c6c, 640, 22); port_equal()
        port_emit(0x0c6c, 1, 52); port_equal()
        port_emit(0x0c6c, 8, 56); port_equal()
        port_emit(0x226c, 24, 0x2251, 0x0c69, 480, 6); port_equal()
        port_emit(0x226c, 28, 0x2251, 0x0c69, 0x8000, 2); port_equal()
        port_emit(0x226c, 32, 0x2251, 0x0ca9, 0, 0, 20); port_equal()
        port_emit(0x226c, 58, 0x2251, 0x0ca9, 0xffff, 0xffff, 20); port_equal()
        port_emit(0x23fc, 0xffff, 0, 0x0010, 0x1000, 0x33fc, 0, 0x0010, 0x1004)
        port_emit(0x3f3c, 3, 0x3f3c, 4, 0x4879, 0x0010, 0x1000, 0xaa16)
        port_emit(0x282c, 2, 0x397c, 7, 52, 0x2f0c, 0xaa01)  # InitCPort
        port_emit(0x0c6c, 1, 52); port_equal()
        port_emit(0xb8ac, 2); port_equal()       # PixMap handle is unchanged
        port_emit(0x23fc, 0, 0, 0x0010, 0x1020, 0x33fc, 0xffff, 0x0010, 0x1024)
        port_emit(0x4879, 0x0010, 0x1000, 0xaa14, 0x4879, 0x0010, 0x1020, 0xaa15)
        port_emit(0x3f3c, 9, 0x3f3c, 9, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x23fc, 10, 10, 0x0010, 0x1510, 0x23fc, 13, 13, 0x0010, 0x1514)
        port_emit(0x303c, 0xa8a2, 0xa746, 0x2648, 0x4879, 0x0010, 0x1510, 0x4e93)
        port_emit(0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 9, 0x3f3c, 9, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)  # EraseRect
        port_emit(0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        # FillRect marshals a patterned 68k bitmap to Leopard QuickDraw.
        port_emit(0x23fc, 0xaaaa, 0xaaaa, 0x0010, 0x1560)
        port_emit(0x23fc, 0xaaaa, 0xaaaa, 0x0010, 0x1564)
        port_emit(0x4879, 0x0010, 0x1510, 0x4879, 0x0010, 0x1560, 0xa8a5)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        # Leopard RGB patterns survive copying, installation and source disposal.
        port_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1570,
                  0x33fc, 0xffff, 0x0010, 0x1574,
                  0x598f, 0xaa07, 0x23df, 0x0010, 0x1590,
                  0x2f39, 0x0010, 0x1590, 0x4879, 0x0010, 0x1570, 0xaa0d,
                  0x598f, 0xaa07, 0x23df, 0x0010, 0x1594,
                  0x2f39, 0x0010, 0x1590, 0x2f39, 0x0010, 0x1594, 0xaa09,
                  0x2f39, 0x0010, 0x1590, 0xaa08)
        port_emit(0x4879, 0x0010, 0x1510, 0x2f39, 0x0010, 0x1594, 0xaa0e)
        for offset in (0, 2, 4):
            port_emit(0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17,
                      0x0c79, 0xffff, 0x0010, 0x1030 + offset); port_equal()
        port_emit(0x3f3c, 9, 0x3f3c, 9, 0x4879, 0x0010, 0x1030, 0xaa17,
                  0x0c79, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x2f39, 0x0010, 0x1594, 0xaa0a,
                  0x2f39, 0x0010, 0x1594, 0xaa0b,
                  0x2f39, 0x0010, 0x1594, 0xaa08)
        for operation in (0xa8a2, 0xa8a3):
            port_emit(0x4879, 0x0010, 0x1510, operation,
                      0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17)
            for offset in (0, 2, 4):
                port_emit(0x0c79, 0xffff, 0x0010, 0x1030 + offset); port_equal()
        port_emit(0xa89e, 0x42b9, 0x0010, 0x1568, 0x42b9, 0x0010, 0x156c,
                  0x4879, 0x0010, 0x1568, 0xa87c,
                  0x4879, 0x0010, 0x1510, 0xa8a2,
                  0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17,
                  0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3,
                  0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17,
                  0x0c79, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0x4879, 0x0010, 0x1560, 0xa8a5)
        # Oval, rounded-rectangle and arc traps use Leopard's shape geometry.
        port_emit(0x23fc, 40, 40, 0x0010, 0x1510, 0x23fc, 60, 60, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3, 0x4879, 0x0010, 0x1510, 0xa8b8)
        port_emit(0x3f3c, 50, 0x3f3c, 50, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 40, 0x3f3c, 40, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x4879, 0x0010, 0x1510, 0x3f3c, 10, 0x3f3c, 10)
        port_emit(0x4879, 0x0010, 0x1560, 0xa8b4)
        port_emit(0x3f3c, 50, 0x3f3c, 50, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 51, 0x3f3c, 50, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x4879, 0x0010, 0x1510, 0x3f3c, 0, 0x3f3c, 90, 0xa8bf)
        port_emit(0x3f3c, 54, 0x3f3c, 46, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 46, 0x3f3c, 46, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 11, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        # InvertRect is also available through a callable trap address.
        port_emit(0x23fc, 10, 10, 0x0010, 0x1510, 0x23fc, 13, 13, 0x0010, 0x1514)
        port_emit(0x303c, 0xa8a4, 0xa746, 0x2648, 0x4879, 0x0010, 0x1510, 0x4e93)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030)
        port_failures.append(len(port_words))
        port_emit(0x6700, 0)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a4)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        # PenPat and BackPat are kept on the 68k port and used by Leopard drawing.
        port_emit(0x4879, 0x0010, 0x1560, 0xa89d, 0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 11, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0xa89e, 0x4879, 0x0010, 0x1560, 0xa87c)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 11, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x42b9, 0x0010, 0x1568, 0x42b9, 0x0010, 0x156c)
        port_emit(0x4879, 0x0010, 0x1568, 0xa87c)
        port_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1510)
        port_emit(0x23fc, 1, 1, 0x0010, 0x1514, 0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 0, 0x3f3c, 0, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 17, 0x3f3c, 21, 0xa893)  # MoveTo
        port_emit(0x3f3c, 0xfffe, 0x3f3c, 3, 0xa894)  # Move
        port_emit(0x4879, 0x0010, 0x1520, 0xa89a)  # GetPen
        port_emit(0x0cb9, 24, 15, 0x0010, 0x1520); port_equal()
        # LineTo respects the clip; a hidden relative Line still moves the pen.
        port_emit(0x23fc, 30, 30, 0x0010, 0x1510, 0x23fc, 33, 36, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x23fc, 30, 31, 0x0010, 0x1530, 0x23fc, 31, 33, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x3f3c, 30, 0x3f3c, 30, 0xa893)
        port_emit(0x303c, 0xa891, 0xa746, 0x2648, 0x3f3c, 34, 0x3f3c, 30, 0x4e93)
        port_emit(0x42b9, 0x0010, 0x1530, 0x23fc, 480, 640, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0xa896, 0x3f3c, 0xfffe, 0x3f3c, 1, 0xa892, 0xa897)
        port_emit(0x4879, 0x0010, 0x1520, 0xa89a)
        port_emit(0x0cb9, 31, 32, 0x0010, 0x1520); port_equal()
        port_emit(0x3f3c, 32, 0x3f3c, 30, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 30, 0x3f3c, 30, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 32, 0x3f3c, 31, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 34, 0x3f3c, 30, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 2, 0x3f3c, 3, 0xa89b)  # PenSize
        port_emit(0x0c6c, 3, 52); port_equal()
        port_emit(0x0c6c, 2, 54); port_equal()
        port_emit(0x23fc, 20, 20, 0x0010, 0x1510, 0x23fc, 30, 30, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)  # blue background
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a1)  # FrameRect
        port_emit(0x3f3c, 20, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 25, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0xa896, 0xa896, 0xa897)  # nested hidden pen
        port_emit(0x0c6c, 0xffff, 66); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 25, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0xa897, 0x3f3c, 10, 0xa89c)  # PenMode patXor
        port_emit(0x0c6c, 10, 56); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 25, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034)
        port_failures.append(len(port_words))
        port_emit(0x6700, 0)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 25, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x226c, 58, 0x2251, 0x4229, 20, 0xa89e)  # PenNormal restores pattern
        port_emit(0x0c6c, 1, 52); port_equal()
        port_emit(0x0c6c, 1, 54); port_equal()
        port_emit(0x0c6c, 8, 56); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 25, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        # A clipped paint affects only the intersection of the clip and visible regions.
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x23fc, 24, 24, 0x0010, 0x1530, 0x23fc, 26, 26, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 0x0010, 0x1550, 0x0010, 0x1540, 0x33fc, 10, 0x0010, 0x1550)
        port_emit(0x4879, 0x0010, 0x1540, 0xa87a)  # GetClip
        port_emit(0x0cb9, 24, 24, 0x0010, 0x1552); port_equal()
        port_emit(0x0cb9, 26, 26, 0x0010, 0x1556); port_equal()
        port_emit(0x42b9, 0x0010, 0x1530, 0x23fc, 480, 640, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b, 0x4879, 0x0010, 0x1540, 0xa879)
        # SetCPixel respects the clip while GetCPixel reads outside it.
        port_emit(0x3f3c, 23, 0x3f3c, 24, 0x4879, 0x0010, 0x1000, 0xaa16)
        port_emit(0x3f3c, 24, 0x3f3c, 24, 0x4879, 0x0010, 0x1000, 0xaa16)
        port_emit(0x3f3c, 23, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 24, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x42b9, 0x0010, 0x1530, 0x23fc, 480, 640, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x3f3c, 24, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 23, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        # Clip monochrome and indexed copies without altering pixels outside the region.
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x23fc, 24, 24, 0x0010, 0x1530, 0x23fc, 26, 25, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 0x0010, 0x1060, 0x0010, 0x1040)
        port_emit(0x33fc, 2, 0x0010, 0x1044, 0x42b9, 0x0010, 0x1046)
        port_emit(0x23fc, 1, 2, 0x0010, 0x104a, 0x33fc, 0xc000, 0x0010, 0x1060)
        port_emit(0x42b9, 0x0010, 0x1410, 0x23fc, 1, 2, 0x0010, 0x1414)
        port_emit(0x23fc, 24, 24, 0x0010, 0x1420, 0x23fc, 25, 26, 0x0010, 0x1424)
        port_emit(0x4879, 0x0010, 0x1040, 0x486c, 2)
        port_emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        port_emit(0x23fc, 0x0010, 0x1400, 0x0010, 0x1300, 0x33fc, 0x8002, 0x0010, 0x1304)
        port_emit(0x42b9, 0x0010, 0x1306, 0x23fc, 1, 2, 0x0010, 0x130a)
        port_emit(0x33fc, 8, 0x0010, 0x1320, 0x33fc, 1, 0x0010, 0x1322)
        port_emit(0x33fc, 8, 0x0010, 0x1324, 0x2243, 0x2251, 0x2029, 42, 0x23c0, 0x0010, 0x132a)
        port_emit(0x598f, 0x4879, 0x0010, 0x1000, 0xaa33, 0x201f)
        port_emit(0x13c0, 0x0010, 0x1400, 0x13c0, 0x0010, 0x1401)
        port_emit(0x23fc, 25, 24, 0x0010, 0x1420, 0x23fc, 26, 26, 0x0010, 0x1424)
        port_emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        port_emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        port_emit(0x42b9, 0x0010, 0x1530, 0x23fc, 480, 640, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        for y in (24, 25):
            port_emit(0x3f3c, 24, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
            port_emit(0x3f3c, 25, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        # Empty clips draw nothing, and ClipRect can replace them later.
        port_emit(0x23fc, 30, 30, 0x0010, 0x1530, 0x23fc, 20, 20, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b, 0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x42b9, 0x0010, 0x1530, 0x23fc, 480, 640, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x3f3c, 24, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        # The visible region further restricts the clip.
        port_emit(0x226c, 24, 0x2251, 0x237c, 24, 24, 2, 0x237c, 25, 25, 6)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a3)
        port_emit(0x42a9, 2, 0x237c, 480, 640, 6)
        port_emit(0x3f3c, 24, 0x3f3c, 24, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1034); port_equal()
        port_emit(0x3f3c, 24, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        # This color initially maps to a different index from the red entry.
        port_emit(0x23fc, 0x1234, 0x5678, 0x0010, 0x1610)
        port_emit(0x33fc, 0x9abc, 0x0010, 0x1614)
        port_emit(0x598f, 0x4879, 0x0010, 0x1610, 0xaa33, 0x201f, 0x2a00)
        # Changing a CLUT entry recolors existing pixels.
        port_emit(0x598f, 0x4879, 0x0010, 0x1000, 0xaa33, 0x201f, 0x2800)
        port_emit(0xb885)
        port_failures.append(len(port_words)); port_emit(0x6700, 0)
        port_emit(0x33c4, 0x0010, 0x1600, 0x23fc, 0x1234, 0x5678, 0x0010, 0x1602)
        port_emit(0x33fc, 0x9abc, 0x0010, 0x1606)
        port_emit(0x3f3c, 0xffff, 0x3f3c, 0, 0x4879, 0x0010, 0x1600, 0xaa3f)
        port_emit(0x2f04, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x1234, 0x0010, 0x1610); port_equal()
        port_emit(0x0c79, 0x5678, 0x0010, 0x1612); port_equal()
        port_emit(0x0c79, 0x9abc, 0x0010, 0x1614); port_equal()
        port_emit(0x3f3c, 24, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0x1234, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0x5678, 0x0010, 0x1032); port_equal()
        port_emit(0x0c79, 0x9abc, 0x0010, 0x1034); port_equal()
        port_emit(0x598f, 0x4879, 0x0010, 0x1610, 0xaa33, 0x201f, 0xb084); port_equal()
        # Indexed CopyBits continues to use the updated screen palette.
        port_emit(0x23fc, 0x0010, 0x1400, 0x0010, 0x1300)
        port_emit(0x33fc, 0x8002, 0x0010, 0x1304)
        port_emit(0x42b9, 0x0010, 0x1306, 0x23fc, 1, 2, 0x0010, 0x130a)
        port_emit(0x33fc, 8, 0x0010, 0x1320, 0x33fc, 1, 0x0010, 0x1322)
        port_emit(0x33fc, 8, 0x0010, 0x1324)
        port_emit(0x226c, 2, 0x2251, 0x2029, 42, 0x23c0, 0x0010, 0x132a)
        port_emit(0x13c4, 0x0010, 0x1400, 0x13c4, 0x0010, 0x1401)
        port_emit(0x42b9, 0x0010, 0x1410, 0x23fc, 1, 2, 0x0010, 0x1414)
        port_emit(0x23fc, 30, 30, 0x0010, 0x1420, 0x23fc, 31, 32, 0x0010, 0x1424)
        port_emit(0x4879, 0x0010, 0x1300, 0x486c, 2)
        port_emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420)
        port_emit(0x3f3c, 0, 0x42a7, 0xa8ec)
        port_emit(0x3f3c, 30, 0x3f3c, 30, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0x1234, 0x0010, 0x1030); port_equal()
        port_emit(0x0c79, 0x5678, 0x0010, 0x1032); port_equal()
        port_emit(0x0c79, 0x9abc, 0x0010, 0x1034); port_equal()
        # The sequential form restores the original red entry.
        port_emit(0x23fc, 0xffff, 0, 0x0010, 0x1602, 0x33fc, 0, 0x0010, 0x1606)
        port_emit(0x3f04, 0x3f3c, 0, 0x4879, 0x0010, 0x1600, 0xaa3f)
        port_emit(0x3f3c, 24, 0x3f3c, 25, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        # A count of one changes two entries in both addressing modes.
        port_emit(0x33fc, 12, 0x0010, 0x1600, 0x23fc, 0x1111, 0x2222, 0x0010, 0x1602)
        port_emit(0x33fc, 0x3333, 0x0010, 0x1606, 0x33fc, 13, 0x0010, 0x1608)
        port_emit(0x23fc, 0x4444, 0x5555, 0x0010, 0x160a, 0x33fc, 0x6666, 0x0010, 0x160e)
        port_emit(0x3f3c, 10, 0x3f3c, 1, 0x4879, 0x0010, 0x1600, 0xaa3f)
        port_emit(0x2f3c, 0, 10, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x1111, 0x0010, 0x1610); port_equal()
        port_emit(0x2f3c, 0, 11, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x4444, 0x0010, 0x1610); port_equal()
        port_emit(0x3f3c, 0xffff, 0x3f3c, 1, 0x4879, 0x0010, 0x1600, 0xaa3f)
        port_emit(0x2f3c, 0, 12, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x1111, 0x0010, 0x1610); port_equal()
        port_emit(0x2f3c, 0, 13, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x4444, 0x0010, 0x1610); port_equal()
        # SetEntries may read colors edited in the screen's own color table.
        port_emit(0x2043, 0x2050, 0x2268, 42, 0x2251)
        port_emit(0x237c, 0x9999, 0xaaaa, 114, 0x337c, 0xbbbb, 118)
        port_emit(0x3f3c, 13, 0x3f3c, 0, 0x4869, 112, 0xaa3f)
        port_emit(0x2f3c, 0, 13, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x9999, 0x0010, 0x1610); port_equal()
        port_emit(0x0c79, 0xaaaa, 0x0010, 0x1612); port_equal()
        port_emit(0x0c79, 0xbbbb, 0x0010, 0x1614); port_equal()
        port_emit(0x598f, 0xaa28, 0x201f, 0x598f, 0xaa28, 0x221f, 0xb081)
        port_failures.append(len(port_words)); port_emit(0x6700, 0)
        # Rebuild the current device inverse table after a direct CLUT edit.
        port_emit(0x2043, 0x2050, 0x2268, 42, 0x2251)
        port_emit(0x237c, 0x1111, 0x2222, 114, 0x337c, 0x3333, 118)
        port_emit(0x598f, 0xaa28, 0x201f, 0x2280)
        port_emit(0x42a7, 0x42a7, 0x4267, 0xaa39)
        port_emit(0x554f, 0xaa40, 0x301f, 0x4a40); port_equal()
        port_emit(0x2f3c, 0, 13, 0x4879, 0x0010, 0x1610, 0xaa34)
        port_emit(0x0c79, 0x1111, 0x0010, 0x1610); port_equal()
        port_emit(0x204c, 0xa01f, 0x0c40, 0xff91); port_equal()
        port_emit(0x303c, 0xa873, 0xa746, 0x2648, 0x2f0c, 0x4e93)
        port_emit(0x4879, 0x0010, 0x1500, 0xa874)
        port_emit(0x2039, 0x0010, 0x1500, 0xb082); port_equal()
        # SetOrigin changes the port and visible region but not the clip.
        port_emit(0x3f3c, 20, 0x3f3c, 30, 0xa878)
        port_emit(0x0cac, 30, 20, 16); port_equal()
        port_emit(0x0cac, 510, 660, 20); port_equal()
        port_emit(0x226c, 2, 0x2251, 0x0ca9, 30, 20, 6); port_equal()
        port_emit(0x226c, 24, 0x2251, 0x0ca9, 30, 20, 2); port_equal()
        port_emit(0x226c, 28, 0x2251, 0x0ca9, 0, 0, 2); port_equal()
        # Local and global points are inverse translations.
        port_emit(0x23fc, 40, 30, 0x0010, 0x1700)
        port_emit(0x4879, 0x0010, 0x1700, 0xa870)
        port_emit(0x0cb9, 10, 10, 0x0010, 0x1700); port_equal()
        port_emit(0x4879, 0x0010, 0x1700, 0xa871)
        port_emit(0x0cb9, 40, 30, 0x0010, 0x1700); port_equal()
        port_emit(0x23fc, 30, 20, 0x0010, 0x1530, 0x23fc, 510, 660, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 0xffff, 0, 0x0010, 0x1000, 0x33fc, 0, 0x0010, 0x1004)
        for x, y in ((30, 40), (31, 41), (32, 42)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1000, 0xaa16)
        # Clip a painted rectangle in local coordinates.
        port_emit(0x42b9, 0x0010, 0x1710, 0x33fc, 0, 0x0010, 0x1714)
        port_emit(0x4879, 0x0010, 0x1710, 0xaa14)
        port_emit(0x23fc, 40, 30, 0x0010, 0x1530, 0x23fc, 41, 31, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 40, 30, 0x0010, 0x1510, 0x23fc, 42, 32, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        # CopyBits also uses the translated destination and clip.
        port_emit(0x23fc, 42, 32, 0x0010, 0x1530, 0x23fc, 43, 33, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 0x0010, 0x1060, 0x0010, 0x1040)
        port_emit(0x33fc, 2, 0x0010, 0x1044, 0x42b9, 0x0010, 0x1046)
        port_emit(0x23fc, 1, 1, 0x0010, 0x104a, 0x33fc, 0x8000, 0x0010, 0x1060)
        port_emit(0x42b9, 0x0010, 0x1410, 0x23fc, 1, 1, 0x0010, 0x1414)
        port_emit(0x23fc, 42, 32, 0x0010, 0x1420, 0x23fc, 43, 33, 0x0010, 0x1424)
        port_emit(0x4879, 0x0010, 0x1040, 0x486c, 2)
        port_emit(0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420, 0x3f3c, 0, 0x42a7, 0xa8ec)
        # A nonrectangular clip uses local coordinates even when the screen origin is shifted.
        port_emit(0x23fc, 30, 20, 0x0010, 0x1530, 0x23fc, 510, 660, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 0xffff, 0xffff, 0x0010, 0x1020, 0x33fc, 0xffff, 0x0010, 0x1024)
        for x, y in ((40, 50), (43, 50), (40, 53), (43, 53)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1580)
        port_emit(0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1584)
        port_emit(0x2f39, 0x0010, 0x1580, 0x3f3c, 40, 0x3f3c, 50,
                  0x3f3c, 42, 0x3f3c, 52, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1584, 0x3f3c, 42, 0x3f3c, 52,
                  0x3f3c, 44, 0x3f3c, 54, 0xa8de)
        port_emit(0x2f39, 0x0010, 0x1580, 0x2f39, 0x0010, 0x1584,
                  0x2f39, 0x0010, 0x1580, 0xa8e5)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa879)
        port_emit(0x4879, 0x0010, 0x1000, 0xaa14)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8d3)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        for x, y, blue in ((40, 50, 0), (43, 50, 0xffff),
                           (40, 53, 0xffff), (43, 53, 0)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, blue, 0x0010, 0x1034); port_equal()
        # PaintRgn respects a separate clipping region.
        for x, y in ((40, 50), (43, 53)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1020, 0xaa16)
        port_emit(0x2f39, 0x0010, 0x1584, 0xa879)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8d3)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        for x, y, blue in ((40, 50, 0xffff), (43, 53, 0)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, blue, 0x0010, 0x1034); port_equal()
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8d9, 0x2f39, 0x0010, 0x1584, 0xa8d9)
        port_emit(0x4879, 0x0010, 0x1710, 0xaa14)
        port_emit(0x3f3c, 0, 0x3f3c, 0, 0xa878)
        for x, y, red in ((10, 10, 0), (11, 11, 0xffff), (12, 12, 0)):
            port_emit(0x3f3c, x, 0x3f3c, y, 0x4879, 0x0010, 0x1030, 0xaa17)
            port_emit(0x0c79, red, 0x0010, 0x1030); port_equal()
        # A second port must not inherit the first port's negative origin.
        port_emit(0x3f3c, 0xffec, 0x3f3c, 0xffe2, 0xa878)
        port_emit(0x23fc, 0xffe2, 0xffec, 0x0010, 0x1530)
        port_emit(0x23fc, 450, 620, 0x0010, 0x1534, 0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 0, 0, 0x0010, 0x1700, 0x4879, 0x0010, 0x1700, 0xa870)
        port_emit(0x0cb9, 30, 20, 0x0010, 0x1700); port_equal()
        port_emit(0x706c, 0xa11e, 0x2648, 0x2f0b, 0xaa00)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x2f0c, 0xa873)
        port_emit(0x3f3c, 0xfff6, 0x3f3c, 0xffec, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0, 0x0010, 0x1030); port_equal()
        # Line drawing and desktop repainting restore the appropriate origin.
        port_emit(0x3f3c, 0xfffa, 0x3f3c, 0xfff0, 0x4879, 0x0010, 0x1000, 0xaa16)
        port_emit(0x3f3c, 0xfffa, 0x3f3c, 0xfff0, 0xa893)
        port_emit(0x3f3c, 0xfffb, 0x3f3c, 0xfff0, 0xa891)
        port_emit(0x598f, 0xa8d8, 0x205f, 0x23c8, 0x0010, 0x1580)
        port_emit(0x2f08, 0x3f3c, 0, 0x3f3c, 20, 0x3f3c, 1, 0x3f3c, 21, 0xa8de)
        port_emit(0x42a7, 0x2f39, 0x0010, 0x1580, 0xa90d)
        port_emit(0x2f39, 0x0010, 0x1580, 0xa8d9)
        port_emit(0x3f3c, 0xfffa, 0x3f3c, 0xfff0, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x2f0b, 0xaa02, 0x204b, 0xa01f, 0x0c40, 0); port_equal()
        port_emit(0x3f3c, 0, 0x3f3c, 0, 0xa878)
        # A window-sized port rectangle has a different origin from its bitmap.
        port_emit(0x297c, 1, 2, 16, 0x297c, 101, 102, 20)
        port_emit(0x3f3c, 12, 0x3f3c, 21, 0xa878)
        port_emit(0x0cac, 21, 12, 16); port_equal()
        port_emit(0x0cac, 121, 112, 20); port_equal()
        port_emit(0x226c, 2, 0x2251, 0x0ca9, 20, 10, 6); port_equal()
        port_emit(0x0ca9, 500, 650, 10); port_equal()
        port_emit(0x226c, 24, 0x2251, 0x0ca9, 20, 10, 2); port_equal()
        port_emit(0x0ca9, 500, 650, 6); port_equal()
        port_emit(0x226c, 28, 0x2251, 0x0ca9, 0xffe2, 0xffec, 2); port_equal()
        port_emit(0x0cac, 0xfff0, 0xfffb, 48); port_equal()
        port_emit(0x23fc, 30, 20, 0x0010, 0x1700, 0x4879, 0x0010, 0x1700, 0xa870)
        port_emit(0x0cb9, 10, 10, 0x0010, 0x1700); port_equal()
        port_emit(0x4879, 0x0010, 0x1700, 0xa871)
        port_emit(0x0cb9, 30, 20, 0x0010, 0x1700); port_equal()
        port_emit(0x23fc, 20, 10, 0x0010, 0x1530, 0x23fc, 500, 650, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x3f3c, 20, 0x3f3c, 30, 0x4879, 0x0010, 0x1000, 0xaa16)
        port_emit(0x23fc, 30, 20, 0x0010, 0x1530, 0x23fc, 31, 21, 0x0010, 0x1534)
        port_emit(0x4879, 0x0010, 0x1530, 0xa87b)
        port_emit(0x23fc, 30, 20, 0x0010, 0x1510, 0x23fc, 32, 22, 0x0010, 0x1514)
        port_emit(0x4879, 0x0010, 0x1510, 0xa8a2)
        port_emit(0x3f3c, 2, 0x3f3c, 1, 0xa878)
        port_emit(0x3f3c, 10, 0x3f3c, 10, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0, 0x0010, 0x1030); port_equal()
        port_emit(0x3f3c, 11, 0x3f3c, 11, 0x4879, 0x0010, 0x1030, 0xaa17)
        port_emit(0x0c79, 0xffff, 0x0010, 0x1030); port_equal()
        port_emit(0x42ac, 16, 0x297c, 480, 640, 20)
        for index in range(8):
            if index % 3 == 1:
                port_emit(0x303c, 0xa87d, 0xa746, 0x2f0c, 0x4e90)
            else:
                port_emit(0x2f0c, 0xa87d if index % 3 == 0 else 0xaa02)
            port_emit(0x2f0c, 0xaa00)
        port_emit(0x2f0c, 0xaa02, 0x204c, 0xa01f, 0x0c40, 0); port_equal()
        port_emit(0xa9f4)
        port_failure = len(port_words)
        port_emit(0xafff)
        for at in port_failures:
            port_words[at + 1] = (port_failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(port_words), *port_words)))
        for jit in ("1", "0"):
            env["COCAINE_JIT"] = jit
            port = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "2500", program],
                                  env=env, capture_output=True, text=True, timeout=180)
            assert port.returncode == 0, port.stderr

        port_setup = [0x486d, 0xffc0, 0xa86e, 0x706c, 0xa11e, 0x2848, 0x2f0c, 0xaa00]
        for suffix, message in [
            ([0x2f0c, 0xaa00], "already open 68k color port"),
            ([0x3f3c, 32767, 0x3f3c, 0, 0xa878], "unsupported 68k color-port origin"),
            ([0x42ac, 24, 0x2f0c, 0xaa02], "modified 68k color-port handle"),
            ([0x2f0c, 0xaa02, 0x2f0c, 0xaa02], "already closed 68k color port"),
            ([0x226c, 58, 0x2251, 0x4229, 14, 0x4879, 0x0010, 0x1510, 0xa8a2],
             "unsupported 68k rectangle drawing pattern"),
            ([0x397c, 16, 56, 0x4879, 0x0010, 0x1510, 0xa8a2],
             "unsupported 68k rectangle drawing port state"),
            ([0x397c, 0, 56, 0x4879, 0x0010, 0x1510, 0xa8a2],
             "unsupported 68k rectangle drawing port state"),
            ([0x4879, 0x0010, 0x1510, 0x4879, 0x0010, 0x1561, 0xa8a5],
             "invalid 68k fill pattern pointer"),
            ([0x226c, 28, 0x2251, 0x32bc, 12, 0x4879, 0x0010, 0x1510, 0xa87b],
             "invalid 68k region allocation"),
            ([0x4879, 0x0010, 0x1540, 0xa879], "invalid 68k region data"),
            ([0x3f3c, 255, 0x3f3c, 1, 0x4879, 0x0010, 0x1600, 0xaa3f],
             "invalid 68k SetEntries arguments"),
            ([0x33fc, 256, 0x0010, 0x1600, 0x3f3c, 0xffff, 0x3f3c, 0,
              0x4879, 0x0010, 0x1600, 0xaa3f], "invalid 68k SetEntries color index"),
        ]:
            bad_words = port_setup + suffix
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bad_words), *bad_words)))
            bad = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                 env=env, capture_output=True, text=True, timeout=180)
            assert bad.returncode == 126 and message in bad.stderr, bad.stderr

        copy_call = [0x4879, 0x0010, 0x1300, 0x486c, 2,
                     0x4879, 0x0010, 0x1410, 0x4879, 0x0010, 0x1420,
                     0x3f3c, 0, 0x42a7, 0xa8ec]
        for mutation, message in [
            ([0x23fc, 0x0010, 0x1380, 0x0010, 0x1540,
              0x33fc, 12, 0x0010, 0x1380],
             "invalid 68k region"),
            ([0x23fc, 0x0010, 0x1380, 0x0010, 0x132a,
              0x23fc, 0x0010, 0x2000, 0x0010, 0x1380,
              0x33fc, 256, 0x0010, 0x2006],
             "unsupported or invalid 68k CopyBits color table"),
            ([0x33fc, 16, 0x0010, 0x1320], "unsupported 68k CopyBits pixel map"),
            ([0x33fc, 4, 0x0010, 0x1320, 0x33fc, 4, 0x0010, 0x1324,
              0x33fc, 5, 0x0010, 0x130c],
             "unsupported or invalid 68k CopyBits bitmap or rectangles"),
        ]:
            call = copy_call[:]
            if message == "invalid 68k region":
                call[-2:] = [0x4879, 0x0010, 0x1540, 0xa8ec]
            negative = device_words[:failure - 1] + mutation + call + [0xafff]
            for at in failures:
                negative[at + 1] = (len(negative) - 1 - at - 1) * 2
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(negative), *negative)))
            bad = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000", program],
                                 env=env, capture_output=True, text=True, timeout=180)
            assert bad.returncode == 126 and message in bad.stderr, bad.stderr
        negative_devices = [
            ([0x486d, 0xffc0, 0xa86e, 0x598f, 0x42a7, 0xaa27],
             "invalid 68k GetMaxDevice stack or rectangle"),
            ([0x486d, 0xffc0, 0xa86e, 0x598f, 0x4879, 0x0010, 0x1001, 0xaa27],
             "invalid 68k GetMaxDevice stack or rectangle"),
            ([0x486d, 0xffc0, 0xa86e, 0x558f, 0x4878, 1, 0x3f3c, 8,
              0x4267, 0x3f3c, 1, 0x303c, 0x0a14, 0xaaa2],
             "invalid or unsupported 68k HasDepth graphics device"),
            ([0x2e7c, 0x00ff, 0xfff6, 0x303c, 0x0a14, 0xaaa2],
             "invalid 68k HasDepth stack"),
            ([0x486d, 0xffc0, 0xa86e, 0x598f, 0x2f3c, 0, 1, 0xaa2b],
             "invalid or unsupported 68k graphics device"),
            ([0x486d, 0xffc0, 0xa86e, 0x598f, 0xaa2a, 0x205f, 0x2250,
              0x2269, 22, 0x2251, 0x2069, 42, 0x2050, 0x5268, 6,
              0x598f, 0x4879, 0x0010, 0x1000, 0xaa33],
             "modified 68k QuickDraw device or color table"),
            ([0x486d, 0xffc0, 0xa86e, 0x42a7, 0xa873, 0x3f3c, 3, 0x3f3c, 4,
              0x4879, 0x0010, 0x1000, 0xaa16],
             "invalid 68k color port bounds"),
            ([0x42a7, 0x42a7, 0x42a7, 0x42a7, 0x3f3c, 8, 0x42a7, 0xa8ec],
             "unsupported or invalid 68k CopyBits arguments"),
        ]
        for bad_words, message in negative_devices:
            with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
                resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(bad_words),
                                                                 *bad_words)))
            bad = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                 env=env, capture_output=True, text=True, timeout=180)
            assert bad.returncode == 126 and message in bad.stderr, bad.stderr
        invalid_words = [0x486d, 0xffc0, 0xa86e,
                         0x2f3c, 0, 256, 0x4879, 0x0010, 0x1010, 0xaa34]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(invalid_words),
                                                             *invalid_words)))
        invalid = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                 env=env, capture_output=True, text=True, timeout=180)
        assert invalid.returncode == 126 and "color index" in invalid.stderr, invalid.stderr
        invalid_words = [0x486d, 0xffc0, 0xa86e, 0x598f, 0x2f3c, 0x0010, 0x1001, 0xaa33]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(invalid_words),
                                                             *invalid_words)))
        invalid = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100", program],
                                 env=env, capture_output=True, text=True, timeout=180)
        assert invalid.returncode == 126 and "RGBColor pointer" in invalid.stderr, invalid.stderr

        # Exercise the real window-server path, including subsequent direct
        # framebuffer writes and a palette change without another draw trap.
        present_words = [
            0x486d, 0xffc0, 0xa86e, 0x598f, 0xaa2a, 0x205f, 0x2250,
            0x2269, 22, 0x2251, 0x2451,
            0x23fc, 0xffff, 0, 0x0010, 0x1000, 0x33fc, 0, 0x0010, 0x1004,
            0x598f, 0x4879, 0x0010, 0x1000, 0xaa33, 0x201f, 0x2a00, 0x1540, 6410,
            0x42b9, 0x0010, 0x1020, 0x33fc, 0xffff, 0x0010, 0x1024,
            0x598f, 0x4879, 0x0010, 0x1020, 0xaa33, 0x201f, 0x2c00,
            0x7e00, 0x5287, 0x0c87, 0, 5000, 0x66f6,
            0x1546, 6411,
            0x33c5, 0x0010, 0x1600, 0x23fc, 0, 0xffff, 0x0010, 0x1602,
            0x33fc, 0, 0x0010, 0x1606,
            0x3f3c, 0xffff, 0x3f3c, 0, 0x4879, 0x0010, 0x1600, 0xaa3f,
            0x60fe,
        ]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(present_words), *present_words)))
        for jit in ("1", "0"):
            shot = os.path.join(directory, "display-" + jit + ".raw")
            present_env = env.copy()
            present_env.update(COCAINE_CLASSIC_PRESENT="1", COCAINE_JIT=jit,
                               COCAINE_DISPLAY="640x480", COCAINE_SCRIPT="wait 4; shot " + shot)
            process = subprocess.Popen([exe, "--sysroot", sysroot, "--max-insns", "1000000000", program],
                                       env=present_env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                deadline = time.monotonic() + 60
                while not os.path.exists(shot) and process.poll() is None and time.monotonic() < deadline:
                    time.sleep(0.1)
            finally:
                if process.poll() is None:
                    process.terminate()
                _, error = process.communicate(timeout=30)
            assert os.path.exists(shot), error.decode(errors="replace")
            with open(shot, "rb") as display:
                pixels = display.read()
            assert len(pixels) == 640 * 480 * 4
            green = pixels[(10 * 640 + 10) * 4:(10 * 640 + 10) * 4 + 4]
            blue = pixels[(10 * 640 + 11) * 4:(10 * 640 + 11) * 4 + 4]
            assert green[1:] == bytes((0, 255, 0)), (green, error)
            assert blue[1:] == bytes((0, 0, 255)), (blue, error)

        exiting_words = present_words[:-1] + [0xa9f4]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(exiting_words), *exiting_words)))
        present_env.pop("COCAINE_SCRIPT")
        exited = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "100000", program],
                                env=present_env, capture_output=True, timeout=180)
        assert exited.returncode == 0, exited.stderr.decode(errors="replace")

        # Mouse and keyboard events travel from the viewer through Leopard's
        # Event Manager into the 68k EventRecord, with peek/dequeue semantics.
        input_words = [0x486d, 0xffc0, 0xa86e, 0x706c, 0xa11e, 0x2848, 0x2f0c, 0xaa00]
        input_failures = []

        def input_emit(*values):
            input_words.extend(values)

        def input_equal():
            input_failures.append(len(input_words))
            input_emit(0x6600, 0)

        def input_args(mask):
            input_emit(0x558f, 0x3f3c, mask, 0x4879, 0x0010, 0x1800)

        def input_retry(start, condition):
            branch = len(input_words)
            input_emit(condition, ((start - branch - 1) * 2) & 0xffff)

        # A null event and GetMouse must follow motion even before any mouse
        # event is dequeued, and Button must reflect the current button state.
        start = len(input_words)
        input_args(0)
        input_emit(0xa971, 0x301f, 0x0cb9, 140, 150, 0x0010, 0x180a)
        input_retry(start, 0x6600)
        input_emit(0x4879, 0x0010, 0x1900, 0xa972)
        input_emit(0x0cb9, 140, 150, 0x0010, 0x1900); input_equal()
        input_emit(0x3f3c, 20, 0x3f3c, 30, 0xa878)
        input_emit(0x297c, 5, 7, 16, 0x297c, 105, 107, 20)
        input_emit(0x4879, 0x0010, 0x1900, 0xa972)
        input_emit(0x0cb9, 170, 170, 0x0010, 0x1900); input_equal()
        input_emit(0x297c, 30, 20, 16, 0x297c, 510, 660, 20)
        input_emit(0x3f3c, 0, 0x3f3c, 0, 0xa878)
        input_emit(0x558f, 0xa974, 0x101f, 0x4a00); input_equal()
        start = len(input_words)
        input_emit(0x558f, 0xa974, 0x101f, 0x4a00)
        input_retry(start, 0x6700)
        input_args(0)
        input_emit(0xa971, 0x301f, 0x4a40); input_equal()
        input_emit(0x3039, 0x0010, 0x180e, 0x0240, 0x0080); input_equal()
        start = len(input_words)
        input_emit(0x558f, 0xa974, 0x101f, 0x4a00)
        input_retry(start, 0x6600)
        input_args(0)
        input_emit(0xa970, 0x301f, 0x4a40); input_equal()
        input_emit(0x3039, 0x0010, 0x180e, 0x0240, 0x0080, 0x0c40, 0x0080); input_equal()

        for what, v, h in ((1, 140, 150), (2, 140, 150),
                           (1, 100, 100), (2, 100, 100),
                           (3, 100, 100), (4, 100, 100)):
            if what == 3:
                # KeyMap is sampled while the key is held and again on release.
                for condition in (0x6700, 0x6600):
                    start = len(input_words)
                    input_emit(0x4879, 0x0010, 0x1920, 0xa976)
                    input_emit(0x0839, 0, 0x0010, 0x1920)
                    input_retry(start, condition)
            mask = 1 << what
            start = len(input_words)
            input_args(mask)
            input_emit(0xa971, 0x301f, 0x4a40)
            branch = len(input_words)
            input_emit(0x6700, ((start - branch - 1) * 2) & 0xffff)
            input_emit(0x0c79, what, 0x0010, 0x1800); input_equal()
            input_emit(0x0cb9, v, h, 0x0010, 0x180a); input_equal()
            if what in (3, 4):
                input_emit(0x0c39, 0x61, 0x0010, 0x1805); input_equal()
            input_args(mask)
            input_emit(0xa971, 0x101f, 0x0c00, 1); input_equal()
            input_emit(0x0c79, what, 0x0010, 0x1800); input_equal()
            input_args(mask)
            input_emit(0xa970, 0x101f, 0x0c00, 1); input_equal()
            input_emit(0x0c79, what, 0x0010, 0x1800); input_equal()
            input_args(0)
            input_emit(0xa971, 0x301f, 0x4a40); input_equal()
            input_emit(0x0c79, 0, 0x0010, 0x1800); input_equal()
        input_emit(0xa9f4)
        input_failure = len(input_words)
        input_emit(0xafff)
        for at in input_failures:
            input_words[at + 1] = (input_failure - at - 1) * 2
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(input_words), *input_words)))
        for jit in ("1", "0"):
            input_env = env.copy()
            input_env.update(COCAINE_CLASSIC_PRESENT="1", COCAINE_JIT=jit,
                             COCAINE_DISPLAY="640x480",
                             COCAINE_SCRIPT=("wait 4; move 150 140; wait 1; down 150 140; "
                                             "wait 2; up 150 140; wait 1; click 100 100; "
                                             "wait 2; key 0 0"))
            inputs = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000000000", program],
                                    env=input_env, capture_output=True, text=True, timeout=120)
            assert inputs.returncode == 0, inputs.stderr

        # A real key event wakes a sleeping WaitNextEvent and is consumed.
        wait_words = [
            0x486d, 0xffc0, 0xa86e, 0x706c, 0xa11e, 0x2848, 0x2f0c, 0xaa00,
            0x558f, 0x3f3c, 8, 0x4879, 0x0010, 0x1800,
            0x2f3c, 0, 600, 0x42a7, 0xa860, 0x101f, 0x0c00, 1, 0x6616,
            0x0c79, 3, 0x0010, 0x1800, 0x660c,
            0x0c39, 0x61, 0x0010, 0x1805, 0x6602,
            0xa9f4, 0xafff,
        ]
        with open(program + "/..namedfork/rsrc", "wb") as resource_fork:
            resource_fork.write(fork(code1_body=struct.pack(">%dH" % len(wait_words), *wait_words)))
        for jit in ("1", "0"):
            input_env = env.copy()
            input_env.update(COCAINE_CLASSIC_PRESENT="1", COCAINE_JIT=jit,
                             COCAINE_DISPLAY="640x480", COCAINE_SCRIPT="wait 4; key 0 0")
            inputs = subprocess.run([exe, "--sysroot", sysroot, "--max-insns", "1000000", program],
                                    env=input_env, capture_output=True, text=True, timeout=40)
            assert inputs.returncode == 0, inputs.stderr
