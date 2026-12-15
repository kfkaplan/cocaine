// cocaine: run old Mac programs (PowerPC and 32-bit Intel) on Apple Silicon.

#include <CoreFoundation/CoreFoundation.h>
#include <mach-o/dyld.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <memory>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <optional>
#include <vector>

#include "common.h"
#include "kernel/process.h"
#include "macho/macho.h"
#include "macho/classic.h"
#include "mem/guest_memory.h"
#include "kernel/paths.h"
#include "session/session.h"
#include "session/ui_scale.h"
#include "viewer/picker.h"
#include "viewer/viewer.h"

#ifdef COCAINE_CLASSIX_EXPERIMENT
#include "kernel/classic68k.h"
#include "kernel/classix_pef.h"
#endif

extern char** environ;

namespace {

#ifdef COCAINE_CLASSIX_EXPERIMENT
const char kClassicBootstrap[] =
    "import ctypes, os, sys\n"
    "ctypes.CDLL('/System/Library/Frameworks/ApplicationServices.framework/Frameworks/QD.framework/QD')\n"
    "ctypes.CDLL('/System/Library/Frameworks/CoreServices.framework/Frameworks/CarbonCore.framework/CarbonCore')\n"
    "ctypes.CDLL('/System/Library/Frameworks/Carbon.framework/Versions/A/Frameworks/HIToolbox.framework/Versions/A/HIToolbox')\n"
    "if os.environ.get('COCAINE_CLASSIC_PRESENT') == '1':\n"
    " ctypes.CDLL('/System/Library/Frameworks/ApplicationServices.framework/Frameworks/CoreGraphics.framework/CoreGraphics')\n"
    "libc = ctypes.CDLL(None)\n"
    "libc.mmap.restype = ctypes.c_void_p\n"
    "libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, "
    "ctypes.c_int, ctypes.c_longlong]\n"
    "code = libc.mmap(None, 4096, 7, 0x1002, -1, 0)\n"
    "if code == ctypes.c_void_p(-1).value: raise RuntimeError('Classic bootstrap mmap failed')\n"
    "instructions = '\\x04\\x00\\x3f\\xfe\\x4e\\x80\\x00\\x20'\n"
    "ctypes.memmove(code, instructions, len(instructions))\n"
    "sys.exit(ctypes.CFUNCTYPE(ctypes.c_int)(code)())\n";
#endif

const char kUsage[] =
    "usage: cocaine [options] <program | Some.app> [arguments for the program]\n"
    "\n"
    "Runs a PowerPC or 32-bit Intel Mac OS X program.\n"
    "\n"
    "options:\n"
    "  --arch ppc|i386   which half of a universal program to run\n"
    "  --sysroot DIR     Mac OS X system root holding dyld and the system libraries\n"
    "                    (default: $COCAINE_SYSROOT)\n"
    "  --env NAME=VALUE  set an environment variable for the program (repeatable)\n"
    "  --info            describe the program and exit without running it\n"
    "  --strace          log every system call the program makes\n"
    "  --trace           log every instruction the program runs (very slow)\n"
    "  --trace-registers ... along with the registers before each one\n"
    "  --stats           report how many instructions ran, and how fast\n"
    "  --max-insns N     stop after N instructions\n"
    "  -v, -vv           more logging\n"
    "  --version, --help\n";

bool is_dir(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// Finds the program inside an application bundle, using the bundle's
// Info.plist and falling back to the bundle's own name.
std::string bundle_executable(const std::string& dir, std::string* bundle_id = nullptr) {
  std::string name;
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)dir.c_str(),
                                                         (CFIndex)dir.size(), true);
  if (url) {
    if (CFDictionaryRef info = CFBundleCopyInfoDictionaryInDirectory(url)) {
      if (bundle_id) {
        const void* identifier = CFDictionaryGetValue(info, CFSTR("CFBundleIdentifier"));
        char id[PATH_MAX];
        if (identifier && CFGetTypeID(identifier) == CFStringGetTypeID() &&
            CFStringGetCString((CFStringRef)identifier, id, sizeof id, kCFStringEncodingUTF8)) {
          *bundle_id = id;
        }
      }
      const void* v = CFDictionaryGetValue(info, CFSTR("CFBundleExecutable"));
      char buf[PATH_MAX];
      if (v && CFGetTypeID(v) == CFStringGetTypeID() &&
          CFStringGetFileSystemRepresentation((CFStringRef)v, buf, sizeof buf)) {
        name = buf;
      }
      CFRelease(info);
    }
    CFRelease(url);
  }
  if (name.empty()) {
    std::string base = dir;
    while (!base.empty() && base.back() == '/') base.pop_back();
    const size_t slash = base.rfind('/');
    if (slash != std::string::npos) base = base.substr(slash + 1);
    const size_t dot = base.rfind('.');
    name = dot == std::string::npos ? base : base.substr(0, dot);
  }
  return dir + "/Contents/MacOS/" + name;
}

