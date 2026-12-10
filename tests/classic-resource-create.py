"""Exercise 68k resource-file creation against Leopard's File Manager."""
import os
import shutil
import struct
import subprocess
import sys

from classic_test_support import fork

exe = os.path.abspath(sys.argv[1])
root = os.path.abspath(sys.argv[2])
if not os.path.isfile(os.path.join(root, "usr/bin/python2.5")):
    sys.exit(77)

private_library = os.path.join(root, os.path.expanduser("~/Library").lstrip("/"))
os.makedirs(private_library, exist_ok=True)
directory = os.path.join(private_library, ".classic-resource-create-%d" % os.getpid())
os.mkdir(directory)
try:
    child = os.path.join(directory, "Child")
    os.mkdir(child)
    program = os.path.join(directory, "guest")
    open(program, "wb").close()
    existing = fork(extra=[(7, bytes.fromhex("12345678"), 0)])
    words = []
    failures = []

    def emit(*values):
        words.extend(values)

    def check(branch=0x6600):
        failures.append(len(words))
        emit(branch, 0)

    def name(address, value):
        data = bytes([len(value)]) + value
        for offset, byte in enumerate(data):
            emit(0x13fc, byte, address >> 16, (address + offset) & 0xffff)

    def create(address, error):
        emit(0x4879, address >> 16, address & 0xffff, 0xa9b1,
             0x554f, 0xa9af, 0x301f, 0x0c40, error & 0xffff)
        check()

    def open_resource(address, expected):
        emit(0x554f, 0x4879, address >> 16, address & 0xffff,
             0xa997, 0x301f, 0x0c40, expected & 0xffff)
        check()

    def create_spec(address, error):
        emit(0x4879, address >> 16, address & 0xffff,
             0x2f3c, 0x5445, 0x5354, 0x2f3c, 0x5445, 0x5854,
             0x3f3c, 0, 0x700e, 0xaa52,
             0x554f, 0xa9af, 0x301f, 0x0c40, error & 0xffff)
        check()

    new = 0x101100
    data_only = 0x101140
    has_resource = 0x101180
    missing_parent = 0x1011c0
    empty = 0x101200
    child_name = 0x101240
    inside = 0x101280
    for address, value in ((new, b":created"), (data_only, b":dataonly"),
                           (has_resource, b":existing"),
                           (missing_parent, b":missing:new"), (empty, b""),
                           (child_name, b":Child"), (inside, b":inside")):
        name(address, value)
    open_resource(new, -1)
    emit(0x0c78, 0xffd5, 0x0a60)
    check()
    create(new, 0)
    emit(0x0c78, 2, 0x0a5a)  # creation does not change CurResFile
    check()
    open_resource(new, 3)
    emit(0x0c78, 0, 0x0a60)
    check()
    create(new, -48)
    create(data_only, 0)
    create(has_resource, -48)
    create(missing_parent, -120)
    create(empty, -37)
    emit(0x207c, 0x0010, 0x1000,
         0x217c, child_name >> 16, child_name & 0xffff, 18,
         0x4268, 22, 0x42a8, 28, 0x42a8, 48, 0x7001, 0xa060, 0x4a40)
    check()
    emit(0x3628, 22, 0x42a8, 18, 0xa215, 0x4a40)
    check()
    create(inside, 0)
    open_resource(inside, 4)
    create(inside, -48)
    # FSpCreateResFile resolves a virtual WD in the specification itself.
    spec = 0x101400
    emit(0x33c3, 0x0010, 0x1400, 0x42b9, 0x0010, 0x1402)
    name(spec + 6, b"specfile")
    create_spec(spec, 0)
    create_spec(spec, -48)
    emit(0x554f, 0x4879, 0x0010, 0x1400, 0x1f3c, 1, 0x700d, 0xaa52,
         0x301f, 0x0c40, 0xffff)
    check(0x6700)
    name(spec + 6, b"")
    create_spec(spec, -37)
    name(spec + 6, b"specdata")
    create_spec(spec, 0)
    emit(0x23fc, 0x7fff, 0xffff, 0x0010, 0x1402)
    name(spec + 6, b"missing")
    create_spec(spec, -43)
    emit(0xa9f4)
    for branch in failures:
        words[branch + 1] = (len(words) - branch - 1) * 2
        emit(0xafff)
    env = os.environ.copy()
    env.update(COCAINE_CLASSIC_68K="1", COCAINE_CLASSIC_QD_BRIDGE="1",
               COCAINE_NO_VIEWER="1", COCAINE_DISPLAY="640x480",
               PYTHONDONTWRITEBYTECODE="1")
    env.pop("COCAINE_CLASSIC_PRESENT", None)
    for jit in ("0", "1"):
        for path in (os.path.join(directory, "created"), os.path.join(child, "inside"),
                     os.path.join(child, "specfile"),
                     os.path.join(child, "specdata"),
                     os.path.join(directory, "dataonly"), os.path.join(directory, "existing")):
            if os.path.exists(path):
                os.unlink(path)
        with open(os.path.join(directory, "dataonly"), "wb") as file:
            file.write(b"preserve data")
        with open(os.path.join(child, "specdata"), "wb") as file:
            file.write(b"preserve spec data")
        with open(os.path.join(directory, "existing"), "wb") as file:
            file.write(b"existing data")
        with open(os.path.join(directory, "existing") + "/..namedfork/rsrc", "wb") as resource:
            resource.write(existing)
        with open(program + "/..namedfork/rsrc", "wb") as resource:
            resource.write(fork(code1_body=struct.pack(">%dH" % len(words), *words)))
        env["COCAINE_JIT"] = jit
        command = [exe, "--sysroot", root, "--max-insns", "2000"]
        if os.environ.get("CLASSIC_RESOURCE_TRACE"):
            command.append("--trace")
        result = subprocess.run(command + [program], env=env, capture_output=True,
                                text=True, timeout=120)
        assert result.returncode == 0, result.stderr
        for relative in ("created", "dataonly", "Child/inside", "Child/specfile", "Child/specdata"):
            path = os.path.join(directory, relative)
            assert os.path.isfile(path), relative
            with open(path + "/..namedfork/rsrc", "rb") as resource:
                assert len(resource.read()) > 0, relative
        with open(os.path.join(directory, "dataonly"), "rb") as file:
            assert file.read() == b"preserve data"
        with open(os.path.join(child, "specdata"), "rb") as file:
            assert file.read() == b"preserve spec data"
        with open(os.path.join(directory, "existing"), "rb") as file:
            assert file.read() == b"existing data"
        with open(os.path.join(directory, "existing") + "/..namedfork/rsrc", "rb") as resource:
            assert resource.read() == existing
        for instructions, message in (
                ([0x4879, 0xffff, 0xffff, 0xa9b1], "invalid 68k CreateResFile filename"),
                ([0x4879, 0xffff, 0xffff, 0x42a7, 0x42a7, 0x4267,
                  0x700e, 0xaa52], "invalid 68k FSpCreateResFile argument")):
            with open(program + "/..namedfork/rsrc", "wb") as resource:
                resource.write(fork(code1_body=struct.pack(">%dH" % len(instructions),
                                                          *instructions)))
            invalid = subprocess.run([exe, "--sysroot", root, "--max-insns", "2000", program],
                                     env=env, capture_output=True, text=True, timeout=120)
            assert invalid.returncode != 0 and message in invalid.stderr, invalid.stderr
    print("68k resource-file creation passed")
finally:
    shutil.rmtree(directory)
