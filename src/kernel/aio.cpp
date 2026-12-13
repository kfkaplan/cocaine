// POSIX asynchronous I/O (aio_read and the rest), answered with the host's.
//
// Leopard's control block is 48 bytes on both 32-bit CPUs: the descriptor,
// a 64-bit offset at 4 (aligned to 4), the buffer, the length, the request
// priority, a 20-byte sigevent and the list opcode.
//
// The host kernel is never given guest memory. Each request gets a host
// control block and a bounce buffer owned by the process's AioTable: a write
// copies the guest's data in when it is submitted, a read copies its data out
// when the guest is first told it has finished (aio_error, aio_return,
// aio_suspend, or lio_listio's wait), with the guest buffer checked again
// then. Finishing collects the host request at once, so the host kernel
// holds nothing of ours once a request is known to be done, and a guest
// unmapping its buffer early gets EFAULT rather than a write into freed pages.
// All bookkeeping is under AioTable::mu; only waits happen outside it, on
// requests kept alive by shared_ptr.
//
// Notification by signal is refused with ENOTSUP: the host would signal at
// completion, before the data had been copied to the guest. QuickTime and
// other pollers use "none".

#include "kernel/aio.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/aio.h>
#include <time.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

#include "kernel/process.h"

struct AioRequest {
  struct aiocb cb {};
  struct Free {
    void operator()(u8* p) const { std::free(p); }
  };
  std::unique_ptr<u8, Free> bounce;  // allocated under the table's lock
  size_t size = 0;                   // the bounce buffer's, counted in the budget
  u32 length = 0;
  u32 guest_buffer = 0;
  bool reading = false;
  bool queued = false;    // the host kernel has it, not yet collected
  bool finished = false;  // collected from the host: status and result are final
  int status = 0;         // an errno, or 0
  ssize_t result = 0;
};

namespace {

constexpr u32 kGuestAiocbSize = 48;
constexpr u32 kGuestSigeventSize = 20;
// Leopard's AIO_LISTIO_MAX; aio_suspend's list is held to the same bound.
constexpr int kGuestListMax = 16;
constexpr int kGuestSigevNone = 0, kGuestSigevSignal = 1;
constexpr int kGuestLioNowait = 1, kGuestLioWait = 2;
// Bounce buffers outstanding at once. A larger single request is still
// taken when nothing else is outstanding, so none is refused forever.
constexpr size_t kBounceBudget = 256u << 20;
// Waits are taken in slices: another thread may collect a request this one
// waits on, after which the host kernel no longer knows it.
constexpr auto kWaitSlice = std::chrono::milliseconds(50);

// 0 for "no notification"; ENOTSUP for a signal (see above); EINVAL else.
int check_sigevent(const GuestMemory& mem, u32 at) {
  const int notify = (int)mem.r32(at);
  if (notify == kGuestSigevNone) return 0;
  return notify == kGuestSigevSignal ? ENOTSUP : EINVAL;
}

// Builds a host request from a guest control block. `opcode` overrides the
// block's own (negative: the block's, as lio_listio has it). 0 or an errno.
int prepare(const GuestMemory& mem, u32 at, int opcode, AioRequest& out) {
  if (!at || !mem.range_ok(at, kGuestAiocbSize)) return EFAULT;
  if (const int error = check_sigevent(mem, at + 24)) return error;
  out.cb.aio_fildes = (int)mem.r32(at);
  out.cb.aio_offset = (off_t)mem.r64(at + 4);
  out.cb.aio_reqprio = (int)mem.r32(at + 20);
  out.cb.aio_sigevent.sigev_notify = SIGEV_NONE;
  out.cb.aio_lio_opcode = opcode >= 0 ? opcode : (int)mem.r32(at + 44);
  const u32 buffer = mem.r32(at + 12), length = mem.r32(at + 16);
  if (out.cb.aio_lio_opcode == LIO_NOP) return 0;
  if (out.cb.aio_lio_opcode != LIO_READ && out.cb.aio_lio_opcode != LIO_WRITE) return EINVAL;
  if (length > 0x7fffffffu) return EINVAL;
  out.reading = out.cb.aio_lio_opcode == LIO_READ;
  if (!mem.range_ok(buffer, length, out.reading ? GuestMemory::kWrite : GuestMemory::kRead))
    return EFAULT;
  out.guest_buffer = buffer;
  out.length = length;
  out.size = std::max<u32>(length, 1);
  out.cb.aio_nbytes = length;
  return 0;
}

// Gives a prepared read or write its bounce buffer, filled with a write's
// data (the table's lock held, the budget already checked, so no oversized
// buffer is allocated that would then be refused). 0, EAGAIN with no memory,
// or EFAULT if the guest's data is no longer there.
int allocate(const GuestMemory& mem, AioRequest& r) {
  if (!r.size) return 0;
  r.bounce.reset(static_cast<u8*>(std::malloc(r.size)));
  if (!r.bounce) return EAGAIN;
  if (!r.reading && r.length && !mem.copy_in(r.bounce.get(), r.guest_buffer, r.length)) return EFAULT;
  r.cb.aio_buf = r.bounce.get();
  return 0;
}

bool over_budget(const AioTable& table, size_t more) {
  return table.buffered && table.buffered + more > kBounceBudget;
}

// Cancels and waits for a request the host kernel still has, then collects
// it. For a table going away: its buffers must outlive the host's use.
void abandon(AioRequest& r) {
  if (!r.queued) return;
  (void)aio_cancel(r.cb.aio_fildes, &r.cb);
  while (aio_error(&r.cb) == EINPROGRESS) {
    const struct aiocb* list[1] = {&r.cb};
    struct timespec slice = {0, 10 * 1000 * 1000};
    (void)aio_suspend(list, 1, &slice);
  }
  (void)aio_return(&r.cb);
  r.queued = false;
  r.finished = true;
}

}  // namespace

