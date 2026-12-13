#include "kernel/classix_toolbox_internal.h"
#include "kernel/classix_copybits.h"
#include "kernel/classix_file_manager.h"
#include "kernel/classix_filesystem_client.h"

#include "SymbolType.h"

#include <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

extern "C" bool classix_quicktime_draw_frame(CGContextRef context, const uint8_t* pixels,
                                             size_t size, size_t width, size_t height,
                                             size_t stride, CGRect destination) {
  CFDataRef bytes = CFDataCreate(kCFAllocatorDefault, pixels, size);
  if (!bytes) return false;
  CGDataProviderRef provider = CGDataProviderCreateWithCFData(bytes);
  CFRelease(bytes);
  if (!provider) return false;
  CGColorSpaceRef colors = CGColorSpaceCreateDeviceRGB();
  if (!colors) {
    CGDataProviderRelease(provider);
    return false;
  }
  CGImageRef image = CGImageCreate(width, height, 8, 32, stride, colors,
      static_cast<CGBitmapInfo>(static_cast<unsigned>(kCGImageAlphaNoneSkipFirst) |
                                static_cast<unsigned>(kCGBitmapByteOrder32Big)),
      provider, nullptr, false, kCGRenderingIntentDefault);
  CGColorSpaceRelease(colors);
  CGDataProviderRelease(provider);
  if (!image) return false;
  CGContextSaveGState(context);
  CGContextSetInterpolationQuality(context, kCGInterpolationNone);
  CGContextSetBlendMode(context, kCGBlendModeCopy);
  CGContextDrawImage(context, destination, image);
  CGContextRestoreGState(context);
  CGImageRelease(image);
  return true;
}

namespace {
using namespace classix_tb;

struct Movie {
  uint32_t remote;
  uint32_t port;
  QRect box;
};
struct Controller {
  uint32_t remote;
  uint32_t movie;
};
struct File {
  uint32_t remote;
  int16_t reference;
};
struct Session {
  std::shared_ptr<ClassixFilesystemClient> client;
  std::map<int16_t, File> files;
  std::map<uint32_t, Movie> movies;
  std::map<uint32_t, Controller> controllers;
  int16_t error = 0;
  unsigned entered = 0;
};
std::map<Globals*, Session> sessions;
std::recursive_mutex sessions_mutex;

void append32(std::vector<uint8_t>& data, uint32_t value) {
  data.push_back(value >> 24);
  data.push_back(value >> 16);
  data.push_back(value >> 8);
  data.push_back(value);
}
void append16(std::vector<uint8_t>& data, uint16_t value) {
  data.push_back(value >> 8);
  data.push_back(value);
}
uint32_t read32(const uint8_t* p) {
  return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
}
int16_t send(Session& session, const std::vector<uint8_t>& data,
             std::vector<uint8_t>& response, int descriptor = -1) {
  try {
    if (!session.client) session.client = classix_quicktime_client();
    if (!session.client) return session.error = kUnimpErr;
    return session.error = session.client->quicktime_request(data, response, descriptor);
  } catch (const std::exception& exception) {
    std::fprintf(stderr, "cocaine: Classix QuickTime service: %s\n", exception.what());
    return session.error = -36;
  }
}
int16_t simple(Session& session, uint8_t op, uint32_t value, bool has_value = true) {
  std::vector<uint8_t> request{op}, response;
  if (has_value) append32(request, value);
  const int16_t error = send(session, request, response);
  if (!error && !response.empty()) return session.error = -36;
  return error;
}
uint32_t token(Globals* g) {
  try {
    void* p = g->allocator.Allocate("Classix QuickTime object", 4);
    if (!p) return 0;
    std::memset(p, 0, 4);
    return g->allocator.ToIntPtr(p);
  } catch (const std::bad_alloc&) {
    return 0;
  }
}
void free_token(Globals* g, uint32_t address) {
  if (address) g->allocator.Deallocate(g->allocator.ToPointer<void>(address));
}
void result(State* s, int16_t error) { s->r3 = err(error); }

// Pixel chunks are read from a helper-side snapshot, so one publication
// cannot mix frames even if the movie advances during the transfer.
int16_t draw_movie(Globals* g, Session& session, Movie& movie) {
  if (movie.box.empty()) return session.error = -50;
  std::vector<uint8_t> request{'V'}, response;
  append32(request, movie.remote);
  if (const int16_t error = send(session, request, response)) return error;
  if (response.size() != 12) return session.error = -36;
  const uint32_t width = read32(response.data()), height = read32(response.data() + 4);
  const uint32_t stride = read32(response.data() + 8);
  if (!width || !height || width > 4095 || height > 4096 ||
      stride < uint64_t{width} * 4 || uint64_t{stride} * height > 64u * 1024 * 1024)
    return session.error = -36;
  const size_t total = size_t(stride) * height;
  std::vector<uint8_t> pixels;
  try {
    pixels.reserve(total);
    for (size_t offset = 0; offset < total;) {
      const uint32_t count = static_cast<uint32_t>(std::min<size_t>(65536, total - offset));
      request.assign(1, 'P');
      append32(request, movie.remote);
      append32(request, static_cast<uint32_t>(offset));
      append32(request, count);
      if (const int16_t error = send(session, request, response)) return error;
      if (response.size() != 12u + count || read32(response.data()) != width ||
          read32(response.data() + 4) != height || read32(response.data() + 8) != stride)
        return session.error = -36;
      pixels.insert(pixels.end(), response.begin() + 12, response.end());
      offset += count;
    }
  } catch (const std::bad_alloc&) {
    return session.error = -108;
  }

  if (!valid(g, movie.port, sizeof(InterfaceLib::UGrafPort))) return session.error = -50;
  auto& port = *g->allocator.ToPointer<InterfaceLib::UGrafPort>(movie.port);
  if (!g->grafPorts.ContextOfGrafPort(port)) return session.error = -50;
  auto& previous = g->grafPorts.GetCurrentPort();
  g->grafPorts.SetCurrentPort(port);
  struct Restore {
    Globals* globals;
    InterfaceLib::UGrafPort& previous;
    ~Restore() { globals->grafPorts.SetCurrentPort(previous); }
  } restore{g, previous};
  ClassixPortDrawing drawing(g);
  CGContextRef context = g->grafPorts.ContextOfGrafPort(port);
  if (!context) return session.error = -50;
  const QRect& box = movie.box;
  const CGRect destination = CGRectMake(box.left,
                                        static_cast<CGFloat>(CGBitmapContextGetHeight(context)) - box.bottom,
                                        box.right - box.left, box.bottom - box.top);
  if (!classix_quicktime_draw_frame(context, pixels.data(), pixels.size(),
                                   width, height, stride, destination))
    return session.error = -108;
  CGContextFlush(context);
  if (!g->grafPorts.UpdateRegion(port, destination) && g->uiChannel)
    g->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect,
                                 movie.port, g->grafPorts.SurfaceRect(port, destination));
  return session.error = 0;
}