// A program made for a later system than Leopard can't run: say so in a
// dialog, since a run from the launcher or an integrated app has no terminal
// to read the message in.
void show_too_new_alert(const std::string& path, const std::string& needs) {
  // The app's name: its bundle's folder, else the program's file name.
  std::string name = path;
  const size_t app = path.rfind(".app/");
  if (app != std::string::npos) name = path.substr(0, app);
  const size_t slash = name.rfind('/');
  if (slash != std::string::npos) name = name.substr(slash + 1);

  const std::string title = "\u201C" + name + "\u201D needs a newer version of Mac OS X";
  const std::string text = name + " is made for " + needs +
                           ". cocaine runs programs made for Mac OS X 10.5 Leopard and earlier, "
                           "so it can't open this one.";
  CFStringRef cf_title = CFStringCreateWithCString(nullptr, title.c_str(), kCFStringEncodingUTF8);
  CFStringRef cf_text = CFStringCreateWithCString(nullptr, text.c_str(), kCFStringEncodingUTF8);
  CFOptionFlags response;
  CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, nullptr, nullptr, nullptr,
                                 cf_title, cf_text, CFSTR("OK"), nullptr, nullptr, &response);
  if (cf_title) CFRelease(cf_title);
  if (cf_text) CFRelease(cf_text);
}