AioTable::~AioTable() {
  std::lock_guard<std::mutex> lock(mu);
  for (auto& entry : requests) abandon(*entry.second);
  requests.clear();
}

// Collects a request from the host if it has finished (aio_.mu held), and
// delivers a read's data to the guest. True once it has finished.
bool Process::aio_finish(AioRequest& r) {
  if (r.finished) return true;
  if (!r.queued) return false;
  const int state = aio_error(&r.cb);
  if (state == EINPROGRESS) return false;
  errno = 0;
  const ssize_t result = aio_return(&r.cb);
  r.queued = false;
  r.finished = true;
  if (state < 0) {
    r.status = errno ? errno : EINVAL;
    r.result = -1;
  } else if (state > 0) {
    r.status = state;
    r.result = -1;
  } else {
    r.status = result < 0 ? errno : 0;
    r.result = result;
  }
  if (r.reading && r.status == 0 && result > 0) {
    if (mem_.range_ok(r.guest_buffer, (u64)result, GuestMemory::kWrite)) {
      std::memcpy(mem_.host(r.guest_buffer), r.bounce.get(), (size_t)result);
    } else {
      r.status = EFAULT;  // the guest unmapped its buffer meanwhile
      r.result = -1;
    }
  }
  aio_.buffered -= r.size;
  r.size = 0;
  r.bounce.reset();
  return true;
}

// Frees a guest control block for a new request (aio_.mu held): EINVAL if
// its last request is still running. A finished one the guest never
// collected is dropped, its data not delivered, since the guest has reused
// the block and may have reused the buffer too.
int Process::aio_release(u32 guest) {
  const auto found = aio_.requests.find(guest);
  if (found == aio_.requests.end()) return 0;
  AioRequest& old = *found->second;
  if (!old.finished) {
    if (aio_error(&old.cb) == EINPROGRESS) return EINVAL;
    old.reading = false;
    (void)aio_finish(old);
  }
  aio_.requests.erase(found);
  return 0;
}

namespace {

int read_timeout(const GuestMemory& mem, u32 at, std::chrono::steady_clock::time_point& deadline) {
  if (!mem.range_ok(at, 8)) return EFAULT;
  const s32 seconds = (s32)mem.r32(at), nanoseconds = (s32)mem.r32(at + 4);
  if (seconds < 0 || nanoseconds < 0 || nanoseconds >= 1000000000) return EINVAL;
  deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds) +
             std::chrono::nanoseconds(nanoseconds);
  return 0;
}

// One slice of waiting on host requests: 0, or EINTR for a signal.
int wait_slice(const std::vector<const struct aiocb*>& pending,
               std::chrono::steady_clock::duration limit) {
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::min<std::chrono::steady_clock::duration>(limit, kWaitSlice)).count();
  struct timespec slice = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
  const bool any = std::any_of(pending.begin(), pending.end(), [](auto* cb) { return cb; });
  const int r = any ? aio_suspend(pending.data(), (int)pending.size(), &slice)
                    : nanosleep(&slice, nullptr);
  // EAGAIN is the slice running out; EINVAL a request collected meanwhile.
  return r < 0 && errno == EINTR ? EINTR : 0;
}

}  // namespace

