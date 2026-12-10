#include "session/pacing.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"

bool initial_low_latency_pacing() {
  const char* value = getenv("COCAINE_GL_LOW_LATENCY");
  if (!value || strcmp(value, "0") == 0) return false;
  if (strcmp(value, "1") == 0) return true;
  log_warn("COCAINE_GL_LOW_LATENCY must be 0 or 1; using the usual pacing");
  return false;
}

std::string session_pacing_path(const std::string& session) {
  if (session.empty() || session.find('/') != std::string::npos ||
      session.find("..") != std::string::npos) return {};
  char tmp[PATH_MAX] = "/tmp/";
  confstr(_CS_DARWIN_USER_TEMP_DIR, tmp, sizeof tmp);
  return std::string(tmp) + session + "/gl-pacing";
}

uint32_t* create_session_pacing(const std::string& session, bool initial, std::string& error) {
  const std::string path = session_pacing_path(session);
  if (path.empty()) {
    error = "invalid session name";
    return nullptr;
  }
  const std::string dir = path.substr(0, path.rfind('/'));
  if (mkdir(dir.c_str(), 0700) != 0) {
    error = "cannot create session control directory: " + std::string(strerror(errno));
    return nullptr;
  }
  const int fd = open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  if (fd < 0) {
    error = "cannot create session pacing control: " + std::string(strerror(errno));
    rmdir(dir.c_str());
    return nullptr;
  }
  std::array<uint32_t, kSessionPacingWords> value{};
  value[0] = initial ? 1 : 0;
  ssize_t written;
  do {
    written = write(fd, value.data(), sizeof value);
  } while (written < 0 && errno == EINTR);
  if (written != sizeof value) {
    error = "cannot initialize session pacing control: " +
            std::string(written < 0 ? strerror(errno) : "short write");
    close(fd);
    unlink(path.c_str());
    rmdir(dir.c_str());
    return nullptr;
  }
  void* map = mmap(nullptr, sizeof value, PROT_READ, MAP_SHARED, fd, 0);
  if (map == MAP_FAILED) error = "cannot map session pacing control: " + std::string(strerror(errno));
  close(fd);
  if (map == MAP_FAILED) {
    unlink(path.c_str());
    rmdir(dir.c_str());
    return nullptr;
  }
  return static_cast<uint32_t*>(map);
}

uint32_t* open_session_pacing(const std::string& session, bool writable, std::string& error) {
  const std::string path = session_pacing_path(session);
  if (path.empty()) {
    error = "invalid session name";
    return nullptr;
  }
  const int fd = open(path.c_str(), (writable ? O_RDWR : O_RDONLY) | O_NOFOLLOW);
  if (fd < 0) {
    error = "cannot open session pacing control: " + std::string(strerror(errno));
    return nullptr;
  }
  struct stat st;
  if (fstat(fd, &st) != 0) {
    error = "cannot stat session pacing control: " + std::string(strerror(errno));
    close(fd);
    return nullptr;
  }
  if (!S_ISREG(st.st_mode) || st.st_size != kSessionPacingSize) {
    error = "invalid session pacing control file";
    close(fd);
    return nullptr;
  }
  void* map = mmap(nullptr, kSessionPacingSize, PROT_READ | (writable ? PROT_WRITE : 0),
                   MAP_SHARED, fd, 0);
  if (map == MAP_FAILED) error = "cannot map session pacing control: " + std::string(strerror(errno));
  close(fd);
  return map == MAP_FAILED ? nullptr : static_cast<uint32_t*>(map);
}

bool publish_session_cursor(uint32_t* control, std::span<const uint8_t> rgba,
                            int16_t h, int16_t v) {
  if (!control || (!rgba.empty() && rgba.size() != 1024)) {
    log_warn("invalid Classic session cursor");
    return false;
  }
  __atomic_fetch_add(control + 1, 1u, __ATOMIC_SEQ_CST);
  const uint32_t hotspot = uint16_t(h) | (uint32_t(uint16_t(v)) << 16);
  __atomic_store_n(control + 2, hotspot, __ATOMIC_SEQ_CST);
  for (size_t i = 0; i < 256; ++i) {
    uint32_t word = 0;
    if (!rgba.empty()) std::memcpy(&word, rgba.data() + i * 4, 4);
    __atomic_store_n(control + 3 + i, word, __ATOMIC_SEQ_CST);
  }
  // Odd generations mark an update in progress; bit 31 indicates a custom shape.
  uint32_t next = __atomic_load_n(control + 1, __ATOMIC_SEQ_CST) + 1;
  next = (next & 0x7fffffffu) | (rgba.empty() ? 0u : 0x80000000u);
  __atomic_store_n(control + 1, next, __ATOMIC_SEQ_CST);
  return true;
}

bool read_session_cursor(const uint32_t* control, uint32_t& generation, SessionCursor& cursor) {
  const uint32_t before = __atomic_load_n(control + 1, __ATOMIC_SEQ_CST);
  if ((before & 1) || before == generation) return false;
  SessionCursor next;
  next.custom = (before & 0x80000000u) != 0;
  const uint32_t hotspot = __atomic_load_n(control + 2, __ATOMIC_SEQ_CST);
  next.h = int16_t(hotspot);
  next.v = int16_t(hotspot >> 16);
  if (next.custom) {
    for (size_t i = 0; i < 256; ++i) {
      const uint32_t word = __atomic_load_n(control + 3 + i, __ATOMIC_SEQ_CST);
      std::memcpy(next.rgba.data() + i * 4, &word, 4);
    }
  }
  if (__atomic_load_n(control + 1, __ATOMIC_SEQ_CST) != before) return false;
  cursor = next;
  generation = before;
  return true;
}