void print_info(const MachImage& img) {
  static const char* const kTypes[] = {"?",     "object", "program",        "fvmlib", "core",
                                       "preload", "library", "dynamic linker", "bundle"};
  std::printf("%s\n", img.path.c_str());
  std::printf("  architecture: %s (%s-endian)\n", arch_name(img.arch),
              img.big_endian ? "big" : "little");
  std::printf("  kind:         %s\n", img.filetype < 9 ? kTypes[img.filetype] : "?");
  if (img.has_entry) std::printf("  entry point:  0x%08x\n", img.entry);
  if (img.has_main) std::printf("  entry point:  found by dyld (LC_MAIN)\n");
  std::printf("  linking:      %s\n",
              img.dylinker.empty() ? "static" : ("dynamic, via " + img.dylinker).c_str());
  std::printf("  segments:\n");
  for (const MachSegment& s : img.segments) {
    std::printf("    %-16s 0x%08x-0x%08x  %c%c%c\n", s.name.c_str(), s.vmaddr, s.vmaddr + s.vmsize,
                (s.initprot & 1) ? 'r' : '-', (s.initprot & 2) ? 'w' : '-',
                (s.initprot & 4) ? 'x' : '-');
  }
  if (!img.dylibs.empty()) {
    std::printf("  libraries:\n");
    for (const std::string& d : img.dylibs) std::printf("    %s\n", d.c_str());
  }
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  std::optional<Arch> want;
  bool info_only = false;
  std::vector<std::string> extra_env;
  std::optional<Arch> prefer;
  int session_root = 0;  // not zero: run as the session server for that process
  bool session_windows = false;
  bool pick = false;  // run as the file picker's helper
  if (const char* root = getenv("COCAINE_SYSROOT")) opt.sysroot = root;

  int i = 1;
  for (; i < argc; i++) {
    const std::string a = argv[i];
    if (a == "--") {
      i++;
      break;
    }
    if (a.empty() || a[0] != '-') break;
    auto value = [&]() -> const char* {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "cocaine: %s needs a value\n", a.c_str());
        exit(125);
      }
      return argv[++i];
    };
    if (a == "--help" || a == "-h") {
      std::fputs(kUsage, stdout);
      return 0;
    } else if (a == "--version") {
      std::puts("cocaine 0.1");
      return 0;
    } else if (a == "--arch") {
      const std::string v = value();
      if (v == "ppc") {
        want = Arch::PPC;
      } else if (v == "i386") {
        want = Arch::I386;
      } else {
        std::fprintf(stderr, "cocaine: --arch takes ppc or i386, not '%s'\n", v.c_str());
        return 125;
      }
    } else if (a == "--prefer-arch") {
      // Used when one guest program runs another: stay on the same CPU if
      // the new program has that half, otherwise take what it has.
      prefer = std::string(value()) == "ppc" ? Arch::PPC : Arch::I386;
    } else if (a == "--argv0") {
      opt.argv0 = value();
    } else if (a == "--as-root") {
      // Used for system daemons, which check that they are running as root.
      opt.as_root = true;
    } else if (a == "--session") {
      // Used when a guest of a session starts another program: the session to join.
      opt.session = value();
    } else if (a == "--host-app") {
      // Host-only identity passed between cocaine's session processes.
      opt.host_app_path = value();
    } else if (a == "--view") {
      // Used by the process running the guest's window server: show its display.
      return run_viewer(value(), opt.session, argv[0], opt.sysroot, opt.host_app_path);
    } else if (a == "--pick") {
      // Used when a guest shows an open or save panel: answer its request
      // (on descriptor 3) with this Mac's file picker. --session follows.
      pick = true;
    } else if (a == "--session-server") {
      // Used by a session's first process to start the stand-in for launchd.
      session_root = atoi(value());
    } else if (a == "--windows") {
      // With --session-server: the session's first program is one with windows.
      session_windows = true;
    } else if (a == "--sysroot") {
      opt.sysroot = value();
    } else if (a == "--env") {
      extra_env.push_back(value());
    } else if (a == "--info") {
      info_only = true;
    } else if (a == "--strace") {
      opt.strace = true;
    } else if (a == "--trace") {
      opt.trace = true;
    } else if (a == "--trace-registers") {
      opt.trace = opt.trace_registers = true;
    } else if (a == "--stats") {
      opt.stats = true;
    } else if (a == "--max-insns") {
      opt.max_insns = strtoull(value(), nullptr, 0);
    } else if (a == "-v") {
      g_verbosity = 1;
    } else if (a == "-vv") {
      g_verbosity = 2;
    } else {
      std::fprintf(stderr, "cocaine: unknown option %s\n\n%s", a.c_str(), kUsage);
      return 125;
    }
  }
  if (pick) return run_picker(opt.session);
  if (i >= argc && !session_root) {
    std::fputs(kUsage, stderr);
    return 125;
  }
  if (!opt.sysroot.empty()) {
    char root[PATH_MAX];
    if (!realpath(opt.sysroot.c_str(), root)) {
      std::fprintf(stderr, "cocaine: system root %s: %s\n", opt.sysroot.c_str(), strerror(errno));
      return 127;
    }
    opt.sysroot = root;
  }
  char self[PATH_MAX];
  uint32_t self_size = sizeof self;
  if (_NSGetExecutablePath(self, &self_size) == 0) opt.self_path = self;
  if (session_root) {
    return run_session_server(opt.self_path, opt.sysroot, session_root, opt.session,
                              prefer && *prefer == Arch::PPC, session_windows,
                              opt.host_app_path);
  }

  std::string target = argv[i];
  std::string bundle_id;
  if (is_dir(target)) target = bundle_executable(target, &bundle_id);
  char resolved[PATH_MAX];
  if (!realpath(target.c_str(), resolved)) {
    std::fprintf(stderr, "cocaine: %s: %s\n", target.c_str(), strerror(errno));
    return 127;
  }
  if (opt.session.empty() && opt.host_app_path.empty()) {
    char selected[PATH_MAX];
    if (!realpath(argv[i], selected)) {
      std::fprintf(stderr, "cocaine: %s: %s\n", argv[i], strerror(errno));
      return 127;
    }
    opt.host_app_path = selected;
  }
  if (bundle_id.empty()) {
    const std::string path = resolved;
    const size_t app = path.rfind(".app/");
    if (app != std::string::npos) bundle_executable(path.substr(0, app + 4), &bundle_id);
  }

  std::string err;
  MachImage exe;
#ifdef COCAINE_CLASSIX_EXPERIMENT
  ClassicLaunch classic_launch;
  bool classic_bridge = false;
  std::unique_ptr<ClassicIntegratedPresentation> integrated_presentation;
#endif
  u8 header[40];
  size_t header_size = 0;
  if (FILE* f = std::fopen(resolved, "rb")) {
    header_size = std::fread(header, 1, sizeof header, f);
    std::fclose(f);
  }
  bool pef = is_powerpc_pef(header, header_size);
#ifdef COCAINE_CLASSIX_EXPERIMENT
  if (!pef && header_size != 0 && classix_has_embedded_pef(resolved)) pef = true;