SysRet Process::sys_aio(u32 num, SysArgs& a) {
  switch (num) {
    case 313:    // aio_fsync(op, aiocb)
    case 318:    // aio_read(aiocb)
    case 319: {  // aio_write(aiocb)
      const int op = num == 313 ? a.i() : 0;
      const u32 guest = a.u();
      auto r = std::make_shared<AioRequest>();
      const int opcode = num == 318 ? LIO_READ : num == 319 ? LIO_WRITE : LIO_NOP;
      if (const int error = prepare(mem_, guest, opcode, *r)) return SysRet::err(error);
      std::lock_guard<std::mutex> lock(aio_.mu);
      if (over_budget(aio_, r->size)) return SysRet::err(EAGAIN);
      if (const int error = allocate(mem_, *r)) return SysRet::err(error);
      if (const int error = aio_release(guest)) return SysRet::err(error);
      const int submitted = num == 318 ? aio_read(&r->cb)
                            : num == 319 ? aio_write(&r->cb) : aio_fsync(op, &r->cb);
      if (submitted != 0) return SysRet::err(errno);
      r->queued = true;
      aio_.buffered += r->size;
      aio_.requests[guest] = std::move(r);
      return SysRet::ok();
    }
    case 317: {  // aio_error
      const u32 guest = a.u();
      std::lock_guard<std::mutex> lock(aio_.mu);
      const auto found = aio_.requests.find(guest);
      if (found == aio_.requests.end()) return SysRet::err(EINVAL);
      if (!aio_finish(*found->second)) return SysRet::ok(EINPROGRESS);
      return SysRet::ok((u32)found->second->status);
    }
    case 314: {  // aio_return: collects the request, once
      const u32 guest = a.u();
      std::lock_guard<std::mutex> lock(aio_.mu);
      const auto found = aio_.requests.find(guest);
      if (found == aio_.requests.end()) return SysRet::err(EINVAL);
      if (!aio_finish(*found->second)) return SysRet::err(EINPROGRESS);
      const auto r = found->second;
      aio_.requests.erase(found);
      return r->status ? SysRet::err(r->status) : SysRet::ok((u32)r->result);
    }
    case 316: {  // aio_cancel(fd, aiocb, or null for all of fd's)
      const int fd = a.i();
      const u32 guest = a.u();
      if (guest) {
        if (!mem_.range_ok(guest, kGuestAiocbSize)) return SysRet::err(EFAULT);
        if ((int)mem_.r32(guest) != fd) return SysRet::err(EBADF);
      }
      std::lock_guard<std::mutex> lock(aio_.mu);
      AioRequest* r = nullptr;
      if (guest) {
        const auto found = aio_.requests.find(guest);
        if (found != aio_.requests.end()) r = found->second.get();
        // Nothing of it left to cancel.
        if (!r || aio_finish(*r)) {
          if (fcntl(fd, F_GETFD) < 0) return SysRet::err(errno);
          return SysRet::ok(AIO_ALLDONE);
        }
      }
      if (!r) {
        // Every host request of this process is one of the table's. With
        // none running on the descriptor, the host says EBADF; Leopard says
        // all done.
        bool running = false;
        for (auto& entry : aio_.requests) {
          if (entry.second->cb.aio_fildes == fd && !aio_finish(*entry.second)) running = true;
        }
        if (!running) {
          if (fcntl(fd, F_GETFD) < 0) return SysRet::err(errno);
          return SysRet::ok(AIO_ALLDONE);
        }
      }
      const int status = aio_cancel(fd, r ? &r->cb : nullptr);
      return status < 0 ? SysRet::err(errno) : SysRet::ok((u32)status);
    }
    case 315:
    case 421: {  // aio_suspend(list, count, timeout), and its nocancel form
      const u32 list = a.u();
      const int count = a.i();
      const u32 timeout = a.u();
      if (count <= 0 || count > kGuestListMax) return SysRet::err(EINVAL);
      if (!mem_.range_ok(list, (u64)count * 4)) return SysRet::err(EFAULT);
      auto deadline = std::chrono::steady_clock::time_point::max();
      if (timeout) {
        if (const int error = read_timeout(mem_, timeout, deadline)) return SysRet::err(error);
      }
      std::vector<std::shared_ptr<AioRequest>> held;
      {
        std::lock_guard<std::mutex> lock(aio_.mu);
        for (int i = 0; i < count; i++) {
          const auto found = aio_.requests.find(mem_.r32(list + 4 * i));
          if (found != aio_.requests.end()) held.push_back(found->second);
        }
      }
      for (;;) {
        std::vector<const struct aiocb*> pending;
        {
          std::lock_guard<std::mutex> lock(aio_.mu);
          for (const auto& r : held) {
            if (aio_finish(*r)) return SysRet::ok();
            pending.push_back(&r->cb);
          }
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return SysRet::err(EAGAIN);
        if (wait_slice(pending, deadline - now) == EINTR) return SysRet::err(EINTR);
      }
    }
    case 320: {  // lio_listio(mode, list, count, sigevent)
      const int mode = a.i();
      const u32 list = a.u();
      const int count = a.i();
      const u32 notify = a.u();
      if (mode != kGuestLioWait && mode != kGuestLioNowait) return SysRet::err(EINVAL);
      if (count <= 0 || count > kGuestListMax) return SysRet::err(EINVAL);
      if (!mem_.range_ok(list, (u64)count * 4)) return SysRet::err(EFAULT);
      // LIO_WAIT ignores the notification, as POSIX says.
      if (notify && mode == kGuestLioNowait) {
        if (!mem_.range_ok(notify, kGuestSigeventSize)) return SysRet::err(EFAULT);
        if (const int error = check_sigevent(mem_, notify)) return SysRet::err(error);
      }
      std::vector<u32> guests;
      std::vector<std::shared_ptr<AioRequest>> requests;
      std::set<u32> seen;
      size_t bytes = 0;
      for (int i = 0; i < count; i++) {
        const u32 guest = mem_.r32(list + 4 * i);
        if (!guest) continue;
        // One block twice would be two host requests answering to one name.
        if (!seen.insert(guest).second) return SysRet::err(EINVAL);
        auto r = std::make_shared<AioRequest>();
        if (const int error = prepare(mem_, guest, -1, *r)) return SysRet::err(error);
        if (r->cb.aio_lio_opcode == LIO_NOP) continue;
        bytes += r->size;
        guests.push_back(guest);
        requests.push_back(std::move(r));
      }
      if (requests.empty()) return SysRet::ok();
      int error = 0;
      {
        std::lock_guard<std::mutex> lock(aio_.mu);
        if (over_budget(aio_, bytes)) return SysRet::err(EAGAIN);
        for (u32 guest : guests) {
          const auto found = aio_.requests.find(guest);
          if (found != aio_.requests.end() && !found->second->finished &&
              aio_error(&found->second->cb) == EINPROGRESS)
            return SysRet::err(EINVAL);
        }
        // Nothing is changed until every buffer is in hand.
        for (auto& r : requests) {
          if (const int failed = allocate(mem_, *r)) return SysRet::err(failed);
        }
        for (u32 guest : guests) (void)aio_release(guest);
        std::vector<struct aiocb*> host;
        for (auto& r : requests) host.push_back(&r->cb);
        // Submitted without waiting, under the lock, so the table is never
        // ahead of or behind the host kernel; LIO_WAIT waits below.
        if (lio_listio(LIO_NOWAIT, host.data(), (int)host.size(), nullptr) != 0) error = errno;
        for (size_t i = 0; i < requests.size(); i++) {
          AioRequest& r = *requests[i];
          // A list that failed may have queued only some; the host kernel
          // doesn't know the rest.
          if (error && aio_error(&r.cb) < 0) continue;
          r.queued = true;
          aio_.buffered += r.size;
          aio_.requests[guests[i]] = requests[i];
        }
      }
      if (error) return SysRet::err(error);
      if (mode == kGuestLioNowait) return SysRet::ok();
      for (;;) {
        std::vector<const struct aiocb*> pending;
        bool failed = false;
        {
          std::lock_guard<std::mutex> lock(aio_.mu);
          for (const auto& r : requests) {
            if (!aio_finish(*r)) pending.push_back(&r->cb);
            else if (r->status) failed = true;
          }
        }
        if (pending.empty()) return failed ? SysRet::err(EIO) : SysRet::ok();
        if (wait_slice(pending, kWaitSlice) == EINTR) return SysRet::err(EINTR);
      }
    }
  }
  return SysRet::err(ENOSYS);
}

// A forked child has none of its parent's requests: the host kernel gave it
// none, so there is nothing to cancel, only bookkeeping to drop.
void Process::aio_fork_child() {
  for (auto& entry : aio_.requests) entry.second->queued = false;
  aio_.requests.clear();
  aio_.buffered = 0;
}