void enter(Globals* g, State* s) {
  auto& session = sessions[g];
  const int16_t error = simple(session, 'I', 0, false);
  if (!error) ++session.entered;
  result(s, error);
}
void exit_movies(Globals* g, State*) {
  auto& session = sessions[g];
  if (!session.entered) { session.error = -50; return; }
  if (!simple(session, 'E', 0, false)) --session.entered;
}
void get_error(Globals* g, State* s) {
  auto& session = sessions[g];
  if (!session.error) (void)simple(session, 'e', 0, false);
  result(s, session.error);
}

void open_file(Globals* g, State* s) {
  auto& session = sessions[g];
  if (!valid(g, s->r4, 2)) return result(s, session.error = -50);
  Scratch reference(g, 2);
  const int16_t error = classix_open_spec_data_fork(g, s->r3, s->r5 & 0xff, reference.address());
  if (error) return result(s, session.error = error);
  const int16_t ref = s16(g, reference.address());
  auto found = std::find_if(g->classixOpenFiles.begin(), g->classixOpenFiles.end(),
                            [ref](const auto& file) { return file.reference == ref; });
  if (found == g->classixOpenFiles.end() || !found->descriptor) {
    (void)classix_close_data_fork(g, ref);
    return result(s, session.error = -51);
  }
  std::vector<uint8_t> response;
  const int16_t remote_error = send(session, {'O', static_cast<uint8_t>(s->r5)},
                                    response, *found->descriptor);
  if (remote_error || response.size() != 4) {
    (void)classix_close_data_fork(g, ref);
    return result(s, session.error = remote_error ? remote_error : -36);
  }
  const uint32_t remote = read32(response.data());
  try {
    session.files.emplace(ref, File{remote, ref});
  } catch (...) {
    (void)simple(session, 'F', remote);
    (void)classix_close_data_fork(g, ref);
    throw;
  }
  w16(g, s->r4, static_cast<uint16_t>(ref));
  result(s, 0);
}
void close_file(Globals* g, State* s) {
  auto& session = sessions[g];
  const int16_t ref = static_cast<int16_t>(s->r3);
  auto found = session.files.find(ref);
  if (found == session.files.end()) return result(s, session.error = -51);
  if (found->second.remote) {
    if (const int16_t error = simple(session, 'F', found->second.remote)) return result(s, error);
    found->second.remote = 0;
  }
  const int16_t error = classix_close_data_fork(g, ref);
  if (!error) session.files.erase(found);
  result(s, session.error = error);
}
void new_movie(Globals* g, State* s) {
  auto& session = sessions[g];
  if (!valid(g, s->r3, 4) || (s->r5 && !valid(g, s->r5, 2)) ||
      (s->r6 && !valid(g, s->r6, 256)) || (s->r8 && !valid(g, s->r8, 1)))
    return result(s, session.error = -50);
  auto file = session.files.find(static_cast<int16_t>(s->r4));
  if (file == session.files.end() || !file->second.remote)
    return result(s, session.error = -51);
  std::vector<uint8_t> request{'N'}, response;
  append32(request, file->second.remote);
  append16(request, s->r5 ? r16(g, s->r5) : 0);
  append16(request, s->r7);
  if (const int16_t error = send(session, request, response)) return result(s, error);
  if (response.size() < 8 || response.size() != size_t{8} + response[7])
    return result(s, session.error = -36);
  const uint32_t remote = read32(response.data());
  const std::vector<uint8_t> created = std::move(response);
  const uint32_t guest = token(g);
  if (!guest) {
    (void)simple(session, 'X', remote);
    return result(s, session.error = -108);
  }
  request.assign(1, 'B'); append32(request, remote);
  if (const int16_t error = send(session, request, response)) {
    (void)simple(session, 'X', remote); free_token(g, guest);
    return result(s, session.error = error);
  }
  if (response.size() != 8) {
    (void)simple(session, 'X', remote); free_token(g, guest);
    return result(s, session.error = -36);
  }
  const auto be16 = [](const uint8_t* p) { return static_cast<int16_t>(p[0] << 8 | p[1]); };
  const QRect box{be16(response.data()), be16(response.data()+2),
                  be16(response.data()+4), be16(response.data()+6)};
  try {
    session.movies.emplace(guest, Movie{remote, current_port_address(g), box});
  } catch (...) {
    (void)simple(session, 'X', remote); free_token(g, guest);
    throw;
  }
  w32(g, s->r3, guest);
  if (s->r5) w16(g, s->r5, uint16_t(created[4] << 8 | created[5]));
  if (s->r6) std::memcpy(ptr(g, s->r6), created.data() + 7, created.size() - 7);
  if (s->r8) w8(g, s->r8, created[6]);
  result(s, 0);
}