#endif
  if (!pef && header_size == 0) {
    const std::string fork = std::string(resolved) + "/..namedfork/rsrc";
    const int fd = open(fork.c_str(), O_RDONLY);
    if (fd >= 0) {
      std::string fork_error;
      std::vector<ClassicResource> resources;
      const ClassicForkKind kind = inspect_classic_fork(fd, fork_error, &resources);
      if (kind == ClassicForkKind::Invalid) {
        close(fd);
        std::fprintf(stderr, "cocaine: %s: %s\n", resolved, fork_error.c_str());
        return 126;
      }
      if (kind == ClassicForkKind::M68kCode) {
#ifdef COCAINE_CLASSIX_EXPERIMENT
        const char* integrated_value = std::getenv("COCAINE_CLASSIC_INTEGRATED");
        const bool integrated_requested = integrated_value &&
            std::strcmp(integrated_value, "1") == 0;
        if (integrated_value && std::strcmp(integrated_value, "0") != 0 &&
            !integrated_requested) {
          close(fd);
          std::fprintf(stderr,
                       "cocaine: COCAINE_CLASSIC_INTEGRATED must be 0 or 1\n");
          return 126;
        }
#endif
        if (info_only) {
          close(fd);
          std::printf("%s\n  architecture: includes 68k (big-endian)\n  kind:         Classic CODE resources\n",
                      resolved);
          return 0;
        }
#ifdef COCAINE_CLASSIX_EXPERIMENT
        if (const char* enabled = getenv("COCAINE_CLASSIC_68K"); enabled && strcmp(enabled, "1") == 0) {
          const char* bridge = getenv("COCAINE_CLASSIC_QD_BRIDGE");
          if (!bridge || strcmp(bridge, "1") != 0) {
            if (integrated_requested) {
              close(fd);
              std::fprintf(stderr,
                           "cocaine: integrated Classic presentation requires "
                           "COCAINE_CLASSIC_QD_BRIDGE=1\n");
              return 126;
            }
            const int status = run_classic68k(fd, resources, opt.max_insns, opt.trace);
            close(fd);
            return status;
          }
          if (opt.sysroot.empty() || (want && *want != Arch::PPC)) {
            close(fd);
            std::fprintf(stderr, "cocaine: Classic QuickDraw bridge needs a Leopard system root and PowerPC\n");
            return 126;
          }
          classic_launch.fork = fd;
          classic_launch.resources = std::move(resources);
          classic_launch.max_instructions = opt.max_insns;
          classic_launch.trace = opt.trace;
          if (integrated_requested) {
            std::string presentation_error;
            integrated_presentation =
                create_classic_integrated_presentation(argv[i], fd,
                                                       classic_launch.resources,
                                                       presentation_error);
            if (!integrated_presentation) {
              close(fd);
              std::fprintf(stderr, "cocaine: cannot start integrated Classic presentation: %s\n",
                           presentation_error.c_str());
              return 126;
            }
            classic_launch.integrated = integrated_presentation.get();
            if (setenv("COCAINE_NO_VIEWER", "1", 1) != 0 ||
                setenv("COCAINE_CLASSIC_PRESENT", "0", 1) != 0) {
              close(fd);
              std::fprintf(stderr, "cocaine: cannot suppress Classic desktop presentation: %s\n",
                           std::strerror(errno));
              return 126;
            }
          }
          classic_launch.working_directory = resolved;
          classic_launch.application_path = resolved;
          classic_launch.working_directory.erase(classic_launch.working_directory.rfind('/'));
          if (classic_launch.working_directory.empty()) classic_launch.working_directory = "/";
          if (classic_launch.working_directory == opt.sysroot)
            classic_launch.working_directory = "/";
          else if (classic_launch.working_directory.size() > opt.sysroot.size() &&
              classic_launch.working_directory.compare(0, opt.sysroot.size(), opt.sysroot) == 0 &&
              classic_launch.working_directory[opt.sysroot.size()] == '/')
            classic_launch.working_directory.erase(0, opt.sysroot.size());
          if (classic_launch.application_path.size() > opt.sysroot.size() &&
              classic_launch.application_path.compare(0, opt.sysroot.size(), opt.sysroot) == 0 &&
              classic_launch.application_path[opt.sysroot.size()] == '/')
            classic_launch.application_path.erase(0, opt.sysroot.size());
          opt.max_insns = 500000000;
          opt.trace = opt.trace_registers = false;
          opt.classic_launch = &classic_launch;
          classic_bridge = true;
        }
#endif
#ifdef COCAINE_CLASSIX_EXPERIMENT
        if (!classic_bridge)
#endif
        {
          close(fd);
          std::fprintf(stderr, "cocaine: %s: Classic 68k CODE resources are not supported yet\n", resolved);
          return 126;
        }
      }
#ifdef COCAINE_CLASSIX_EXPERIMENT
      if (!classic_bridge)
#endif
      close(fd);
    } else if (errno != ENOENT && errno != ENOATTR && errno != ENOTSUP) {
      std::fprintf(stderr, "cocaine: cannot open resource fork for %s: %s\n", resolved, strerror(errno));
      return 126;
    }
  }
  std::string launcher;
