import ctypes
import fcntl
import os

lib = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
lib.sem_open.restype = ctypes.c_void_p
lib.sem_open.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_uint]
for function in (lib.sem_close, lib.sem_wait, lib.sem_trywait, lib.sem_post):
    function.argtypes = [ctypes.c_void_p]
lib.sem_unlink.argtypes = [ctypes.c_char_p]
lib.__error.restype = ctypes.POINTER(ctypes.c_int)

name = "/cocaine-test-%d" % os.getpid()
failed = ctypes.c_void_p(-1).value
sem = lib.sem_open(name, os.O_CREAT | os.O_EXCL, 0600, 0)
assert sem != failed
try:
    assert lib.sem_open(name, os.O_CREAT | os.O_EXCL, 0600, 0) == failed
    assert lib.__error()[0] == 17
    assert lib.sem_trywait(sem) == -1 and lib.__error()[0] == 35
    pid = os.fork()
    if pid == 0:
        other = lib.sem_open(name, 0, 0, 0)
        if other == failed or lib.sem_post(other) or lib.sem_close(other):
            os._exit(1)
        os._exit(0)
    assert lib.sem_wait(sem) == 0
    assert os.waitpid(pid, 0)[1] == 0
    assert lib.sem_post(sem) == 0
    assert lib.sem_trywait(sem) == 0
    for duplicate in (os.dup(sem), fcntl.fcntl(sem, fcntl.F_DUPFD, 0)):
        assert lib.sem_post(duplicate) == 0
        assert lib.sem_trywait(sem) == 0
        assert lib.sem_close(duplicate) == 0
    fd = os.open("/dev/null", os.O_RDONLY)
    os.dup2(sem, fd)
    assert lib.sem_post(fd) == 0
    assert lib.sem_trywait(sem) == 0
    assert lib.sem_close(fd) == 0
    other = lib.sem_open(name, 0, 0, 0)
    assert other != failed
    fd = os.open("/dev/null", os.O_RDONLY)
    os.dup2(fd, other)
    assert lib.sem_post(other) == -1 and lib.__error()[0] == 9
    os.close(other)
    os.close(fd)
    assert lib.sem_unlink(name) == 0
    assert lib.sem_open(name, 0, 0, 0) == failed and lib.__error()[0] == 2
finally:
    lib.sem_close(sem)
    lib.sem_unlink(name)
assert lib.sem_close(sem) == -1 and lib.__error()[0] == 9
assert lib.sem_open("x" * 31, 0, 0, 0) == failed and lib.__error()[0] == 63
print "semaphore ok"