void dispose_movie(Globals* g, State* s) {
  auto& session = sessions[g];
  auto movie = session.movies.find(s->r3);
  if (movie == session.movies.end()) { session.error = -50; return; }
  if (simple(session, 'X', movie->second.remote)) return;
  free_token(g, movie->first);
  session.movies.erase(movie);
}
void movie_box(Globals* g, State* s) {
  auto& session = sessions[g];
  auto movie = session.movies.find(s->r3);
  if (movie == session.movies.end() || !valid(g, s->r4, 8)) { session.error = -50; return; }
  std::vector<uint8_t> request{'B'}, response;
  append32(request, movie->second.remote);
  if (send(session, request, response)) return;
  if (response.size() != 8) { session.error = -36; return; }
  std::memcpy(ptr(g, s->r4), response.data(), 8);
}
void movie_control(Globals* g, State* s, uint8_t operation) {
  auto& session = sessions[g];
  auto movie = session.movies.find(s->r3);
  if (movie == session.movies.end()) { session.error = -50; return; }
  std::vector<uint8_t> request{operation}, response;
  append32(request, movie->second.remote);
  if (operation == 'M') append32(request, s->r4);
  if (send(session, request, response)) return;
  if (!response.empty()) { session.error = -36; return; }
  if (operation == 'M' || operation == 'U') (void)draw_movie(g, session, movie->second);
}
void start_movie(Globals* g, State* s) { movie_control(g, s, 'S'); }
void stop_movie(Globals* g, State* s) { movie_control(g, s, 'T'); }
void update_movie(Globals* g, State* s) { movie_control(g, s, 'U'); }
void movies_task(Globals* g, State* s) {
  if (s->r3) return movie_control(g, s, 'M');
  auto& session = sessions[g];
  for (const auto& entry : session.movies) {
    State one = *s;
    one.r3 = entry.first;
    movie_control(g, &one, 'M');
    if (session.error) return;
  }
}
void set_movie_world(Globals* g, State* s) {
  auto& session = sessions[g];
  const auto movie = session.movies.find(s->r3);
  if (movie == session.movies.end() || !valid(g, s->r4, sizeof(InterfaceLib::UGrafPort))) {
    session.error = -50;
    return;
  }
  if (s->r5) { session.error = -4; return; }
  auto& port = *g->allocator.ToPointer<InterfaceLib::UGrafPort>(s->r4);
  if (!g->grafPorts.ContextOfGrafPort(port)) { session.error = -50; return; }
  movie->second.port = s->r4;
  session.error = 0;
}
void movie_preferred_rate(Globals* g, State* s) {
  auto& session = sessions[g];
  const auto movie = session.movies.find(s->r3);
  s->r3 = 0;
  if (movie == session.movies.end()) { session.error = -50; return; }
  std::vector<uint8_t> request{'q'}, response;
  append32(request, movie->second.remote);
  if (send(session, request, response)) return;
  if (response.size() != 4) { session.error = -36; return; }
  s->r3 = read32(response.data());
}
void preroll_movie(Globals* g, State* s) {
  auto& session = sessions[g];
  const auto movie = session.movies.find(s->r3);
  if (movie == session.movies.end()) return result(s, session.error = -50);
  std::vector<uint8_t> request{'p'}, response;
  append32(request, movie->second.remote);
  append32(request, s->r4);
  append32(request, s->r5);
  const int16_t error = send(session, request, response);
  if (!error && !response.empty()) return result(s, session.error = -36);
  result(s, error);
}
void movie_beginning(Globals* g, State* s) {
  auto& session = sessions[g];
  const auto movie = session.movies.find(s->r3);
  if (movie == session.movies.end()) { session.error = -50; return; }
  std::vector<uint8_t> request{'s'}, response;
  append32(request, movie->second.remote);
  append32(request, 0);
  if (!send(session, request, response) && !response.empty()) session.error = -36;
}
void movie_done(Globals* g, State* s) {
  auto& session = sessions[g];
  const auto movie = session.movies.find(s->r3);
  s->r3 = 0;
  if (movie == session.movies.end()) { session.error = -50; return; }
  std::vector<uint8_t> request{'D'}, response;
  append32(request, movie->second.remote);
  if (send(session, request, response)) return;
  if (response.size() != 1) { session.error = -36; return; }
  s->r3 = response[0];
}
void new_controller(Globals* g, State* s) {
  auto& session = sessions[g];
  const uint32_t movie_address = s->r3;
  auto movie = session.movies.find(movie_address);
  const uint32_t bounds = s->r4, flags = s->r5;
  s->r3 = 0;
  if (movie == session.movies.end() || (bounds && !valid(g, bounds, 8))) {
    session.error = -50; return;
  }
  std::vector<uint8_t> request{'C'}, response;
  append32(request, movie->second.remote);
  const QRect destination = bounds ? read_rect(g, bounds) : movie->second.box;
  append16(request, destination.top);
  append16(request, destination.left);
  append16(request, destination.bottom);
  append16(request, destination.right);
  append32(request, flags);
  if (send(session, request, response)) return;
  if (response.size() != 4) { session.error = -36; return; }
  const uint32_t remote = read32(response.data());
  request.assign(1, 'B');
  append32(request, movie->second.remote);
  if (send(session, request, response) || response.size() != 8) {
    std::vector<uint8_t> close{'H'}, ignored;
    append32(close, remote);
    const int16_t failure = session.error ? session.error : -36;
    (void)send(session, close, ignored);
    session.error = failure;
    return;
  }
  const auto be16 = [](const uint8_t* p) { return static_cast<int16_t>(p[0] << 8 | p[1]); };
  const QRect actual{be16(response.data()), be16(response.data()+2),
                     be16(response.data()+4), be16(response.data()+6)};
  const uint32_t guest = token(g);
  if (!guest) {
    (void)simple(session, 'H', remote); session.error = -108; return;
  }
  try {
    session.controllers.emplace(guest, Controller{remote, movie_address});
  } catch (...) {
    std::vector<uint8_t> close{'H'}, ignored;
    append32(close, remote);
    (void)send(session, close, ignored);
    free_token(g, guest);
    throw;
  }
  movie->second.port = current_port_address(g);
  movie->second.box = actual;
  s->r3 = guest;
}
void dispose_controller(Globals* g, State* s) {
  auto& session = sessions[g];
  auto controller = session.controllers.find(s->r3);
  if (controller == session.controllers.end()) return result(s, session.error = -50);
  std::vector<uint8_t> request{'H'}, response;
  append32(request, controller->second.remote);
  if (const int16_t error = send(session, request, response)) return result(s, error);
  if (response.size() != 4) return result(s, session.error = -36);
  const uint32_t component_result = read32(response.data());
  if (!component_result) {
    free_token(g, controller->first);
    session.controllers.erase(controller);
  }
  s->r3 = component_result;
}