#ifdef COCAINE_CLASSIX_EXPERIMENT
  if (classic_bridge) {
    launcher = opt.sysroot + "/System/Library/Frameworks/Python.framework/Versions/2.5/"
                            "Resources/Python.app/Contents/MacOS/Python";
    if (!load_macho(launcher, Arch::PPC, exe, err)) {
      std::fprintf(stderr, "cocaine: Classic QuickDraw bridge cannot load Leopard Python: %s\n", err.c_str());
      close(classic_launch.fork);
      return 126;
    }
  } else
#endif
  if (pef) {
    if (want && *want == Arch::I386) {
      std::fprintf(stderr, "cocaine: %s: is a PowerPC PEF/CFM file, not i386\n", resolved);
      return 126;
    }
    if (info_only) {
      std::printf("%s\n  architecture: ppc (big-endian)\n  kind:         PowerPC PEF/CFM\n", resolved);
#ifdef COCAINE_CLASSIX_EXPERIMENT
      if (!opt.sysroot.empty()) {
        std::vector<std::string> libraries;
        std::string link_error;
        if (classix_resolve_classic_pef(resolved, opt.sysroot, libraries, link_error)) {
          std::printf("  Classix CFM link probe: resolved\n");
          for (const std::string& library : libraries)
            std::printf("    %s\n", library.c_str());
        } else {
          std::printf("  Classix CFM link probe: unresolved (%s)\n", link_error.c_str());
        }
      }
#endif
      return 0;
    }
    if (opt.sysroot.empty()) {
      std::fprintf(stderr, "cocaine: PowerPC PEF/CFM programs need a Leopard system root\n");
      return 126;
    }
#ifdef COCAINE_CLASSIX_EXPERIMENT
    if (const char* classix = std::getenv("COCAINE_CLASSIX_PEF");
        classix && std::strcmp(classix, "1") == 0) {
      if (setenv("COCAINE_SYSROOT", opt.sysroot.c_str(), 1) != 0) {
        std::fprintf(stderr, "cocaine: cannot configure Classix system root: %s\n",
                     std::strerror(errno));
        return 126;
      }
      std::vector<const char*> classic_argv = {resolved};
      for (int k = i + 1; k < argc; k++) classic_argv.push_back(argv[k]);
      std::vector<const char*> classic_env;
      for (char** e = environ; *e; e++) {
        if (std::strncmp(*e, "DYLD_", 5) != 0 &&
            std::strncmp(*e, "COCAINE_INTERNAL_HOST_APP=", 26) != 0)
          classic_env.push_back(*e);
      }
      classic_env.push_back(nullptr);
      if (setenv("COCAINE_INTERNAL_HOST_APP", opt.host_app_path.c_str(), 1) != 0) {
        std::fprintf(stderr, "cocaine: cannot configure Classix Dock identity: %s\n",
                     std::strerror(errno));
        return 126;
      }
      int status = 126;
      std::string run_error;
      if (!classix_run_classic_pef(resolved, opt.sysroot,
                                   static_cast<int>(classic_argv.size()),
                                   classic_argv.data(), classic_env.data(), status, run_error)) {
        std::fprintf(stderr, "cocaine: Classix PEF launch failed: %s\n", run_error.c_str());
        return 126;
      }
      return status;
    }
#endif
    launcher = opt.sysroot + "/System/Library/Frameworks/Carbon.framework/Versions/A/Support/LaunchCFMApp";
    if (!load_macho(launcher, Arch::PPC, exe, err)) {
      std::fprintf(stderr, "cocaine: cannot load Leopard's LaunchCFMApp: %s\n", err.c_str());
      return 126;
    }
  } else if (prefer && !want && load_macho(resolved, prefer, exe, err)) {
    // Loaded the preferred half.
  } else if (!load_macho(resolved, want, exe, err)) {
    std::fprintf(stderr, "cocaine: %s\n", err.c_str());
    return 126;
  }
  if (info_only) {
    print_info(exe);
    return 0;
  }
  if (exe.too_new_command) {
    // Leopard's dyld would stop at the command with a bare "unknown required
    // load command" and a breakpoint: say what it means instead.
    std::string needs = "Mac OS X 10.6 or later";
    const u32 major = exe.min_os >> 16, minor = (exe.min_os >> 8) & 0xFF;
    if (major == 10 && minor > 5) {
      needs = "Mac OS X 10." + std::to_string(minor) + " or later";
    } else if (major > 10) {
      needs = "macOS " + std::to_string(major) + " or later";
    }
    std::fprintf(stderr,
                 "cocaine: %s is built for %s (it has load command 0x%x, which Leopard's dynamic "
                 "linker cannot follow); cocaine runs programs made for Mac OS X 10.5 and earlier\n",
                 exe.path.c_str(), needs.c_str(), exe.too_new_command);
    if (!std::getenv("COCAINE_NO_VIEWER")) show_too_new_alert(exe.path, needs);
    return 126;
  }
  if (!configure_legacy_ui_scale(exe.dylibs, err, bundle_id) || !configure_host_display(err)) {
    std::fprintf(stderr, "cocaine: %s\n", err.c_str());
    return 126;
  }

  GuestMemory mem;
  if (!mem.init(exe.big_endian, err)) {
    std::fprintf(stderr, "cocaine: %s\n", err.c_str());
    return 126;
  }

  std::vector<std::string> guest_argv;
