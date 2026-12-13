# POSIX asynchronous I/O through Leopard's C library, as QuickTime reads
# movie data: aio_read/aio_write/aio_fsync, collected with aio_error,
# aio_suspend and aio_return, and lio_listio, with their errors.
import ctypes, os, shutil, tempfile, threading

lib = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
lib.__error.restype = ctypes.POINTER(ctypes.c_int)
errno = lambda: lib.__error().contents.value

class Sigevent(ctypes.Structure):
    _fields_ = [("notify", ctypes.c_int), ("signo", ctypes.c_int), ("value", ctypes.c_int),
                ("function", ctypes.c_void_p), ("attributes", ctypes.c_void_p)]

class Aiocb(ctypes.Structure):
    _pack_ = 4
    _fields_ = [("fildes", ctypes.c_int), ("offset", ctypes.c_int64), ("buf", ctypes.c_void_p),
                ("nbytes", ctypes.c_size_t), ("reqprio", ctypes.c_int), ("sigevent", Sigevent),
                ("opcode", ctypes.c_int)]

assert ctypes.sizeof(Aiocb) == 48
EINVAL, EFAULT, EBADF, EAGAIN, EINPROGRESS, ENOTSUP = 22, 14, 9, 35, 36, 45
LIO_NOP, LIO_READ, LIO_WRITE, LIO_NOWAIT, LIO_WAIT = 0, 1, 2, 1, 2
SIGEV_SIGNAL, SIGEV_THREAD, SIGUSR1 = 1, 3, 30
O_SYNC, AIO_ALLDONE = 0x80, 1
pcb = ctypes.POINTER(Aiocb)
for name in ("aio_read", "aio_write", "aio_error", "aio_return"):
    getattr(lib, name).argtypes = [pcb]
lib.aio_fsync.argtypes = [ctypes.c_int, pcb]
lib.aio_cancel.argtypes = [ctypes.c_int, pcb]
lib.aio_suspend.argtypes = [ctypes.POINTER(pcb), ctypes.c_int, ctypes.c_void_p]
lib.lio_listio.argtypes = [ctypes.c_int, ctypes.POINTER(pcb), ctypes.c_int, ctypes.c_void_p]
lib.mmap.restype = ctypes.c_void_p
lib.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int64]
lib.munmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t]

def request(fd, offset, buffer, length):
    cb = Aiocb()
    cb.fildes, cb.offset, cb.nbytes = fd, offset, length
    cb.buf = ctypes.cast(buffer, ctypes.c_void_p) if buffer is not None else None
    return cb

def finish(cb):
    while lib.aio_error(ctypes.byref(cb)) == EINPROGRESS:
        assert lib.aio_suspend((pcb * 1)(ctypes.pointer(cb)), 1, None) == 0, errno()
    assert lib.aio_error(ctypes.byref(cb)) == 0
    return lib.aio_return(ctypes.byref(cb))