template <void (*Function)(Globals*, State*)>
void guarded(Globals* globals, State* state) {
  std::lock_guard<std::recursive_mutex> lock(sessions_mutex);
  try {
    Function(globals, state);
  } catch (const std::bad_alloc&) {
    sessions[globals].error = -108;
    state->r3 = err(-108);
  } catch (const std::exception& exception) {
    std::fprintf(stderr, "cocaine: Classix QuickTime bridge: %s\n", exception.what());
    sessions[globals].error = -36;
    state->r3 = err(-36);
  }
}

}  // namespace

extern "C" SymbolType classix_quicktime_library_lookup(const char* name, void** symbol) {
  struct Export { const char* name; void (*function)(Globals*, State*); };
  static const Export exports[] = {
      {"EnterMovies", guarded<enter>}, {"ExitMovies", guarded<exit_movies>},
      {"GetMoviesError", guarded<get_error>}, {"OpenMovieFile", guarded<open_file>},
      {"CloseMovieFile", guarded<close_file>}, {"NewMovieFromFile", guarded<new_movie>},
      {"DisposeMovie", guarded<dispose_movie>}, {"GetMovieBox", guarded<movie_box>},
      {"StartMovie", guarded<start_movie>}, {"StopMovie", guarded<stop_movie>},
      {"MoviesTask", guarded<movies_task>}, {"IsMovieDone", guarded<movie_done>},
      {"SetMovieGWorld", guarded<set_movie_world>}, {"UpdateMovie", guarded<update_movie>},
      {"GetMoviePreferredRate", guarded<movie_preferred_rate>},
      {"PrerollMovie", guarded<preroll_movie>},
      {"GoToBeginningOfMovie", guarded<movie_beginning>},
      {"NewMovieController", guarded<new_controller>},
      {"DisposeMovieController", guarded<dispose_controller>},
  };
  for (const auto& entry : exports) {
    if (std::strcmp(name, entry.name) == 0) {
      *symbol = reinterpret_cast<void*>(entry.function);
      return CodeSymbol;
    }
  }
  *symbol = nullptr;
  return SymbolNotFound;
}

extern "C" void classix_quicktime_release(Globals* g) {
  std::lock_guard<std::recursive_mutex> lock(sessions_mutex);
  auto found = sessions.find(g);
  if (found == sessions.end()) return;
  auto& session = found->second;
  bool helper_ok = session.client != nullptr;
  for (const auto& entry : session.controllers) {
    std::vector<uint8_t> request{'H'}, response;
    append32(request, entry.second.remote);
    if (helper_ok && (send(session, request, response) ||
                      response.size() != 4 || read32(response.data()) != 0))
      helper_ok = false;
    free_token(g, entry.first);
  }
  for (const auto& entry : session.movies) {
    if (helper_ok && simple(session, 'X', entry.second.remote)) helper_ok = false;
    free_token(g, entry.first);
  }
  for (const auto& entry : session.files) {
    if (helper_ok && entry.second.remote && simple(session, 'F', entry.second.remote))
      helper_ok = false;
    (void)classix_close_data_fork(g, entry.second.reference);
  }
  while (helper_ok && session.entered) {
    if (simple(session, 'E', 0, false)) break;
    --session.entered;
  }
  sessions.erase(found);
}