#ifdef COCAINE_CLASSIX_EXPERIMENT
  if (classic_bridge) {
    guest_argv = {launcher, "-c", kClassicBootstrap};
  } else
#endif
  if (pef) {
    std::string guest_target = resolved;
    if (guest_target.size() > opt.sysroot.size() &&
        guest_target.compare(0, opt.sysroot.size(), opt.sysroot) == 0 &&
        guest_target[opt.sysroot.size()] == '/') guest_target.erase(0, opt.sysroot.size());
    guest_argv = {launcher, guest_target};
  } else {
    guest_argv = {resolved};
  }
  for (int k = i + 1; k < argc; k++) guest_argv.push_back(argv[k]);
  // The guest inherits this environment, minus the DYLD_ variables: those
  // steer this Mac's dynamic linker and name libraries the guest can't load.
  // Variables meant for the guest's own dyld come in through --env.
  std::vector<std::string> guest_env;
  for (char** e = environ; *e; e++) {
    if (strncmp(*e, "DYLD_", 5) == 0) continue;
#ifdef COCAINE_CLASSIX_EXPERIMENT
    if (classic_bridge && strncmp(*e, "PYTHON", 6) == 0) continue;
#endif
    guest_env.push_back(*e);
  }
  for (const std::string& entry : extra_env) {
#ifdef COCAINE_CLASSIX_EXPERIMENT
    if (classic_bridge && entry.compare(0, 6, "PYTHON") == 0) continue;
#endif
    guest_env.push_back(entry);
  }
#ifdef COCAINE_CLASSIX_EXPERIMENT
  if (classic_bridge) guest_env.push_back("PYTHONDONTWRITEBYTECODE=1");
#endif

  {
    // The session's own /var/run and /var/tmp/mds (kernel/paths.h): its
    // first process is the one whose pid names it.
    int root = 0;
    if (opt.session.empty() || sscanf(opt.session.c_str(), "cocaine.session.%d.", &root) != 1 ||
        root <= 0) {
      root = getpid();
    }
    set_session_files(root);
  }
  Process proc(exe.arch, mem, opt);
  if (!proc.load(exe, guest_argv, guest_env, err)) {
    std::fprintf(stderr, "cocaine: %s\n", err.c_str());
#ifdef COCAINE_CLASSIX_EXPERIMENT
    if (classic_bridge) close(classic_launch.fork);
#endif
    return 126;
  }
  int status = proc.run();
#ifdef COCAINE_CLASSIX_EXPERIMENT
  if (classic_bridge) {
    close(classic_launch.fork);
    if (!classic_launch.started) {
      std::fprintf(stderr, "cocaine: Classic QuickDraw bootstrap did not enter the 68k runtime\n");
      if (!status) status = 126;
    }
  }
#endif
  // Leave without unwinding: other guest threads may still be running, and
  // must not find the process's memory and locks torn down under them.
  fflush(nullptr);
  _exit(status);
}