directory = tempfile.mkdtemp(prefix="cocaine-aio-", dir=os.path.expanduser("~/Library"))
try:
    path = directory + "/data"
    content = "".join(chr(i & 0xff) for i in range(8192))
    open(path, "wb").write(content)
    fd = os.open(path, os.O_RDWR)

    # A read at an offset fills the guest's buffer, and is collected once.
    buffer = ctypes.create_string_buffer(300)
    cb = request(fd, 1000, buffer, 300)
    assert lib.aio_read(ctypes.byref(cb)) == 0, errno()
    assert finish(cb) == 300
    assert buffer.raw == content[1000:1300]
    assert lib.aio_return(ctypes.byref(cb)) == -1 and errno() == EINVAL
    assert lib.aio_error(ctypes.byref(Aiocb())) == -1 and errno() == EINVAL

    # A write, then an fsync on the same block once the write is collected.
    data = ctypes.create_string_buffer("hello", 5)
    cb = request(fd, 5000, data, 5)
    assert lib.aio_write(ctypes.byref(cb)) == 0, errno()
    assert finish(cb) == 5
    assert lib.aio_fsync(O_SYNC, ctypes.byref(cb)) == 0, errno()
    assert finish(cb) == 0
    os.lseek(fd, 5000, 0)
    assert os.read(fd, 5) == "hello"

    # A list, waited for, with a block that does nothing.
    first, second = ctypes.create_string_buffer(16), ctypes.create_string_buffer(32)
    blocks = [request(fd, 0, first, 16), request(fd, 4990, second, 32), request(fd, 0, None, 0)]
    blocks[0].opcode = blocks[1].opcode = LIO_READ
    blocks[2].opcode = LIO_NOP
    listed = (pcb * 3)(*[ctypes.pointer(b) for b in blocks])
    assert lib.lio_listio(LIO_WAIT, listed, 3, None) == 0, errno()
    assert lib.aio_error(ctypes.byref(blocks[0])) == 0 and lib.aio_return(ctypes.byref(blocks[0])) == 16
    assert lib.aio_error(ctypes.byref(blocks[1])) == 0 and lib.aio_return(ctypes.byref(blocks[1])) == 32
    assert first.raw == content[:16]
    assert second.raw == content[4990:5000] + "hello" + content[5005:5022]
    assert lib.aio_error(ctypes.byref(blocks[2])) == -1 and errno() == EINVAL

    # Errors at submission: no buffer, notification by thread (Leopard's
    # kernel refuses it) or by signal (refused here), a closed file.
    assert lib.aio_read(ctypes.byref(request(fd, 0, None, 16))) == -1 and errno() == EFAULT
    cb = request(fd, 0, buffer, 16)
    cb.sigevent.notify = SIGEV_THREAD
    assert lib.aio_read(ctypes.byref(cb)) == -1 and errno() == EINVAL
    cb.sigevent.notify, cb.sigevent.signo = SIGEV_SIGNAL, SIGUSR1
    assert lib.aio_read(ctypes.byref(cb)) == -1 and errno() == ENOTSUP
    assert lib.aio_error(ctypes.byref(cb)) == -1 and errno() == EINVAL
    notify = Sigevent(SIGEV_SIGNAL, SIGUSR1, 0, None, None)
    cb = request(fd, 0, buffer, 16)
    cb.opcode = LIO_READ
    assert lib.lio_listio(LIO_NOWAIT, (pcb * 1)(ctypes.pointer(cb)), 1, ctypes.byref(notify)) == -1
    assert errno() == ENOTSUP and lib.aio_error(ctypes.byref(cb)) == -1 and errno() == EINVAL
    # LIO_WAIT ignores the notification.
    assert lib.lio_listio(LIO_WAIT, (pcb * 1)(ctypes.pointer(cb)), 1, ctypes.byref(notify)) == 0
    assert lib.aio_return(ctypes.byref(cb)) == 16

    # One block twice in a list is refused, and nothing of the list runs.
    cb = request(fd, 0, buffer, 16)
    cb.opcode = LIO_READ
    twice = (pcb * 2)(ctypes.pointer(cb), ctypes.pointer(cb))
    assert lib.lio_listio(LIO_NOWAIT, twice, 2, None) == -1 and errno() == EINVAL
    assert lib.aio_error(ctypes.byref(cb)) == -1 and errno() == EINVAL

    # A buffer unmapped before the read is collected: EFAULT, not a write
    # into whatever the memory has become.
    page = lib.mmap(None, 4096, 3, 0x1002, -1, 0)  # read/write, private anonymous
    assert page not in (None, 0xffffffff), errno()
    cb = request(fd, 0, ctypes.c_void_p(page), 64)
    assert lib.aio_read(ctypes.byref(cb)) == 0, errno()
    assert lib.munmap(page, 4096) == 0
    while lib.aio_error(ctypes.byref(cb)) == EINPROGRESS:
        lib.aio_suspend((pcb * 1)(ctypes.pointer(cb)), 1, None)
    assert lib.aio_error(ctypes.byref(cb)) == EFAULT
    assert lib.aio_return(ctypes.byref(cb)) == -1 and errno() == EFAULT

    # Collected from two threads at once: exactly one gets the result.
    cb = request(fd, 100, buffer, 50)
    assert lib.aio_read(ctypes.byref(cb)) == 0, errno()
    results = []
    def collect():
        while True:
            value = lib.aio_return(ctypes.byref(cb))
            if value != -1 or errno() != EINPROGRESS:
                results.append((value, value == -1 and errno() or 0))
                return
    threads = [threading.Thread(target=collect) for i in range(2)]
    for t in threads: t.start()
    for t in threads: t.join()
    assert sorted(results) == [(-1, EINVAL), (50, 0)], results
    assert buffer.raw[:50] == content[100:150]

    # A forked child has none of its parent's requests; the parent still does.
    cb = request(fd, 200, buffer, 10)
    assert lib.aio_read(ctypes.byref(cb)) == 0, errno()
    child = os.fork()
    if child == 0:
        os._exit(0 if lib.aio_error(ctypes.byref(cb)) == -1 and errno() == EINVAL else 1)
    assert os.waitpid(child, 0)[1] == 0
    assert finish(cb) == 10 and buffer.raw[:10] == content[200:210]

    # Waiting on nothing this process asked for runs out its time.
    timeout = (ctypes.c_int * 2)(0, 20000000)
    unknown = Aiocb()
    assert lib.aio_suspend((pcb * 1)(ctypes.pointer(unknown)), 1, timeout) == -1
    assert errno() == EAGAIN
    assert lib.aio_read(ctypes.byref(request(9999, 0, buffer, 16))) == -1 and errno() == EBADF
    assert lib.aio_cancel(fd, None) == AIO_ALLDONE
    os.close(fd)
finally:
    shutil.rmtree(directory)
print "aio ok"
