// File Manager, Alias Manager, Folder Manager and Standard File calls Classix
// left as stubs. Everything goes through the Leopard-backed bridge in
// classix_file_manager.cpp: names resolve with FSMakeFSSpec, catalog data
// comes from PBGetCatInfoSync.
#include "kernel/classix_toolbox_internal.h"
#include "kernel/classix_file_manager.h"
#include "kernel/classix_standard_file.h"
#include "kernel/classix_fragments.h"

#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <copyfile.h>
#include <map>
#include <tuple>
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace {
using namespace classix_tb;

const ClassixOpenRoot kRoot = classix_open_guest_root;
constexpr int16_t kNsvErr = -35;
constexpr int16_t kFnfErr = -43;
constexpr int16_t kBdNamErr = -37;
constexpr int16_t kRfNumErr = -51;
constexpr int16_t kDirNFErr = -120;
constexpr int16_t kWrgVolTypErr = -123;
constexpr int16_t kNotAFileErr = -1302;
constexpr int16_t kFBsyErr = -47;
constexpr int16_t kErrFSNoMoreItems = -1417;
constexpr int16_t kErrFSRefsDifferent = -1420;
constexpr int16_t kErrFSForkExists = -1421;
constexpr int16_t kErrFSBadIteratorFlags = -1422;
constexpr int16_t kErrFSIteratorNotFound = -1423;
constexpr int16_t kErrFSForkNotFound = -1409;
constexpr int16_t kErrFSBadForkName = -1402;
constexpr int16_t kErrFSBadFSRef = -1401;
constexpr int16_t kErrFSNotAFolder = -1407;
constexpr int16_t kErrFSBadPosMode = -1412;
constexpr uint32_t kMacEpoch = 2082844800u;
constexpr char kVolumeName[] = "Macintosh HD";

int16_t s(uint32_t value) { return static_cast<int16_t>(value); }
uint32_t arg(int16_t value) { return static_cast<uint32_t>(static_cast<int32_t>(value)); }

// A catalog object: a file or folder named `host` in folder `dir`, or the
// folder `dir` itself when the name is empty.
struct Item {
  uint32_t dir = 0;
  std::string host;
  std::string mac;
};

int16_t item_from_spec(Globals* g, uint32_t spec, Item& item) {
  if (!valid(g, spec, 7)) return kParamErr;
  uint32_t dir = r32(g, spec + 2);
  if (!classix_resolve_file_volume(g, s16(g, spec), dir)) return kNsvErr;
  const uint8_t length = r8(g, spec + 6);
  if (length > 63 || (length && !valid(g, spec + 7, length))) return kBdNamErr;
  item.dir = dir ? dir : g->classixDefaultDirectory;
  item.mac = pstring(g, spec + 6);
  if (item.mac == "." || item.mac == ".." ||
      item.mac.find_first_of(std::string("\0/:", 3)) != std::string::npos)
    return kBdNamErr;
  item.host = item.mac.empty() ? std::string() : classix_mac_filename(item.mac);
  return classix_filename_error(g, item.dir, item.host);
}

// A (vRefNum, dirID, name) triple; the name may be a partial path. A missing
// final component is fnfErr, which callers creating objects ignore.
int16_t item_from_name(Globals* g, State* st, int16_t volume, uint32_t dir, uint32_t name,
                       Item& item) {
  if (!name || (valid(g, name) && r8(g, name) == 0)) {
    if (!classix_resolve_file_volume(g, volume, dir)) return kNsvErr;
    item.dir = dir ? dir : g->classixDefaultDirectory;
    item.host.clear();
    item.mac.clear();
    return 0;
  }
  if (!valid(g, name)) return kParamErr;
  Scratch spec(g, 70);
  const int16_t error = s(call(InterfaceLib_FSMakeFSSpec, g, st,
                               {arg(volume), dir, name, spec.address()}));
  if (error && error != kFnfErr) return error;
  const int16_t spec_error = item_from_spec(g, spec.address(), item);
  return spec_error ? spec_error : error;
}

void write_spec(Globals* g, uint32_t spec, const Item& item) {
  if (!spec) return;
  std::memset(ptr(g, spec), 0, 70);
  w16(g, spec, 0xff9c);
  w32(g, spec + 2, item.dir);
  write_pascal(g, spec + 6, item.mac, 63);
}

// The same object as a parent folder plus a name (for renames, moves, deletes).
int16_t named(Globals* g, Item& item) {
  if (!item.host.empty()) return 0;
  const std::string name = classix_directory_host_name(g, item.dir);
  if (name.empty()) return -54;
  item.host = name;
  if (!classix_catalog_name(name, item.mac)) item.mac.clear();
  item.dir = classix_parent_directory(g, item.dir);
  return 0;
}

int16_t stat_item(Globals* g, const Item& item, struct stat& status) {
  const int parent = classix_open_directory(g, item.dir, kRoot);
  if (parent < 0) return errno == ENOENT ? kDirNFErr : classix_errno_error(errno);
  const int fd = item.host.empty() ? parent :
      classix_open_item(g, item.dir, parent, item.host, O_RDONLY | O_NONBLOCK, kRoot, false);
  const int result = fd < 0 ? -1 : ::fstat(fd, &status);
  const int error = errno;
  if (fd >= 0 && fd != parent) ::close(fd);
  ::close(parent);
  return result < 0 ? classix_errno_error(error) : 0;
}

// The folder an item names (the folder itself, or a named subfolder).
int16_t folder_of(Globals* g, const Item& item, uint32_t& folder) {
  struct stat status{};
  if (const int16_t error = stat_item(g, item, status)) return error == kFnfErr ? kDirNFErr : error;
  if (!S_ISDIR(status.st_mode)) return kDirNFErr;
  folder = item.host.empty() ? item.dir : classix_child_directory(g, item.dir, item.host);
  return folder ? 0 : kDirNFErr;
}

// Seconds since 1904 in local time, as the classic catalog keeps them.
uint32_t mac_time(time_t seconds) {
  tm local{};
  ::localtime_r(&seconds, &local);
  return static_cast<uint32_t>(static_cast<int64_t>(seconds) + local.tm_gmtoff + kMacEpoch);
}
time_t unix_time(uint32_t mac) {
  const time_t guess = static_cast<time_t>(int64_t{mac} - kMacEpoch);
  tm local{};
  ::localtime_r(&guess, &local);
  return guess - local.tm_gmtoff;
}
int32_t utc_offset() {
  const time_t now = ::time(nullptr);
  tm local{};
  ::localtime_r(&now, &local);
  return static_cast<int32_t>(local.tm_gmtoff);
}

// Sets creation and/or modification dates (Unix seconds; 0 leaves one alone).
int16_t set_dates(Globals* g, const Item& item, time_t created, time_t modified) {
  if (!created && !modified) return 0;
  if (const int16_t error = classix_writable_filename_error(g, item.dir, item.host, kRoot))
    return error;
  const int parent = classix_open_writable_directory(g, item.dir, kRoot);
  if (parent < 0) return classix_errno_error(errno);
  const int fd = item.host.empty() ? parent :
      classix_open_item(g, item.dir, parent, item.host, O_RDONLY | O_NONBLOCK, kRoot, true);
  const int open_error = errno;
  if (!item.host.empty()) ::close(parent);
  if (fd < 0) return classix_errno_error(open_error);
  int16_t error = 0;
  if (modified) {
    const timespec times[2] = {{0, UTIME_OMIT}, {modified, 0}};
    if (::futimens(fd, times) < 0) error = classix_errno_error(errno);
  }
  if (created && !error) {
    attrlist list{};
    list.bitmapcount = ATTR_BIT_MAP_COUNT;
    list.commonattr = ATTR_CMN_CRTIME;
    timespec value{created, 0};
    if (::fsetattrlist(fd, &list, &value, sizeof(value), 0) < 0) error = classix_errno_error(errno);
  }
  ::close(fd);
  return error;
}

struct CatInfo {
  bool folder = false;
  uint8_t attributes = 0;
  uint8_t finder[16]{};
  uint8_t extended[16]{};
  uint32_t id = 0, parent = 0;
  uint32_t data_length = 0, data_physical = 0, resource_length = 0, resource_physical = 0;
  uint32_t created = 0, modified = 0, backup = 0;
  uint16_t valence = 0;
  std::string mac;
};

// PBGetCatInfo on the item, or on entry `index` (from 1) of folder item.dir.
int16_t cat_info(Globals* g, State* st, const Item& item, CatInfo& info, int16_t index = 0) {
  if (!index && !item.host.empty() && item.mac.empty()) return kBdNamErr;
  Scratch pb(g, 108);
  Scratch name(g, 256);
  w32(g, pb.address() + 18, name.address());
  w16(g, pb.address() + 22, 0xff9c);
  w32(g, pb.address() + 48, item.dir);
  if (index) w16(g, pb.address() + 28, static_cast<uint16_t>(index));
  else if (item.host.empty()) w16(g, pb.address() + 28, 0xffff);
  else write_pascal(g, name.address(), item.mac, 63);
  const int16_t error = s(call(InterfaceLib_PBGetCatInfoSync, g, st, {pb.address()}));
  if (error) return error;
  const uint32_t p = pb.address();
  info.attributes = r8(g, p + 30);
  info.folder = info.attributes & 0x10;
  std::memcpy(info.finder, ptr(g, p + 32), 16);
  std::memcpy(info.extended, ptr(g, p + 84), 16);
  info.id = r32(g, p + 48);
  info.parent = r32(g, p + 100);
  info.created = r32(g, p + 72);
  info.modified = r32(g, p + 76);
  info.backup = r32(g, p + 80);
  if (info.folder) {
    info.valence = r16(g, p + 52);
  } else {
    info.data_length = r32(g, p + 54);
    info.data_physical = r32(g, p + 58);
    info.resource_length = r32(g, p + 64);
    info.resource_physical = r32(g, p + 68);
  }
  info.mac = index || item.host.empty() ? pstring(g, name.address()) : item.mac;
  return 0;
}

// ---- Volume ----------------------------------------------------------------

struct VolumeStats {
  uint64_t total = 0, free = 0;
  uint32_t created = 0;
};
VolumeStats volume_stats() {
  VolumeStats stats;
  const int fd = classix_open_guest_root();
  if (fd < 0) return stats;
  struct statfs fs{};
  if (::fstatfs(fd, &fs) == 0) {
    stats.total = uint64_t{fs.f_blocks} * fs.f_bsize;
    stats.free = uint64_t{fs.f_bavail} * fs.f_bsize;
  }
  struct stat status{};
  if (::fstat(fd, &status) == 0) stats.created = mac_time(status.st_birthtimespec.tv_sec);
  ::close(fd);
  return stats;
}

// Classic programs keep byte counts in signed 32 bits.
constexpr uint64_t kClassicLimit = 0x7fff0000u;
struct Blocks {
  uint32_t size, total, free;
};
Blocks classic_blocks(const VolumeStats& stats) {
  const uint64_t total = std::min(stats.total, kClassicLimit);
  const uint64_t free = std::min(stats.free, total);
  uint32_t size = 512;
  while (total / size > 0xffff) size *= 2;
  return {size, static_cast<uint32_t>(total / size), static_cast<uint32_t>(free / size)};
}

bool volume_selected(Globals* g, uint32_t pb, int16_t index) {
  if (index > 0) return index == 1;
  if (index < 0) {
    std::string name = pstring(g, r32(g, pb + 18));
    if (!name.empty() && name.back() == ':') name.pop_back();
    return strcasecmp(name.c_str(), kVolumeName) == 0;
  }
  const int16_t volume = s16(g, pb + 22);
  uint32_t dir = 0;
  return volume == 1 || classix_resolve_file_volume(g, volume, dir);
}

// level 0: VolumeParam, 1: HVolumeParam, 2: XVolumeParam.
int16_t get_volume_info(Globals* g, uint32_t pb, int level) {
  if (!valid(g, pb, level == 2 ? 138 : level == 1 ? 122 : 64)) return kParamErr;
  const int16_t index = s16(g, pb + 28);
  if (!volume_selected(g, pb, index)) return kNsvErr;
  const VolumeStats stats = volume_stats();
  const Blocks blocks = classic_blocks(stats);
  const uint32_t name = r32(g, pb + 18);
  if (name && valid(g, name, 28)) write_pascal(g, name, kVolumeName, 27);
  const int16_t volume = s16(g, pb + 22);
  w16(g, pb + 22, level == 0 && volume < -100 && index == 0 ? static_cast<uint16_t>(volume) : 0xff9c);
  w32(g, pb + 30, stats.created);
  w32(g, pb + 34, mac_time(::time(nullptr)));
  w16(g, pb + 38, 0);
  w16(g, pb + 40, 0);
  w16(g, pb + 42, 0);
  w16(g, pb + 44, 0);
  w16(g, pb + 46, static_cast<uint16_t>(blocks.total));
  w32(g, pb + 48, blocks.size);
  w32(g, pb + 52, blocks.size * 4);
  w16(g, pb + 56, 0);
  w32(g, pb + 58, 0x10000);
  w16(g, pb + 62, static_cast<uint16_t>(blocks.free));
  if (level >= 1) {
    w16(g, pb + 64, 0x4244);  // 'BD': HFS
    w16(g, pb + 66, 1);
    w16(g, pb + 68, static_cast<uint16_t>(-33));
    w16(g, pb + 70, 0);
    w32(g, pb + 72, 0);
    w16(g, pb + 76, 0);
    w32(g, pb + 78, 0);
    w32(g, pb + 82, 0);
    w32(g, pb + 86, 0);
    std::memset(ptr(g, pb + 90), 0, 32);
  }
  if (level == 2) {
    w32(g, pb + 122, static_cast<uint32_t>(stats.total >> 32));
    w32(g, pb + 126, static_cast<uint32_t>(stats.total));
    w32(g, pb + 130, static_cast<uint32_t>(stats.free >> 32));
    w32(g, pb + 134, static_cast<uint32_t>(stats.free));
  }
  return 0;
}

// ---- Parameter blocks --------------------------------------------------------

using PBHandler = int16_t (*)(Globals*, State*, uint32_t);

// Runs a parameter-block call; async calls complete at once and then run
// their completion routine with the block in A0 (r3 natively).
void run_pb(Globals* g, State* st, PBHandler handler, bool async, size_t size) {
  const uint32_t pb = st->r3;
  if (!valid(g, pb, size)) {
    st->r3 = err(kParamErr);
    return;
  }
  w16(g, pb + 16, 1);
  const int16_t error = handler(g, st, pb);
  w16(g, pb + 16, static_cast<uint16_t>(error));
  if (async) {
    const uint32_t completion = r32(g, pb + 12);
    if (completion) classix_toolbox_call_guest(g, st, completion, 0x00009802, {pb});
  }
  st->r3 = err(error);
}

#define CLASSIX_PB_SYNC(name, handler, size) \
  CLASSIX_TOOLBOX(PB##name##Sync) { run_pb(globals, state, handler, false, size); }
#define CLASSIX_PB_ASYNC(name, handler, size) \
  CLASSIX_TOOLBOX(PB##name##Async) { run_pb(globals, state, handler, true, size); }
#define CLASSIX_PB(name, handler, size) \
  CLASSIX_PB_SYNC(name, handler, size)  \
  CLASSIX_PB_ASYNC(name, handler, size)

int16_t pb_item(Globals* g, State* st, uint32_t pb, bool hierarchical, Item& item) {
  return item_from_name(g, st, s16(g, pb + 22), hierarchical ? r32(g, pb + 48) : 0,
                        r32(g, pb + 18), item);
}

// Opening.
int16_t open_item(Globals* g, const Item& item, uint8_t permission, uint32_t output,
                  bool resource) {
  if (item.host.empty()) return kFnfErr;
  return classix_open_data_fork(g, item.dir, item.host, permission, output, kRoot, resource);
}
int16_t pb_open(Globals* g, State* st, uint32_t pb, bool hierarchical, bool resource) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, hierarchical, item)) return error;
  return open_item(g, item, r8(g, pb + 27), pb + 24, resource);
}
uint8_t deny_permission(int16_t modes) {
  uint8_t permission = modes & 3;
  if (permission == 3 && !(modes & 0x20)) permission = 4;  // shared read/write
  return permission;
}
int16_t pb_open_deny(Globals* g, State* st, uint32_t pb, bool resource) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, true, item)) return error;
  return open_item(g, item, deny_permission(s16(g, pb + 26)), pb + 24, resource);
}
int16_t pb_open_df(Globals* g, State* st, uint32_t pb) { return pb_open(g, st, pb, false, false); }
int16_t pb_hopen_df(Globals* g, State* st, uint32_t pb) { return pb_open(g, st, pb, true, false); }
int16_t pb_open_rf(Globals* g, State* st, uint32_t pb) { return pb_open(g, st, pb, false, true); }
int16_t pb_hopen_rf(Globals* g, State* st, uint32_t pb) { return pb_open(g, st, pb, true, true); }
int16_t pb_hopen_deny(Globals* g, State* st, uint32_t pb) { return pb_open_deny(g, st, pb, false); }
int16_t pb_hopen_rf_deny(Globals* g, State* st, uint32_t pb) { return pb_open_deny(g, st, pb, true); }

// Creating and deleting.
int16_t create_item(Globals* g, int16_t lookup, const Item& item, uint32_t creator, uint32_t type) {
  if (lookup && lookup != kFnfErr) return lookup;
  if (item.host.empty()) return kBdNamErr;
  return classix_create_file(g, item.dir, item.host, creator, type, kRoot);
}
int16_t pb_create_common(Globals* g, State* st, uint32_t pb, bool hierarchical) {
  Item item;
  const int16_t error = pb_item(g, st, pb, hierarchical, item);
  return create_item(g, error, item, 0, 0);
}
int16_t pb_create(Globals* g, State* st, uint32_t pb) { return pb_create_common(g, st, pb, false); }
int16_t pb_hcreate(Globals* g, State* st, uint32_t pb) { return pb_create_common(g, st, pb, true); }

int16_t create_folder(Globals* g, int16_t lookup, const Item& item, uint32_t& created) {
  if (lookup && lookup != kFnfErr) return lookup;
  if (item.host.empty()) return kBdNamErr;
  return classix_create_directory(g, item.dir, item.host, created, kRoot);
}
int16_t pb_dir_create(Globals* g, State* st, uint32_t pb) {
  Item item;
  const int16_t lookup = pb_item(g, st, pb, true, item);
  uint32_t created = 0;
  const int16_t error = create_folder(g, lookup, item, created);
  if (!error) w32(g, pb + 48, created);
  return error;
}

int16_t delete_item(Globals* g, Item item) {
  if (const int16_t error = named(g, item)) return error;
  return classix_delete_file(g, item.dir, item.host, kRoot);
}
int16_t pb_delete_common(Globals* g, State* st, uint32_t pb, bool hierarchical) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, hierarchical, item)) return error;
  return delete_item(g, item);
}
int16_t pb_delete(Globals* g, State* st, uint32_t pb) { return pb_delete_common(g, st, pb, false); }
int16_t pb_hdelete(Globals* g, State* st, uint32_t pb) { return pb_delete_common(g, st, pb, true); }

// Renaming, moving, exchanging, locking.
int16_t host_name(Globals* g, uint32_t name, std::string& host) {
  if (!name || !valid(g, name)) return kParamErr;
  std::string mac = pstring(g, name);
  if (!mac.empty() && mac.front() == ':') mac.erase(0, 1);
  if (!mac.empty() && mac.back() == ':') mac.pop_back();
  if (mac.empty() || mac.size() > 31 || mac == "." || mac == ".." ||
      mac.find_first_of(std::string("\0/:", 3)) != std::string::npos)
    return kBdNamErr;
  host = classix_mac_filename(mac);
  return 0;
}
int16_t rename_item(Globals* g, Item item, const std::string& new_host) {
  if (const int16_t error = named(g, item)) return error;
  return classix_rename_file(g, item.dir, item.host, new_host, kRoot);
}
int16_t pb_rename_common(Globals* g, State* st, uint32_t pb, bool hierarchical) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, hierarchical, item)) return error;
  std::string host;
  if (const int16_t error = host_name(g, r32(g, pb + 28), host)) return error;
  return rename_item(g, item, host);
}
int16_t pb_rename(Globals* g, State* st, uint32_t pb) { return pb_rename_common(g, st, pb, false); }
int16_t pb_hrename(Globals* g, State* st, uint32_t pb) { return pb_rename_common(g, st, pb, true); }

int16_t move_item(Globals* g, Item item, uint32_t destination) {
  if (const int16_t error = named(g, item)) return error;
  return classix_move_file(g, item.dir, item.host, destination, kRoot);
}
int16_t pb_cat_move(Globals* g, State* st, uint32_t pb) {
  Item item, target;
  if (const int16_t error = pb_item(g, st, pb, true, item)) return error;
  if (const int16_t error = item_from_name(g, st, s16(g, pb + 22), r32(g, pb + 36),
                                           r32(g, pb + 28), target))
    return error == kFnfErr ? kDirNFErr : error;
  uint32_t destination = 0;
  if (const int16_t error = folder_of(g, target, destination)) return error;
  return move_item(g, item, destination);
}

int16_t exchange_items(Globals* g, const Item& a, const Item& b) {
  if (a.host.empty() || b.host.empty()) return kNotAFileErr;
  return classix_exchange_files(g, a.dir, a.host, b.dir, b.host, kRoot);
}
int16_t pb_exchange_files(Globals* g, State* st, uint32_t pb) {
  Item a, b;
  if (const int16_t error = item_from_name(g, st, s16(g, pb + 22), r32(g, pb + 48),
                                           r32(g, pb + 18), a)) return error;
  if (const int16_t error = item_from_name(g, st, s16(g, pb + 22), r32(g, pb + 36),
                                           r32(g, pb + 28), b)) return error;
  return exchange_items(g, a, b);
}

int16_t lock_item(Globals* g, const Item& item, bool locked) {
  if (item.host.empty()) return kNotAFileErr;
  return classix_set_file_lock(g, item.dir, item.host, locked, kRoot);
}
template <bool hierarchical, bool locked>
int16_t pb_lock(Globals* g, State* st, uint32_t pb) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, hierarchical, item)) return error;
  return lock_item(g, item, locked);
}

// PBHMoveRename: move to ioNewName in ioNewDirID, optionally renaming to ioCopyName.
int16_t pb_move_rename(Globals* g, State* st, uint32_t pb) {
  Item item, target;
  if (const int16_t error = pb_item(g, st, pb, true, item)) return error;
  if (const int16_t error = named(g, item)) return error;
  if (const int16_t error = item_from_name(g, st, s16(g, pb + 24), r32(g, pb + 36),
                                           r32(g, pb + 28), target))
    return error == kFnfErr ? kDirNFErr : error;
  uint32_t destination = 0;
  if (const int16_t error = folder_of(g, target, destination)) return error;
  std::string new_host = item.host;
  if (r32(g, pb + 32))
    if (const int16_t error = host_name(g, r32(g, pb + 32), new_host)) return error;
  if (new_host != item.host) {
    if (const int16_t error = classix_rename_file(g, item.dir, item.host, new_host, kRoot))
      return error;
    item.host = new_host;
  }
  if (destination == item.dir || (destination == 0 && item.dir == g->classixDefaultDirectory))
    return 0;
  return classix_move_file(g, item.dir, item.host, destination, kRoot);
}

// PBHCopyFile: copies data, resource fork and Finder info to a new file.
int16_t copy_file(Globals* g, const Item& source, uint32_t destination, const std::string& name) {
  if (source.host.empty()) return kNotAFileErr;
  if (const int16_t error = classix_writable_filename_error(g, destination, name, kRoot))
    return error;
  const int from_dir = classix_open_directory(g, source.dir, kRoot);
  if (from_dir < 0) return classix_errno_error(errno);
  const int from = classix_open_item(g, source.dir, from_dir, source.host, O_RDONLY, kRoot, false);
  int error_number = errno;
  ::close(from_dir);
  if (from < 0) return classix_errno_error(error_number);
  struct stat status{};
  if (::fstat(from, &status) < 0 || !S_ISREG(status.st_mode)) {
    ::close(from);
    return kNotAFileErr;
  }
  const int to_dir = classix_open_writable_directory(g, destination, kRoot);
  if (to_dir < 0) {
    error_number = errno;
    ::close(from);
    return classix_errno_error(error_number);
  }
  const int to = ::openat(to_dir, name.c_str(),
                          O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
  error_number = errno;
  int16_t error = to < 0 ? classix_errno_error(error_number) : 0;
  if (!error && ::fcopyfile(from, to, nullptr, COPYFILE_DATA | COPYFILE_XATTR) < 0) {
    error = classix_errno_error(errno);
    ::unlinkat(to_dir, name.c_str(), 0);
  }
  if (to >= 0) ::close(to);
  ::close(to_dir);
  ::close(from);
  return error;
}
int16_t pb_copy_file(Globals* g, State* st, uint32_t pb) {
  Item item, target;
  if (const int16_t error = pb_item(g, st, pb, true, item)) return error;
  if (const int16_t error = item_from_name(g, st, s16(g, pb + 24), r32(g, pb + 36),
                                           r32(g, pb + 28), target))
    return error == kFnfErr ? kDirNFErr : error;
  uint32_t destination = 0;
  if (const int16_t error = folder_of(g, target, destination)) return error;
  std::string name = item.host;
  if (r32(g, pb + 32))
    if (const int16_t error = host_name(g, r32(g, pb + 32), name)) return error;
  return copy_file(g, item, destination, name);
}

// Finder info. PBGetFInfo's index counts files only.
int16_t pb_get_finfo_common(Globals* g, State* st, uint32_t pb, bool hierarchical) {
  const int16_t index = s16(g, pb + 28);
  Item item;
  CatInfo info;
  if (index > 0) {
    uint32_t dir = hierarchical ? r32(g, pb + 48) : 0;
    if (!classix_resolve_file_volume(g, s16(g, pb + 22), dir)) return kNsvErr;
    item.dir = dir ? dir : g->classixDefaultDirectory;
    int16_t found = 0;
    for (int16_t entry = 1;; ++entry) {
      if (const int16_t error = cat_info(g, st, item, info, entry)) return error;
      if (!info.folder && ++found == index) break;
    }
    if (const uint32_t name = r32(g, pb + 18)) write_pascal(g, name, info.mac, 63);
  } else {
    if (const int16_t error = pb_item(g, st, pb, hierarchical, item)) return error;
    if (item.host.empty()) return kFnfErr;
    if (const int16_t error = cat_info(g, st, item, info)) return error;
    if (info.folder) return kFnfErr;
  }
  w16(g, pb + 24, 0);
  w8(g, pb + 30, info.attributes);
  w8(g, pb + 31, 0);
  std::memcpy(ptr(g, pb + 32), info.finder, 16);
  w32(g, pb + 48, info.id);
  w16(g, pb + 52, 0);
  w32(g, pb + 54, info.data_length);
  w32(g, pb + 58, info.data_physical);
  w16(g, pb + 62, 0);
  w32(g, pb + 64, info.resource_length);
  w32(g, pb + 68, info.resource_physical);
  w32(g, pb + 72, info.created);
  w32(g, pb + 76, info.modified);
  return 0;
}
int16_t pb_get_finfo(Globals* g, State* st, uint32_t pb) { return pb_get_finfo_common(g, st, pb, false); }
int16_t pb_hget_finfo(Globals* g, State* st, uint32_t pb) { return pb_get_finfo_common(g, st, pb, true); }

int16_t set_finder_info(Globals* g, State* st, const Item& item, uint32_t info) {
  if (item.host.empty()) return kFnfErr;
  Scratch spec(g, 70);
  write_spec(g, spec.address(), item);
  return s(call(InterfaceLib_FSpSetFInfo, g, st, {spec.address(), info}));
}
int16_t get_finder_info(Globals* g, State* st, const Item& item, uint32_t info) {
  if (item.host.empty()) return kFnfErr;
  if (!valid(g, info, 16)) return kParamErr;
  Scratch spec(g, 70);
  write_spec(g, spec.address(), item);
  return s(call(InterfaceLib_FSpGetFInfo, g, st, {spec.address(), info}));
}
int16_t pb_set_finfo_common(Globals* g, State* st, uint32_t pb, bool hierarchical) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, hierarchical, item)) return error;
  if (const int16_t error = set_finder_info(g, st, item, pb + 32)) return error;
  const uint32_t created = r32(g, pb + 72), modified = r32(g, pb + 76);
  return set_dates(g, item, created ? unix_time(created) : 0, modified ? unix_time(modified) : 0);
}
int16_t pb_set_finfo(Globals* g, State* st, uint32_t pb) { return pb_set_finfo_common(g, st, pb, false); }
int16_t pb_hset_finfo(Globals* g, State* st, uint32_t pb) { return pb_set_finfo_common(g, st, pb, true); }

int16_t pb_set_cat_info(Globals* g, State* st, uint32_t pb) {
  Item item;
  if (const int16_t error = pb_item(g, st, pb, true, item)) return error;
  CatInfo info;
  if (const int16_t error = cat_info(g, st, item, info)) return error;
  if (!info.folder)
    if (const int16_t error = set_finder_info(g, st, item, pb + 32)) return error;
  const uint32_t created = r32(g, pb + 72), modified = r32(g, pb + 76);
  const int16_t error = set_dates(g, item, created ? unix_time(created) : 0,
                                  modified ? unix_time(modified) : 0);
  return error == -54 ? 0 : error;
}

int16_t pb_make_fsspec(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_FSMakeFSSpec, g, st,
                {arg(s16(g, pb + 22)), r32(g, pb + 48), r32(g, pb + 18), r32(g, pb + 28)}));
}

// Default volume and working directories.
int16_t pb_get_vol(Globals* g, State*, uint32_t pb) {
  if (const uint32_t name = r32(g, pb + 18)) write_pascal(g, name, kVolumeName, 27);
  w16(g, pb + 22, static_cast<uint16_t>(classix_working_directory(g, 0)));
  return 0;
}
int16_t pb_hget_vol(Globals* g, State* st, uint32_t pb) {
  if (!valid(g, pb, 52)) return kParamErr;
  pb_get_vol(g, st, pb);
  w32(g, pb + 28, 0);
  w16(g, pb + 32, 0xff9c);
  w32(g, pb + 48, g->classixDefaultDirectory);
  return 0;
}
int16_t pb_set_vol(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_SetVol, g, st, {0, arg(s16(g, pb + 22))}));
}
int16_t pb_hset_vol(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_HSetVol, g, st, {0, arg(s16(g, pb + 22)), r32(g, pb + 48)}));
}

int16_t open_wd(Globals* g, State* st, int16_t volume, uint32_t dir, uint32_t name, int16_t& wd) {
  Item item;
  if (!dir && (volume == -100 || volume == 1) && !name) dir = 2;
  if (const int16_t error = item_from_name(g, st, volume, dir, name, item))
    return error == kFnfErr ? kDirNFErr : error;
  uint32_t folder = 0;
  if (const int16_t error = folder_of(g, item, folder)) return error;
  wd = classix_working_directory(g, folder);
  return wd ? 0 : -121;  // tmwdoErr
}
int16_t pb_open_wd(Globals* g, State* st, uint32_t pb) {
  if (!valid(g, pb, 52)) return kParamErr;
  int16_t wd = 0;
  const int16_t error = open_wd(g, st, s16(g, pb + 22), r32(g, pb + 48), r32(g, pb + 18), wd);
  if (!error) w16(g, pb + 22, static_cast<uint16_t>(wd));
  return error;
}
int16_t close_wd(Globals* g, int16_t wd) {
  // Working directories stay valid: the bridge hands the same number out again
  // for the same folder, so closing one can't break another user of it.
  if (wd == 0 || wd == -100 || wd > 0) return 0;
  return g->classixWorkingDirectories.count(wd) ? 0 : kNsvErr;
}
int16_t pb_close_wd(Globals* g, State*, uint32_t pb) { return close_wd(g, s16(g, pb + 22)); }
int16_t pb_get_wd_info(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_PBGetWDInfoSync, g, st, {pb}));
}
int16_t pb_get_cat_info(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_PBGetCatInfoSync, g, st, {pb}));
}
int16_t pb_get_fcb_info(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_PBGetFCBInfoSync, g, st, {pb}));
}

// Open-file calls on ioRefNum.
const ClassixOpenFile* open_file(Globals* g, int16_t reference) {
  for (const auto& file : g->classixOpenFiles)
    if (file.reference == reference) return &file;
  return nullptr;
}
int16_t get_eof(Globals* g, State* st, int16_t reference, uint32_t& length) {
  Scratch out(g, 4);
  const int16_t error = s(call(InterfaceLib_GetEOF, g, st, {arg(reference), out.address()}));
  length = r32(g, out.address());
  return error;
}
int16_t get_fpos(Globals* g, State* st, int16_t reference, uint32_t& position) {
  Scratch out(g, 4);
  const int16_t error = s(call(InterfaceLib_GetFPos, g, st, {arg(reference), out.address()}));
  position = r32(g, out.address());
  return error;
}
int16_t pb_get_eof(Globals* g, State* st, uint32_t pb) {
  uint32_t length = 0;
  const int16_t error = get_eof(g, st, s16(g, pb + 24), length);
  if (!error) w32(g, pb + 28, length);
  return error;
}
int16_t pb_set_eof(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_SetEOF, g, st, {arg(s16(g, pb + 24)), r32(g, pb + 28)}));
}
int16_t pb_get_fpos(Globals* g, State* st, uint32_t pb) {
  uint32_t position = 0;
  const int16_t error = get_fpos(g, st, s16(g, pb + 24), position);
  w32(g, pb + 36, 0);
  w32(g, pb + 40, 0);
  w16(g, pb + 44, 0);
  if (!error) w32(g, pb + 46, position);
  return error;
}
int16_t pb_set_fpos(Globals* g, State* st, uint32_t pb) {
  const int16_t reference = s16(g, pb + 24);
  const int16_t error = s(call(InterfaceLib_SetFPos, g, st,
                               {arg(reference), r16(g, pb + 44) & 3u, r32(g, pb + 46)}));
  uint32_t position = 0;
  if (!get_fpos(g, st, reference, position)) w32(g, pb + 46, position);
  return error;
}
int16_t pb_allocate(Globals* g, State* st, uint32_t pb) {
  uint32_t length = 0;
  if (const int16_t error = get_eof(g, st, s16(g, pb + 24), length)) return error;
  w32(g, pb + 40, r32(g, pb + 36));
  return 0;
}
int16_t pb_flush_file(Globals* g, State* st, uint32_t pb) {
  uint32_t length = 0;
  return get_eof(g, st, s16(g, pb + 24), length);
}
int16_t pb_flush_vol(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_FlushVol, g, st, {0, arg(s16(g, pb + 22))}));
}
int16_t pb_range_lock(Globals* g, State* st, uint32_t pb) {
  uint32_t length = 0;
  return get_eof(g, st, s16(g, pb + 24), length);
}

int16_t pb_get_vinfo(Globals* g, State*, uint32_t pb) { return get_volume_info(g, pb, 0); }
int16_t pb_hget_vinfo(Globals* g, State*, uint32_t pb) { return get_volume_info(g, pb, 1); }
int16_t pb_xget_vinfo(Globals* g, State*, uint32_t pb) { return get_volume_info(g, pb, 2); }
int16_t pb_set_vinfo(Globals* g, State*, uint32_t pb) {
  uint32_t dir = 0;
  return classix_resolve_file_volume(g, s16(g, pb + 22), dir) ? -46 : kNsvErr;  // vLckdErr
}

// GetVolParmsInfoBuffer, version 3.
int16_t pb_hget_vol_parms(Globals* g, State*, uint32_t pb) {
  const uint32_t buffer = r32(g, pb + 32);
  const uint32_t requested = std::min<uint32_t>(r32(g, pb + 36), 24);
  if (!valid(g, buffer, requested ? requested : 1)) return kParamErr;
  uint8_t parms[24]{};
  const uint32_t attributes = (1u << 15) | (1u << 14) | (1u << 13) | (1u << 3);
  const uint32_t extended = (1u << 1) | (1u << 3);
  parms[1] = 3;
  for (unsigned i = 0; i < 4; ++i) {
    parms[2 + i] = static_cast<uint8_t>(attributes >> ((3 - i) * 8));
    parms[20 + i] = static_cast<uint8_t>(extended >> ((3 - i) * 8));
  }
  std::memcpy(ptr(g, buffer), parms, requested);
  w32(g, pb + 40, requested);
  return 0;
}

template <int16_t code>
int16_t pb_answer(Globals*, State*, uint32_t) { return code; }
int16_t pb_no_err(Globals*, State*, uint32_t) { return 0; }
}  // namespace

int16_t classix_open_spec_data_fork(InterfaceLib::Globals* globals, uint32_t spec,
                                    uint8_t permission, uint32_t reference_out) {
  Item item;
  if (const int16_t error = item_from_spec(globals, spec, item)) return error;
  return open_item(globals, item, permission, reference_out, false);
}

CLASSIX_PB(OpenDF, pb_open_df, 28)
CLASSIX_PB(HOpenDF, pb_hopen_df, 52)
CLASSIX_PB(HOpen, pb_hopen_df, 52)
CLASSIX_PB(OpenRF, pb_open_rf, 28)
CLASSIX_PB(HOpenRF, pb_hopen_rf, 52)
CLASSIX_PB(HOpenDeny, pb_hopen_deny, 52)
CLASSIX_PB(HOpenRFDeny, pb_hopen_rf_deny, 52)
CLASSIX_PB(Create, pb_create, 28)
CLASSIX_PB(HCreate, pb_hcreate, 52)
CLASSIX_PB(DirCreate, pb_dir_create, 52)
CLASSIX_PB(Delete, pb_delete, 28)
CLASSIX_PB(HDelete, pb_hdelete, 52)
CLASSIX_PB(Rename, pb_rename, 32)
CLASSIX_PB(HRename, pb_hrename, 52)
CLASSIX_PB(CatMove, pb_cat_move, 52)
CLASSIX_PB(ExchangeFiles, pb_exchange_files, 52)
CLASSIX_PB(HMoveRename, pb_move_rename, 52)
CLASSIX_PB(HCopyFile, pb_copy_file, 52)
CLASSIX_PB(SetFLock, (pb_lock<false, true>), 28)
CLASSIX_PB(RstFLock, (pb_lock<false, false>), 28)
CLASSIX_PB(HSetFLock, (pb_lock<true, true>), 52)
CLASSIX_PB(HRstFLock, (pb_lock<true, false>), 52)
CLASSIX_PB(GetFInfo, pb_get_finfo, 80)
CLASSIX_PB(HGetFInfo, pb_hget_finfo, 80)
CLASSIX_PB(SetFInfo, pb_set_finfo, 80)
CLASSIX_PB(HSetFInfo, pb_hset_finfo, 80)
CLASSIX_PB(SetCatInfo, pb_set_cat_info, 108)
CLASSIX_PB_ASYNC(GetCatInfo, pb_get_cat_info, 108)
CLASSIX_PB(MakeFSSpec, pb_make_fsspec, 52)
CLASSIX_PB(GetVol, pb_get_vol, 24)
CLASSIX_PB(HGetVol, pb_hget_vol, 52)
CLASSIX_PB(SetVol, pb_set_vol, 24)
CLASSIX_PB(HSetVol, pb_hset_vol, 52)
CLASSIX_PB(OpenWD, pb_open_wd, 52)
CLASSIX_PB(CloseWD, pb_close_wd, 24)
CLASSIX_PB_ASYNC(GetWDInfo, pb_get_wd_info, 52)
CLASSIX_PB_ASYNC(GetFCBInfo, pb_get_fcb_info, 62)
CLASSIX_PB(GetEOF, pb_get_eof, 32)
CLASSIX_PB(SetEOF, pb_set_eof, 32)
CLASSIX_PB(GetFPos, pb_get_fpos, 50)
CLASSIX_PB(SetFPos, pb_set_fpos, 50)
CLASSIX_PB(Allocate, pb_allocate, 44)
CLASSIX_PB(AllocContig, pb_allocate, 44)
CLASSIX_PB(FlushFile, pb_flush_file, 26)
CLASSIX_PB(FlushVol, pb_flush_vol, 24)
CLASSIX_PB(LockRange, pb_range_lock, 26)
CLASSIX_PB(UnlockRange, pb_range_lock, 26)
CLASSIX_PB(GetVInfo, pb_get_vinfo, 64)
CLASSIX_PB(HGetVInfo, pb_hget_vinfo, 122)
CLASSIX_PB(XGetVolInfo, pb_xget_vinfo, 138)
CLASSIX_PB(SetVInfo, pb_set_vinfo, 24)
CLASSIX_PB(HGetVolParms, pb_hget_vol_parms, 44)
CLASSIX_PB_SYNC(HTrashVolumeCaches, pb_no_err, 24)
// One local volume: no file IDs, catalog search, desktop database, sharing,
// foreign privileges, or MFS version numbers. These answer as such a
// volume does (paramErr, wrgVolTypErr).
CLASSIX_PB(CreateFileIDRef, pb_answer<kWrgVolTypErr>, 24)
CLASSIX_PB(DeleteFileIDRef, pb_answer<kWrgVolTypErr>, 24)
CLASSIX_PB(ResolveFileIDRef, pb_answer<kWrgVolTypErr>, 24)
CLASSIX_PB(CatSearch, pb_answer<kParamErr>, 24)
CLASSIX_PB(GetXCatInfo, pb_answer<kParamErr>, 24)
CLASSIX_PB(SetFVers, pb_answer<kWrgVolTypErr>, 24)
CLASSIX_PB(GetForeignPrivs, pb_answer<kParamErr>, 24)
CLASSIX_PB(SetForeignPrivs, pb_answer<kParamErr>, 24)
CLASSIX_PB(HGetDirAccess, pb_answer<kParamErr>, 24)
CLASSIX_PB(HSetDirAccess, pb_answer<kParamErr>, 24)
CLASSIX_PB(HMapID, pb_answer<kParamErr>, 24)
CLASSIX_PB(HMapName, pb_answer<kParamErr>, 24)
CLASSIX_PB(GetUGEntry, pb_answer<kParamErr>, 24)
CLASSIX_PB(HGetLogInInfo, pb_answer<kParamErr>, 24)
CLASSIX_PB(Share, pb_answer<kParamErr>, 24)
CLASSIX_PB(Unshare, pb_answer<kParamErr>, 24)
// No desktop database: callers fall back to the Desktop file / Finder info.
CLASSIX_TOOLBOX(PBDTGetPath) { run_pb(globals, state, pb_answer<kParamErr>, false, 24); }
CLASSIX_TOOLBOX(PBDTCloseDown) { run_pb(globals, state, pb_answer<kParamErr>, false, 24); }
CLASSIX_TOOLBOX(PBDTOpenInform) { run_pb(globals, state, pb_answer<kParamErr>, false, 24); }
CLASSIX_PB(DTAddAPPL, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTAddIcon, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTDelete, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTFlush, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTGetAPPL, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTGetComment, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTGetIcon, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTGetIconInfo, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTGetInfo, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTRemoveAPPL, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTRemoveComment, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTReset, pb_answer<kParamErr>, 24)
CLASSIX_PB(DTSetComment, pb_answer<kParamErr>, 24)
// The startup volume is always mounted and can't be ejected or unmounted;
// remote volumes can't be mounted.
CLASSIX_TOOLBOX(PBMountVol) { run_pb(globals, state, pb_answer<-55>, false, 24); }
CLASSIX_TOOLBOX(PBUnmountVol) { run_pb(globals, state, pb_answer<kFBsyErr>, false, 24); }
CLASSIX_TOOLBOX(PBUnmountVolImmed) { run_pb(globals, state, pb_answer<kFBsyErr>, false, 24); }
CLASSIX_TOOLBOX(PBEject) { run_pb(globals, state, pb_answer<kFBsyErr>, false, 24); }
CLASSIX_TOOLBOX(PBOffLine) { run_pb(globals, state, pb_answer<kFBsyErr>, false, 24); }
CLASSIX_TOOLBOX(PBGetVolMountInfoSize) { run_pb(globals, state, pb_answer<kParamErr>, false, 24); }
CLASSIX_TOOLBOX(PBGetVolMountInfo) { run_pb(globals, state, pb_answer<kParamErr>, false, 24); }
CLASSIX_TOOLBOX(PBVolumeMount) { run_pb(globals, state, pb_answer<kParamErr>, false, 24); }

// ---- High-level File Manager ------------------------------------------------

namespace {
void answer(State* st, int16_t error) { st->r3 = err(error); }
int16_t spec_item(Globals* g, uint32_t spec, Item& item) { return item_from_spec(g, spec, item); }
int16_t spec_target(Globals* g, uint32_t spec, uint32_t& folder) {
  Item item;
  if (const int16_t error = item_from_spec(g, spec, item)) return error;
  return folder_of(g, item, folder);
}
int16_t name_lock(Globals* g, State* st, int16_t volume, uint32_t dir, uint32_t name, bool locked) {
  Item item;
  if (const int16_t error = item_from_name(g, st, volume, dir, name, item)) return error;
  return lock_item(g, item, locked);
}
int16_t name_finfo(Globals* g, State* st, int16_t volume, uint32_t dir, uint32_t name,
                   uint32_t info, bool write) {
  Item item;
  if (const int16_t error = item_from_name(g, st, volume, dir, name, item)) return error;
  return write ? set_finder_info(g, st, item, info) : get_finder_info(g, st, item, info);
}
int16_t name_open(Globals* g, State* st, int16_t volume, uint32_t dir, uint32_t name,
                  uint8_t permission, uint32_t output, bool resource) {
  Item item;
  if (const int16_t error = item_from_name(g, st, volume, dir, name, item)) return error;
  return open_item(g, item, permission, output, resource);
}
}  // namespace

CLASSIX_TOOLBOX(Create) {
  Item item;
  const int16_t lookup = item_from_name(globals, state, s(state->r4), 0, state->r3, item);
  answer(state, create_item(globals, lookup, item, state->r5, state->r6));
}
CLASSIX_TOOLBOX(FSpCreate) {
  Item item;
  const int16_t error = spec_item(globals, state->r3, item);
  answer(state, error ? error : create_item(globals, 0, item, state->r4, state->r5));
}
CLASSIX_TOOLBOX(DirCreate) {
  Item item;
  const int16_t lookup = item_from_name(globals, state, s(state->r3), state->r4, state->r5, item);
  uint32_t created = 0;
  const int16_t error = create_folder(globals, lookup, item, created);
  if (!error) out32(globals, state->r6, created);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSpDirCreate) {
  Item item;
  int16_t error = spec_item(globals, state->r3, item);
  uint32_t created = 0;
  if (!error) error = create_folder(globals, 0, item, created);
  if (!error) out32(globals, state->r5, created);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSDelete) {
  Item item;
  int16_t error = item_from_name(globals, state, s(state->r4), 0, state->r3, item);
  answer(state, error ? error : delete_item(globals, item));
}
CLASSIX_TOOLBOX(HDelete) {
  Item item;
  int16_t error = item_from_name(globals, state, s(state->r3), state->r4, state->r5, item);
  answer(state, error ? error : delete_item(globals, item));
}
CLASSIX_TOOLBOX(Rename) {
  Item item;
  std::string host;
  int16_t error = item_from_name(globals, state, s(state->r4), 0, state->r3, item);
  if (!error) error = host_name(globals, state->r5, host);
  answer(state, error ? error : rename_item(globals, item, host));
}
CLASSIX_TOOLBOX(HRename) {
  Item item;
  std::string host;
  int16_t error = item_from_name(globals, state, s(state->r3), state->r4, state->r5, item);
  if (!error) error = host_name(globals, state->r6, host);
  answer(state, error ? error : rename_item(globals, item, host));
}
CLASSIX_TOOLBOX(FSpRename) {
  Item item;
  std::string host;
  int16_t error = spec_item(globals, state->r3, item);
  if (!error) error = host_name(globals, state->r4, host);
  answer(state, error ? error : rename_item(globals, item, host));
}
CLASSIX_TOOLBOX(CatMove) {
  Item item, target;
  int16_t error = item_from_name(globals, state, s(state->r3), state->r4, state->r5, item);
  if (!error) {
    error = item_from_name(globals, state, s(state->r3), state->r6, state->r7, target);
    if (error == kFnfErr) error = kDirNFErr;
  }
  uint32_t destination = 0;
  if (!error) error = folder_of(globals, target, destination);
  answer(state, error ? error : move_item(globals, item, destination));
}
CLASSIX_TOOLBOX(FSpCatMove) {
  Item item;
  uint32_t destination = 0;
  int16_t error = spec_item(globals, state->r3, item);
  if (!error) error = spec_target(globals, state->r4, destination);
  answer(state, error ? error : move_item(globals, item, destination));
}
CLASSIX_TOOLBOX(FSpExchangeFiles) {
  Item a, b;
  int16_t error = spec_item(globals, state->r3, a);
  if (!error) error = spec_item(globals, state->r4, b);
  answer(state, error ? error : exchange_items(globals, a, b));
}
CLASSIX_TOOLBOX(FSpSetFLock) {
  Item item;
  const int16_t error = spec_item(globals, state->r3, item);
  answer(state, error ? error : lock_item(globals, item, true));
}
CLASSIX_TOOLBOX(FSpRstFLock) {
  Item item;
  const int16_t error = spec_item(globals, state->r3, item);
  answer(state, error ? error : lock_item(globals, item, false));
}
CLASSIX_TOOLBOX(SetFLock) { answer(state, name_lock(globals, state, s(state->r4), 0, state->r3, true)); }
CLASSIX_TOOLBOX(RstFLock) { answer(state, name_lock(globals, state, s(state->r4), 0, state->r3, false)); }
CLASSIX_TOOLBOX(HSetFLock) {
  answer(state, name_lock(globals, state, s(state->r3), state->r4, state->r5, true));
}
CLASSIX_TOOLBOX(HRstFLock) {
  answer(state, name_lock(globals, state, s(state->r3), state->r4, state->r5, false));
}
CLASSIX_TOOLBOX(GetFInfo) {
  answer(state, name_finfo(globals, state, s(state->r4), 0, state->r3, state->r5, false));
}
CLASSIX_TOOLBOX(SetFInfo) {
  answer(state, name_finfo(globals, state, s(state->r4), 0, state->r3, state->r5, true));
}
CLASSIX_TOOLBOX(HGetFInfo) {
  answer(state, name_finfo(globals, state, s(state->r3), state->r4, state->r5, state->r6, false));
}
CLASSIX_TOOLBOX(HSetFInfo) {
  answer(state, name_finfo(globals, state, s(state->r3), state->r4, state->r5, state->r6, true));
}
CLASSIX_TOOLBOX(OpenDF) {
  answer(state, name_open(globals, state, s(state->r4), 0, state->r3, 0, state->r5, false));
}
CLASSIX_TOOLBOX(OpenRF) {
  answer(state, name_open(globals, state, s(state->r4), 0, state->r3, 0, state->r5, true));
}
CLASSIX_TOOLBOX(HOpenRF) {
  answer(state, name_open(globals, state, s(state->r3), state->r4, state->r5,
                          static_cast<uint8_t>(state->r6), state->r7, true));
}
CLASSIX_TOOLBOX(FSpOpenRF) {
  Item item;
  const int16_t error = spec_item(globals, state->r3, item);
  answer(state, error ? error :
      open_item(globals, item, static_cast<uint8_t>(state->r4), state->r5, true));
}
CLASSIX_TOOLBOX(HGetVol) {
  if (state->r3) write_pascal(globals, state->r3, kVolumeName, 27);
  out16(globals, state->r4, static_cast<uint16_t>(classix_working_directory(globals, 0)));
  out32(globals, state->r5, globals->classixDefaultDirectory);
  answer(state, 0);
}
CLASSIX_TOOLBOX(GetVInfo) {
  Scratch pb(globals, 64);
  w32(globals, pb.address() + 18, state->r4);
  w16(globals, pb.address() + 22, static_cast<uint16_t>(state->r3));
  const int16_t error = get_volume_info(globals, pb.address(), 0);
  if (!error) {
    out16(globals, state->r5, 0xff9c);
    const Blocks blocks = classic_blocks(volume_stats());
    out32(globals, state->r6, blocks.free * blocks.size);
  }
  answer(state, error);
}
CLASSIX_TOOLBOX(GetVRefNum) {
  const bool open = open_file(globals, s(state->r3));
  if (open) out16(globals, state->r4, 0xff9c);
  answer(state, open ? 0 : kRfNumErr);
}
CLASSIX_TOOLBOX(OpenWD) {
  int16_t wd = 0;
  const int16_t error = open_wd(globals, state, s(state->r3), state->r4, 0, wd);
  if (!error) out16(globals, state->r6, static_cast<uint16_t>(wd));
  answer(state, error);
}
CLASSIX_TOOLBOX(CloseWD) { answer(state, close_wd(globals, s(state->r3))); }
CLASSIX_TOOLBOX(GetWDInfo) {
  Scratch pb(globals, 52);
  w16(globals, pb.address() + 22, static_cast<uint16_t>(state->r3));
  const int16_t error = s(call(InterfaceLib_PBGetWDInfoSync, globals, state, {pb.address()}));
  if (!error) {
    out16(globals, state->r4, r16(globals, pb.address() + 32));
    out32(globals, state->r5, r32(globals, pb.address() + 48));
    out32(globals, state->r6, r32(globals, pb.address() + 28));
  }
  answer(state, error);
}
CLASSIX_TOOLBOX(Allocate) {
  uint32_t length = 0;
  answer(state, get_eof(globals, state, s(state->r3), length));
}
CLASSIX_TOOLBOX(AllocContig) {
  uint32_t length = 0;
  answer(state, get_eof(globals, state, s(state->r3), length));
}
CLASSIX_TOOLBOX(Eject) { answer(state, kFBsyErr); }
CLASSIX_TOOLBOX(UnmountVol) { answer(state, kFBsyErr); }
CLASSIX_TOOLBOX(FInitQueue) { answer(state, 0); }
CLASSIX_TOOLBOX(GetFSQHdr) { state->r3 = 0x360; }
CLASSIX_TOOLBOX(GetVCBQHdr) { state->r3 = 0x356; }

// ---- FSRef layer ----------------------------------------------------------------
//
// An FSRef is 80 opaque bytes: 'CxRF', a directory ID, and an interned host
// name (0 = the directory itself). Folders are always stored as themselves.

namespace {
constexpr uint32_t kRefMagic = 0x43785246;
constexpr int16_t kDupFNErr = -48;
constexpr int16_t kPosErr = -40;
constexpr int16_t kErrFSIteratorNotSupported = -1424;
constexpr uint32_t kCatInfoSize = 144;
constexpr uint32_t kUniStrSize = 512;

std::vector<std::string>& ref_names() {
  static std::vector<std::string> names{std::string()};
  return names;
}
uint32_t intern(const std::string& host) {
  static std::unordered_map<std::string, uint32_t> ids{{std::string(), 0}};
  const auto found = ids.find(host);
  if (found != ids.end()) return found->second;
  const uint32_t id = static_cast<uint32_t>(ref_names().size());
  ref_names().push_back(host);
  ids.emplace(host, id);
  return id;
}

int16_t write_ref(Globals* g, uint32_t ref, Item item) {
  if (!ref) return 0;
  if (!valid(g, ref, 80)) return kParamErr;
  if (!item.host.empty()) {
    struct stat status{};
    if (stat_item(g, item, status) == 0 && S_ISDIR(status.st_mode))
      if (const uint32_t child = classix_child_directory(g, item.dir, item.host)) {
        item.dir = child;
        item.host.clear();
      }
  }
  std::memset(ptr(g, ref), 0, 80);
  w32(g, ref, kRefMagic);
  w32(g, ref + 4, item.dir);
  w32(g, ref + 8, intern(item.host));
  return 0;
}

int16_t ref_item(Globals* g, uint32_t ref, Item& item) {
  if (!ref || !valid(g, ref, 80) || r32(g, ref) != kRefMagic) return kErrFSBadFSRef;
  const uint32_t id = r32(g, ref + 8);
  if (id >= ref_names().size()) return kErrFSBadFSRef;
  item.dir = r32(g, ref + 4);
  item.host = ref_names()[id];
  item.mac.clear();
  if (!item.host.empty() && !classix_catalog_name(item.host, item.mac)) item.mac.clear();
  return 0;
}

// An existing item from an FSRef.
int16_t ref_existing(Globals* g, uint32_t ref, Item& item) {
  if (const int16_t error = ref_item(g, ref, item)) return error;
  struct stat status{};
  return stat_item(g, item, status);
}

// UTF-16BE (HFSUniStr255 characters) and UTF-8 host names.
int16_t unicode_host(Globals* g, uint32_t length, uint32_t characters, std::string& host) {
  if (!length || length > 255) return length ? -1410 : -1411;  // errFSNameTooLong / MissingName
  if (!valid(g, characters, length * 2)) return kParamErr;
  host.clear();
  for (uint32_t i = 0; i < length; ++i) {
    uint32_t c = r16(g, characters + i * 2);
    if (c >= 0xd800 && c < 0xdc00 && i + 1 < length) {
      const uint32_t low = r16(g, characters + (i + 1) * 2);
      if (low >= 0xdc00 && low < 0xe000) {
        c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
        ++i;
      }
    }
    if (c == 0 || c == ':' || c == '/') return kBdNamErr;
    if (c < 0x80) {
      host += static_cast<char>(c);
    } else if (c < 0x800) {
      host += static_cast<char>(0xc0 | (c >> 6));
      host += static_cast<char>(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
      host += static_cast<char>(0xe0 | (c >> 12));
      host += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      host += static_cast<char>(0x80 | (c & 0x3f));
    } else {
      host += static_cast<char>(0xf0 | (c >> 18));
      host += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
      host += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      host += static_cast<char>(0x80 | (c & 0x3f));
    }
  }
  return host == "." || host == ".." ? kBdNamErr : 0;
}
void write_unicode(Globals* g, uint32_t out, const std::string& text) {
  if (!out || !valid(g, out, kUniStrSize)) return;
  std::vector<uint16_t> units;
  for (size_t i = 0; i < text.size();) {
    const uint8_t b = static_cast<uint8_t>(text[i]);
    uint32_t c = b;
    size_t extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
    if (extra) c = b & (0x3f >> extra);
    ++i;
    for (; extra && i < text.size(); --extra, ++i) c = (c << 6) | (text[i] & 0x3f);
    if (c >= 0x10000) {
      c -= 0x10000;
      units.push_back(static_cast<uint16_t>(0xd800 + (c >> 10)));
      units.push_back(static_cast<uint16_t>(0xdc00 + (c & 0x3ff)));
    } else {
      units.push_back(static_cast<uint16_t>(c));
    }
  }
  if (units.size() > 255) units.resize(255);
  w16(g, out, static_cast<uint16_t>(units.size()));
  for (size_t i = 0; i < units.size(); ++i) w16(g, out + 2 + static_cast<uint32_t>(i) * 2, units[i]);
}

// An item's host name, the folder's own name for a folder.
std::string display_name(Globals* g, const Item& item) {
  if (!item.host.empty()) return item.host;
  const std::string name = classix_directory_host_name(g, item.dir);
  return name.empty() ? std::string(kVolumeName) : name;
}

// FSSpec for an item (parent + name); the volume root is (1, volume name).
void write_item_spec(Globals* g, uint32_t spec, Item item) {
  if (!spec || !valid(g, spec, 70)) return;
  if (named(g, item)) {
    item.dir = 1;
    item.host = kVolumeName;
    item.mac = kVolumeName;
  }
  write_spec(g, spec, item);
}

int16_t make_child(Globals* g, uint32_t parent, uint32_t length, uint32_t name, Item& item) {
  Item folder;
  if (const int16_t error = ref_existing(g, parent, folder)) return error;
  uint32_t dir = 0;
  if (folder_of(g, folder, dir)) return kErrFSNotAFolder;
  item.dir = dir;
  if (const int16_t error = unicode_host(g, length, name, item.host)) return error;
  if (!classix_catalog_name(item.host, item.mac)) item.mac.clear();
  return 0;
}

void write_utc(Globals* g, uint32_t at, uint32_t local) {
  w16(g, at, 0);
  w32(g, at + 2, local ? static_cast<uint32_t>(int64_t{local} - utc_offset()) : 0);
  w16(g, at + 6, 0);
}
time_t read_utc(Globals* g, uint32_t at) {
  const uint64_t seconds = uint64_t{r16(g, at)} << 32 | r32(g, at + 2);
  return seconds ? static_cast<time_t>(int64_t(seconds) - kMacEpoch) : 0;
}
void w64(Globals* g, uint32_t at, uint64_t value) {
  w32(g, at, static_cast<uint32_t>(value >> 32));
  w32(g, at + 4, static_cast<uint32_t>(value));
}
uint64_t r64(Globals* g, uint32_t at) { return uint64_t{r32(g, at)} << 32 | r32(g, at + 4); }
int64_t pair64(uint32_t high, uint32_t low) {
  return static_cast<int64_t>(uint64_t{high} << 32 | low);
}

void write_cat(Globals* g, uint32_t p, const CatInfo& info) {
  if (!p || !valid(g, p, kCatInfoSize)) return;
  std::memset(ptr(g, p), 0, kCatInfoSize);
  w16(g, p, info.attributes);
  w16(g, p + 2, 0xff9c);
  w32(g, p + 4, info.parent);
  w32(g, p + 8, info.id);
  write_utc(g, p + 16, info.created);
  write_utc(g, p + 24, info.modified);
  write_utc(g, p + 32, info.modified);
  write_utc(g, p + 40, info.modified);
  write_utc(g, p + 48, info.backup);
  w16(g, p + 66, info.folder ? 040755 : 0100644);
  std::memcpy(ptr(g, p + 72), info.finder, 16);
  std::memcpy(ptr(g, p + 88), info.extended, 16);
  if (info.folder) {
    w32(g, p + 136, info.valence);
  } else {
    w64(g, p + 104, info.data_length);
    w64(g, p + 112, info.data_physical);
    w64(g, p + 120, info.resource_length);
    w64(g, p + 128, info.resource_physical);
  }
}

// Writes the parts of an FSCatalogInfo that can change.
int16_t set_catalog(Globals* g, State* st, const Item& item, uint32_t which, uint32_t p) {
  if (!which) return 0;
  if (!p || !valid(g, p, kCatInfoSize)) return kParamErr;
  CatInfo info;
  if (const int16_t error = cat_info(g, st, item, info)) return error;
  if ((which & 0x800) && !info.folder)
    if (const int16_t error = set_finder_info(g, st, item, p + 72)) return error;
  const time_t created = which & 0x20 ? read_utc(g, p + 16) : 0;
  const time_t modified = which & 0x40 ? read_utc(g, p + 24) : 0;
  const int16_t error = set_dates(g, item, created, modified);
  if (error && error != -54) return error;
  if ((which & 0x2) && !info.folder && ((r16(g, p) ^ info.attributes) & 1))
    return lock_item(g, item, r16(g, p) & 1);
  return 0;
}

int16_t get_catalog(Globals* g, State* st, const Item& item, uint32_t which, uint32_t catalog,
                    uint32_t out_name, uint32_t spec, uint32_t parent) {
  CatInfo info;
  if (which || catalog)
    if (const int16_t error = cat_info(g, st, item, info)) return error;
  if (which && catalog) write_cat(g, catalog, info);
  write_unicode(g, out_name, display_name(g, item));
  write_item_spec(g, spec, item);
  if (parent && valid(g, parent, 80)) {
    Item above = item;
    if (named(g, above)) {
      std::memset(ptr(g, parent), 0, 80);
    } else {
      above.host.clear();
      above.mac.clear();
      write_ref(g, parent, above);
    }
  }
  return 0;
}

int16_t make_ref_from_spec(Globals* g, uint32_t spec, uint32_t ref) {
  Item item;
  if (const int16_t error = item_from_spec(g, spec, item)) return error;
  struct stat status{};
  if (const int16_t error = stat_item(g, item, status)) return error;
  return write_ref(g, ref, item);
}

int16_t create_unicode(Globals* g, State* st, uint32_t parent, uint32_t length, uint32_t name,
                       uint32_t which, uint32_t catalog, uint32_t new_ref, uint32_t new_spec,
                       bool folder, uint32_t* created_dir) {
  Item item;
  if (const int16_t error = make_child(g, parent, length, name, item)) return error;
  if (item.mac.empty()) return kBdNamErr;
  struct stat status{};
  if (stat_item(g, item, status) == 0) return kDupFNErr;
  int16_t error;
  if (folder) {
    uint32_t created = 0;
    error = create_folder(g, 0, item, created);
    if (!error && created_dir) *created_dir = created;
  } else {
    const bool typed = (which & 0x800) && catalog && valid(g, catalog, kCatInfoSize);
    error = create_item(g, 0, item, typed ? r32(g, catalog + 76) : 0,
                        typed ? r32(g, catalog + 72) : 0);
  }
  if (error) return error;
  if (catalog) set_catalog(g, st, item, which, catalog);
  write_ref(g, new_ref, item);
  write_item_spec(g, new_spec, item);
  return 0;
}

int16_t delete_ref(Globals* g, uint32_t ref) {
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  return delete_item(g, item);
}

int16_t move_ref(Globals* g, uint32_t ref, uint32_t destination, uint32_t new_ref) {
  Item item, target;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  if (const int16_t error = ref_existing(g, destination, target)) return error;
  uint32_t folder = 0;
  if (folder_of(g, target, folder)) return kErrFSNotAFolder;
  if (const int16_t error = named(g, item)) return error;
  if (const int16_t error = move_item(g, item, folder)) return error;
  item.dir = folder;
  return write_ref(g, new_ref, item);
}

int16_t exchange_refs(Globals* g, uint32_t ref, uint32_t other) {
  Item a, b;
  if (const int16_t error = ref_existing(g, ref, a)) return error;
  if (const int16_t error = ref_existing(g, other, b)) return error;
  return exchange_items(g, a, b);
}

int16_t rename_ref(Globals* g, uint32_t ref, uint32_t length, uint32_t name, uint32_t new_ref) {
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  std::string host;
  if (const int16_t error = unicode_host(g, length, name, host)) return error;
  std::string mac;
  if (!classix_catalog_name(host, mac) || mac.size() > 31) return kBdNamErr;
  if (const int16_t error = named(g, item)) return error;
  if (const int16_t error = rename_item(g, item, host)) return error;
  item.host = host;
  item.mac = mac;
  return write_ref(g, new_ref, item);
}

int16_t compare_refs(Globals* g, uint32_t a, uint32_t b) {
  Item x, y;
  if (const int16_t error = ref_item(g, a, x)) return error;
  if (const int16_t error = ref_item(g, b, y)) return error;
  if (x.dir == y.dir && x.host == y.host) return 0;
  struct stat first{}, second{};
  if (stat_item(g, x, first) || stat_item(g, y, second)) return kErrFSRefsDifferent;
  return first.st_dev == second.st_dev && first.st_ino == second.st_ino ? 0 : kErrFSRefsDifferent;
}

// Forks: the data fork has an empty name; the resource fork is "RESOURCE_FORK".
int fork_kind(Globals* g, uint32_t length, uint32_t name) {
  if (!length) return 0;
  static const char kResource[] = "RESOURCE_FORK";
  if (length != sizeof(kResource) - 1 || !valid(g, name, length * 2)) return -1;
  for (uint32_t i = 0; i < length; ++i)
    if (r16(g, name + i * 2) != static_cast<uint8_t>(kResource[i])) return -1;
  return 1;
}
void write_fork_name(Globals* g, uint32_t out, bool resource) {
  write_unicode(g, out, resource ? "RESOURCE_FORK" : "");
}

int16_t open_fork(Globals* g, uint32_t ref, uint32_t length, uint32_t name, uint8_t permission,
                  uint32_t output) {
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  if (item.host.empty()) return kNotAFileErr;
  const int kind = fork_kind(g, length, name);
  if (kind < 0) return kErrFSForkNotFound;
  Scratch result(g, 2);
  const int16_t error = open_item(g, item, permission, result.address(), kind == 1);
  if (!error && output && valid(g, output, 2)) w16(g, output, r16(g, result.address()));
  return error;
}

// The absolute position a (mode, offset) pair names, as FSReadFork etc. take them.
int16_t fork_position(Globals* g, State* st, int16_t reference, uint16_t mode, int64_t offset,
                      int64_t& position) {
  uint32_t mark = 0, eof = 0;
  if (const int16_t error = get_fpos(g, st, reference, mark)) return error;
  if (const int16_t error = get_eof(g, st, reference, eof)) return error;
  switch (mode & 3) {
    case 0: position = mark; break;
    case 1: position = offset; break;
    case 2: position = int64_t{eof} + offset; break;
    default: position = int64_t{mark} + offset; break;
  }
  if (position < 0) return kPosErr;
  return position > 0x7fffffff ? kParamErr : 0;
}

int16_t seek_fork(Globals* g, State* st, int16_t reference, uint16_t mode, int64_t offset,
                  bool extend) {
  int64_t position = 0;
  if (const int16_t error = fork_position(g, st, reference, mode, offset, position)) return error;
  uint32_t eof = 0;
  get_eof(g, st, reference, eof);
  if (position > eof) {
    if (!extend) {
      call(InterfaceLib_SetFPos, g, st, {arg(reference), 2, 0});
      return -39;
    }
    if (const int16_t error = s(call(InterfaceLib_SetEOF, g, st,
                                     {arg(reference), static_cast<uint32_t>(position)})))
      return error;
  }
  return s(call(InterfaceLib_SetFPos, g, st,
                {arg(reference), 1, static_cast<uint32_t>(position)}));
}

int16_t fork_io(Globals* g, State* st, int16_t reference, uint16_t mode, int64_t offset,
                uint32_t count, uint32_t buffer, uint32_t& actual, bool write) {
  actual = 0;
  if (!open_file(g, reference)) return kRfNumErr;
  if ((mode & 3) != 0 || offset)
    if (const int16_t error = seek_fork(g, st, reference, mode, offset, write)) return error;
  Scratch amount(g, 4);
  w32(g, amount.address(), count);
  const int16_t error = s(call(write ? InterfaceLib_FSWrite : InterfaceLib_FSRead, g, st,
                               {arg(reference), amount.address(), buffer}));
  actual = r32(g, amount.address());
  return error;
}

int16_t set_fork_size(Globals* g, State* st, int16_t reference, uint16_t mode, int64_t offset) {
  int64_t position = 0;
  if (const int16_t error = fork_position(g, st, reference, mode, offset, position)) return error;
  return s(call(InterfaceLib_SetEOF, g, st, {arg(reference), static_cast<uint32_t>(position)}));
}

int16_t delete_fork(Globals* g, uint32_t ref, uint32_t length, uint32_t name) {
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  if (item.host.empty()) return kNotAFileErr;
  const int kind = fork_kind(g, length, name);
  if (kind < 0) return kErrFSForkNotFound;
  if (const int16_t error = classix_writable_filename_error(g, item.dir, item.host, kRoot))
    return error;
  const int parent = classix_open_writable_directory(g, item.dir, kRoot);
  if (parent < 0) return classix_errno_error(errno);
  const int fd = classix_open_item(g, item.dir, parent, item.host, O_RDWR, kRoot, true);
  const int open_error = errno;
  ::close(parent);
  if (fd < 0) return classix_errno_error(open_error);
  int16_t error = 0;
  if (kind == 0) {
    if (::ftruncate(fd, 0) < 0) error = classix_errno_error(errno);
  } else if (::fremovexattr(fd, XATTR_RESOURCEFORK_NAME, 0) < 0) {
    error = errno == ENOATTR ? kErrFSForkNotFound : classix_errno_error(errno);
  }
  ::close(fd);
  return error;
}

int16_t create_fork(Globals* g, uint32_t ref, uint32_t length, uint32_t name) {
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  if (item.host.empty()) return kNotAFileErr;
  const int kind = fork_kind(g, length, name);
  if (kind < 0) return kErrFSBadForkName;
  return kind == 0 ? kErrFSForkExists : 0;
}

// CatPositionRec: initialize (0 starts over), then the next fork's index.
int16_t iterate_forks(Globals* g, State* st, uint32_t ref, uint32_t iterator, uint32_t name,
                      uint32_t size, uint32_t physical) {
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  if (!valid(g, iterator, 16)) return kParamErr;
  if (item.host.empty()) return kErrFSNoMoreItems;
  CatInfo info;
  if (const int16_t error = cat_info(g, st, item, info)) return error;
  uint32_t index = r32(g, iterator) ? r32(g, iterator + 4) : 0;
  if (index == 1 && !info.resource_length) index = 2;
  if (index > 1) return kErrFSNoMoreItems;
  write_fork_name(g, name, index == 1);
  if (size && valid(g, size, 8)) w64(g, size, index ? info.resource_length : info.data_length);
  if (physical && valid(g, physical, 8))
    w64(g, physical, index ? info.resource_physical : info.data_physical);
  w32(g, iterator, 1);
  w32(g, iterator + 4, index + 1);
  return 0;
}

int16_t fork_cb_info(Globals* g, State* st, int16_t desired, uint32_t iterator, uint32_t actual,
                     uint32_t info, uint32_t ref, uint32_t name) {
  const ClassixOpenFile* file = nullptr;
  if (desired) {
    file = open_file(g, desired);
    if (!file) return kRfNumErr;
  } else {
    if (!valid(g, iterator, 2)) return kParamErr;
    const uint16_t next = r16(g, iterator);
    if (next >= g->classixOpenFiles.size()) return kErrFSNoMoreItems;
    file = &g->classixOpenFiles[next];
    w16(g, iterator, static_cast<uint16_t>(next + 1));
  }
  const int16_t reference = file->reference;
  const bool resource = file->resource_fork || file->resource_stream;
  const ClassixOpenFile copy = *file;
  out16(g, actual, static_cast<uint16_t>(reference));
  if (info && valid(g, info, 48)) {
    uint32_t mark = 0, eof = 0;
    get_fpos(g, st, reference, mark);
    get_eof(g, st, reference, eof);
    std::memset(ptr(g, info), 0, 48);
    w8(g, info + 1, copy.writable ? 3 : 1);
    w16(g, info + 2, 0xff9c);
    w32(g, info + 8, copy.file_id);
    w32(g, info + 12, resource ? 0xff : 0);
    w64(g, info + 16, mark);
    w64(g, info + 24, eof);
    w64(g, info + 32, eof);
  }
  if (ref) {
    Item item;
    item.dir = copy.directory;
    item.mac = copy.name;
    item.host = classix_mac_filename(copy.name);
    write_ref(g, ref, item);
  }
  write_fork_name(g, name, resource);
  return 0;
}

// Catalog iterators: flat iteration of one folder.
struct Iterator {
  uint32_t dir;
  int16_t next;
};
std::map<uint32_t, Iterator>& iterators() {
  static std::map<uint32_t, Iterator> table;
  return table;
}
int16_t open_iterator(Globals* g, uint32_t container, uint32_t flags, uint32_t output) {
  if (!valid(g, output, 4)) return kParamErr;
  if (flags & 1) return kErrFSIteratorNotSupported;
  if (flags & ~3u) return kErrFSBadIteratorFlags;
  Item item;
  if (const int16_t error = ref_existing(g, container, item)) return error;
  uint32_t dir = 0;
  if (folder_of(g, item, dir)) return kErrFSNotAFolder;
  static uint32_t next_id = 0x4378;  // never 0
  const uint32_t id = ++next_id;
  iterators()[id] = Iterator{dir, 1};
  w32(g, output, id);
  return 0;
}
int16_t close_iterator(uint32_t id) {
  return iterators().erase(id) ? 0 : kErrFSIteratorNotFound;
}
int16_t catalog_bulk(Globals* g, State* st, uint32_t id, uint32_t maximum, uint32_t actual,
                     uint32_t changed, uint32_t which, uint32_t infos, uint32_t refs,
                     uint32_t specs, uint32_t names) {
  out32(g, actual, 0);
  if (changed && valid(g, changed, 1)) w8(g, changed, 0);
  const auto found = iterators().find(id);
  if (found == iterators().end()) return kErrFSIteratorNotFound;
  if (!maximum) return -1418;  // errFSBadItemCount
  Iterator& iterator = found->second;
  uint32_t count = 0;
  int16_t result = 0;
  while (count < maximum) {
    Item folder;
    folder.dir = iterator.dir;
    CatInfo info;
    const int16_t error = cat_info(g, st, folder, info, iterator.next);
    if (error) {
      result = error == kFnfErr ? kErrFSNoMoreItems : error;
      break;
    }
    ++iterator.next;
    Item item;
    item.dir = iterator.dir;
    item.mac = info.mac;
    item.host = classix_mac_filename(info.mac);
    if (infos && which) write_cat(g, infos + count * kCatInfoSize, info);
    if (refs) write_ref(g, refs + count * 80, item);
    if (specs) write_spec(g, specs + count * 70, item);
    if (names) write_unicode(g, names + count * kUniStrSize, item.host);
    ++count;
  }
  out32(g, actual, count);
  return result;
}

// FSVolumeInfo (126 bytes) for the single volume.
int16_t volume_info(Globals* g, int16_t volume, uint32_t index, uint32_t actual, uint32_t info,
                    uint32_t name, uint32_t root) {
  if (index > 1) return kNsvErr;
  uint32_t dir = 0;
  if (!index && volume != -100 && !classix_resolve_file_volume(g, volume, dir)) return kNsvErr;
  out16(g, actual, 0xff9c);
  const VolumeStats stats = volume_stats();
  const Blocks blocks = classic_blocks(stats);
  if (info && valid(g, info, 126)) {
    std::memset(ptr(g, info), 0, 126);
    const uint32_t now = mac_time(::time(nullptr));
    write_utc(g, info, stats.created);
    write_utc(g, info + 8, now);
    w64(g, info + 40, stats.total);
    w64(g, info + 48, stats.free);
    const uint32_t block = 4096;
    w32(g, info + 56, block);
    w32(g, info + 60, static_cast<uint32_t>(std::min<uint64_t>(stats.total / block, 0xffffffffu)));
    w32(g, info + 64, static_cast<uint32_t>(std::min<uint64_t>(stats.free / block, 0xffffffffu)));
    w32(g, info + 72, blocks.size * 4);
    w32(g, info + 76, blocks.size * 4);
    w32(g, info + 80, 0x10000);
    w16(g, info + 120, 0x482b);  // 'H+'
    w16(g, info + 122, 1);
    w16(g, info + 124, static_cast<uint16_t>(-33));
  }
  write_unicode(g, name, kVolumeName);
  if (root) {
    Item item;
    item.dir = 2;
    write_ref(g, root, item);
  }
  return 0;
}
}  // namespace

CLASSIX_TOOLBOX(FSpMakeFSRef) { answer(state, make_ref_from_spec(globals, state->r3, state->r4)); }
CLASSIX_TOOLBOX(FSMakeFSRefUnicode) {
  Item item;
  int16_t error = make_child(globals, state->r3, state->r4, state->r5, item);
  struct stat status{};
  if (!error) error = stat_item(globals, item, status);
  answer(state, error ? error : write_ref(globals, state->r7, item));
}
CLASSIX_TOOLBOX(FSCompareFSRefs) { answer(state, compare_refs(globals, state->r3, state->r4)); }
CLASSIX_TOOLBOX(FSGetCatalogInfo) {
  Item item;
  const int16_t error = ref_existing(globals, state->r3, item);
  answer(state, error ? error : get_catalog(globals, state, item, state->r4, state->r5,
                                            state->r6, state->r7, state->r8));
}
CLASSIX_TOOLBOX(FSSetCatalogInfo) {
  Item item;
  const int16_t error = ref_existing(globals, state->r3, item);
  answer(state, error ? error : set_catalog(globals, state, item, state->r4, state->r5));
}
CLASSIX_TOOLBOX(FSCreateFileUnicode) {
  answer(state, create_unicode(globals, state, state->r3, state->r4, state->r5, state->r6,
                               state->r7, state->r8, state->r9, false, nullptr));
}
CLASSIX_TOOLBOX(FSCreateDirectoryUnicode) {
  uint32_t created = 0;
  const int16_t error = create_unicode(globals, state, state->r3, state->r4, state->r5, state->r6,
                                       state->r7, state->r8, state->r9, true, &created);
  if (!error) out32(globals, state->r10, created);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSDeleteObject) { answer(state, delete_ref(globals, state->r3)); }
CLASSIX_TOOLBOX(FSMoveObject) { answer(state, move_ref(globals, state->r3, state->r4, state->r5)); }
CLASSIX_TOOLBOX(FSExchangeObjects) { answer(state, exchange_refs(globals, state->r3, state->r4)); }
CLASSIX_TOOLBOX(FSRenameUnicode) {
  answer(state, rename_ref(globals, state->r3, state->r4, state->r5, state->r7));
}
CLASSIX_TOOLBOX(FSGetDataForkName) {
  write_fork_name(globals, state->r3, false);
  answer(state, 0);
}
CLASSIX_TOOLBOX(FSGetResourceForkName) {
  write_fork_name(globals, state->r3, true);
  answer(state, 0);
}
CLASSIX_TOOLBOX(FSOpenFork) {
  answer(state, open_fork(globals, state->r3, state->r4, state->r5,
                          static_cast<uint8_t>(state->r6), state->r7));
}
CLASSIX_TOOLBOX(FSReadFork) {
  uint32_t actual = 0;
  const int16_t error = fork_io(globals, state, s(state->r3), static_cast<uint16_t>(state->r4),
                                pair64(state->r5, state->r6), state->r7, state->r8, actual, false);
  out32(globals, state->r9, actual);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSWriteFork) {
  uint32_t actual = 0;
  const int16_t error = fork_io(globals, state, s(state->r3), static_cast<uint16_t>(state->r4),
                                pair64(state->r5, state->r6), state->r7, state->r8, actual, true);
  out32(globals, state->r9, actual);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSGetForkPosition) {
  uint32_t mark = 0;
  const int16_t error = get_fpos(globals, state, s(state->r3), mark);
  if (!error && valid(globals, state->r4, 8)) w64(globals, state->r4, mark);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSSetForkPosition) {
  answer(state, seek_fork(globals, state, s(state->r3), static_cast<uint16_t>(state->r4),
                          pair64(state->r5, state->r6), false));
}
CLASSIX_TOOLBOX(FSGetForkSize) {
  uint32_t eof = 0;
  const int16_t error = get_eof(globals, state, s(state->r3), eof);
  if (!error && valid(globals, state->r4, 8)) w64(globals, state->r4, eof);
  answer(state, error);
}
CLASSIX_TOOLBOX(FSSetForkSize) {
  answer(state, set_fork_size(globals, state, s(state->r3), static_cast<uint16_t>(state->r4),
                              pair64(state->r5, state->r6)));
}
CLASSIX_TOOLBOX(FSAllocateFork) {
  const bool open = open_file(globals, s(state->r3));
  if (open && state->r10 && valid(globals, state->r10, 8))
    w64(globals, state->r10, static_cast<uint64_t>(pair64(state->r8, state->r9)));
  answer(state, open ? 0 : kRfNumErr);
}
CLASSIX_TOOLBOX(FSFlushFork) { answer(state, open_file(globals, s(state->r3)) ? 0 : kRfNumErr); }
CLASSIX_TOOLBOX(FSCloseFork) { state->r3 = call(InterfaceLib_FSClose, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(FSCreateFork) { answer(state, create_fork(globals, state->r3, state->r4, state->r5)); }
CLASSIX_TOOLBOX(FSDeleteFork) { answer(state, delete_fork(globals, state->r3, state->r4, state->r5)); }
CLASSIX_TOOLBOX(FSIterateForks) {
  answer(state, iterate_forks(globals, state, state->r3, state->r4, state->r5, state->r6,
                              state->r7));
}
CLASSIX_TOOLBOX(FSGetForkCBInfo) {
  answer(state, fork_cb_info(globals, state, s(state->r3), state->r5, state->r6, state->r7,
                             state->r8, state->r9));
}
CLASSIX_TOOLBOX(FSOpenIterator) {
  answer(state, open_iterator(globals, state->r3, state->r4, state->r5));
}
CLASSIX_TOOLBOX(FSCloseIterator) { answer(state, close_iterator(state->r3)); }
CLASSIX_TOOLBOX(FSGetCatalogInfoBulk) {
  const uint32_t names = valid(globals, state->r1 + 56, 4) ? r32(globals, state->r1 + 56) : 0;
  answer(state, catalog_bulk(globals, state, state->r3, state->r4, state->r5, state->r6,
                             state->r7, state->r8, state->r9, state->r10, names));
}
CLASSIX_TOOLBOX(FSGetVolumeInfo) {
  answer(state, volume_info(globals, s(state->r3), state->r4, state->r5, state->r7, state->r8,
                            state->r9));
}
CLASSIX_TOOLBOX(FSSetVolumeInfo) { answer(state, 0); }
CLASSIX_TOOLBOX(FSCatalogSearch) { answer(state, kErrFSIteratorNotSupported); }

// Parameter-block forms. FSRefParam: ref 28, whichInfo 32, catInfo 36,
// nameLength 40, name 44, dirID 48, spec 52, parentRef 56, newRef 60, outName 68.
namespace {
int16_t pb_make_fsref(Globals* g, State* st, uint32_t pb) {
  Item item;
  if (const int16_t error = item_from_name(g, st, s16(g, pb + 22), r32(g, pb + 48),
                                           r32(g, pb + 18), item)) return error;
  struct stat status{};
  if (const int16_t error = stat_item(g, item, status)) return error;
  return write_ref(g, r32(g, pb + 60), item);
}
int16_t pb_make_fsref_unicode(Globals* g, State*, uint32_t pb) {
  Item item;
  if (const int16_t error = make_child(g, r32(g, pb + 28), r32(g, pb + 40), r32(g, pb + 44), item))
    return error;
  struct stat status{};
  if (const int16_t error = stat_item(g, item, status)) return error;
  return write_ref(g, r32(g, pb + 60), item);
}
int16_t pb_compare_fsrefs(Globals* g, State*, uint32_t pb) {
  return compare_refs(g, r32(g, pb + 28), r32(g, pb + 56));
}
int16_t pb_create_file_unicode(Globals* g, State* st, uint32_t pb) {
  return create_unicode(g, st, r32(g, pb + 28), r32(g, pb + 40), r32(g, pb + 44), r32(g, pb + 32),
                        r32(g, pb + 36), r32(g, pb + 60), r32(g, pb + 52), false, nullptr);
}
int16_t pb_create_directory_unicode(Globals* g, State* st, uint32_t pb) {
  uint32_t created = 0;
  const int16_t error = create_unicode(g, st, r32(g, pb + 28), r32(g, pb + 40), r32(g, pb + 44),
                                       r32(g, pb + 32), r32(g, pb + 36), r32(g, pb + 60),
                                       r32(g, pb + 52), true, &created);
  if (!error) w32(g, pb + 48, created);
  return error;
}
int16_t pb_delete_object(Globals* g, State*, uint32_t pb) { return delete_ref(g, r32(g, pb + 28)); }
int16_t pb_move_object(Globals* g, State*, uint32_t pb) {
  return move_ref(g, r32(g, pb + 28), r32(g, pb + 56), r32(g, pb + 60));
}
int16_t pb_exchange_objects(Globals* g, State*, uint32_t pb) {
  return exchange_refs(g, r32(g, pb + 28), r32(g, pb + 56));
}
int16_t pb_rename_unicode(Globals* g, State*, uint32_t pb) {
  return rename_ref(g, r32(g, pb + 28), r32(g, pb + 40), r32(g, pb + 44), r32(g, pb + 60));
}
int16_t pb_get_catalog_info(Globals* g, State* st, uint32_t pb) {
  Item item;
  if (const int16_t error = ref_existing(g, r32(g, pb + 28), item)) return error;
  return get_catalog(g, st, item, r32(g, pb + 32), r32(g, pb + 36), r32(g, pb + 68),
                     r32(g, pb + 52), r32(g, pb + 56));
}
int16_t pb_set_catalog_info(Globals* g, State* st, uint32_t pb) {
  Item item;
  if (const int16_t error = ref_existing(g, r32(g, pb + 28), item)) return error;
  return set_catalog(g, st, item, r32(g, pb + 32), r32(g, pb + 36));
}

// FSForkIOParam: forkRefNum 24, permissions 27, ref 28, buffer 32, reqCount 36,
// actCount 40, positionMode 44, positionOffset 46, allocationFlags 54,
// allocationAmount 56, forkNameLength 64, forkName 68, forkIterator 72, outForkName 88.
int16_t pb_open_fork(Globals* g, State*, uint32_t pb) {
  return open_fork(g, r32(g, pb + 28), r32(g, pb + 64), r32(g, pb + 68), r8(g, pb + 27), pb + 24);
}
int16_t pb_fork_io(Globals* g, State* st, uint32_t pb, bool write) {
  const int16_t reference = s16(g, pb + 24);
  uint32_t actual = 0;
  const int16_t error = fork_io(g, st, reference, r16(g, pb + 44),
                                static_cast<int64_t>(r64(g, pb + 46)), r32(g, pb + 36),
                                r32(g, pb + 32), actual, write);
  w32(g, pb + 40, actual);
  uint32_t mark = 0;
  if (!get_fpos(g, st, reference, mark)) w64(g, pb + 46, mark);
  return error;
}
int16_t pb_read_fork(Globals* g, State* st, uint32_t pb) { return pb_fork_io(g, st, pb, false); }
int16_t pb_write_fork(Globals* g, State* st, uint32_t pb) { return pb_fork_io(g, st, pb, true); }
int16_t pb_get_fork_position(Globals* g, State* st, uint32_t pb) {
  uint32_t mark = 0;
  const int16_t error = get_fpos(g, st, s16(g, pb + 24), mark);
  if (!error) w64(g, pb + 46, mark);
  return error;
}
int16_t pb_set_fork_position(Globals* g, State* st, uint32_t pb) {
  return seek_fork(g, st, s16(g, pb + 24), r16(g, pb + 44), static_cast<int64_t>(r64(g, pb + 46)),
                   false);
}
int16_t pb_get_fork_size(Globals* g, State* st, uint32_t pb) {
  uint32_t eof = 0;
  const int16_t error = get_eof(g, st, s16(g, pb + 24), eof);
  if (!error) w64(g, pb + 46, eof);
  return error;
}
int16_t pb_set_fork_size(Globals* g, State* st, uint32_t pb) {
  return set_fork_size(g, st, s16(g, pb + 24), r16(g, pb + 44),
                       static_cast<int64_t>(r64(g, pb + 46)));
}
int16_t pb_allocate_fork(Globals* g, State*, uint32_t pb) {
  return open_file(g, s16(g, pb + 24)) ? 0 : kRfNumErr;
}
int16_t pb_flush_fork(Globals* g, State*, uint32_t pb) {
  return open_file(g, s16(g, pb + 24)) ? 0 : kRfNumErr;
}
int16_t pb_close_fork(Globals* g, State* st, uint32_t pb) {
  return s(call(InterfaceLib_FSClose, g, st, {arg(s16(g, pb + 24))}));
}
int16_t pb_create_fork(Globals* g, State*, uint32_t pb) {
  return create_fork(g, r32(g, pb + 28), r32(g, pb + 64), r32(g, pb + 68));
}
int16_t pb_delete_fork(Globals* g, State*, uint32_t pb) {
  return delete_fork(g, r32(g, pb + 28), r32(g, pb + 64), r32(g, pb + 68));
}
int16_t pb_iterate_forks(Globals* g, State* st, uint32_t pb) {
  return iterate_forks(g, st, r32(g, pb + 28), pb + 72, r32(g, pb + 88), pb + 46, pb + 56);
}

// FSCatalogBulkParam and FSForkCBInfoParam.
int16_t pb_open_iterator(Globals* g, State*, uint32_t pb) {
  return open_iterator(g, r32(g, pb + 28), r32(g, pb + 20), pb + 24);
}
int16_t pb_close_iterator(Globals* g, State*, uint32_t pb) { return close_iterator(r32(g, pb + 24)); }
int16_t pb_get_catalog_info_bulk(Globals* g, State* st, uint32_t pb) {
  return catalog_bulk(g, st, r32(g, pb + 24), r32(g, pb + 32), pb + 36, pb + 18, r32(g, pb + 40),
                      r32(g, pb + 44), r32(g, pb + 48), r32(g, pb + 52), r32(g, pb + 56));
}
int16_t pb_get_fork_cb_info(Globals* g, State* st, uint32_t pb) {
  return fork_cb_info(g, st, s16(g, pb + 18), pb + 22, pb + 24, r32(g, pb + 30), r32(g, pb + 26),
                      r32(g, pb + 34));
}
// FSVolumeInfoParam: ioVRefNum 22, volumeIndex 24, whichInfo 28, volumeInfo 32,
// volumeName 36, ref 40.
int16_t pb_get_volume_info(Globals* g, State*, uint32_t pb) {
  return volume_info(g, s16(g, pb + 22), r32(g, pb + 24), pb + 22, r32(g, pb + 32),
                     r32(g, pb + 36), r32(g, pb + 40));
}
}  // namespace

CLASSIX_PB(MakeFSRef, pb_make_fsref, 64)
CLASSIX_PB(MakeFSRefUnicode, pb_make_fsref_unicode, 64)
CLASSIX_PB(CompareFSRefs, pb_compare_fsrefs, 60)
CLASSIX_PB(CreateFileUnicode, pb_create_file_unicode, 64)
CLASSIX_PB(CreateDirectoryUnicode, pb_create_directory_unicode, 64)
CLASSIX_PB(DeleteObject, pb_delete_object, 32)
CLASSIX_PB(MoveObject, pb_move_object, 64)
CLASSIX_PB(ExchangeObjects, pb_exchange_objects, 60)
CLASSIX_PB(RenameUnicode, pb_rename_unicode, 64)
CLASSIX_PB(GetCatalogInfo, pb_get_catalog_info, 72)
CLASSIX_PB(SetCatalogInfo, pb_set_catalog_info, 40)
CLASSIX_PB(OpenFork, pb_open_fork, 72)
CLASSIX_PB(ReadFork, pb_read_fork, 54)
CLASSIX_PB(WriteFork, pb_write_fork, 54)
CLASSIX_PB(GetForkPosition, pb_get_fork_position, 54)
CLASSIX_PB(SetForkPosition, pb_set_fork_position, 54)
CLASSIX_PB(GetForkSize, pb_get_fork_size, 54)
CLASSIX_PB(SetForkSize, pb_set_fork_size, 54)
CLASSIX_PB(AllocateFork, pb_allocate_fork, 64)
CLASSIX_PB(FlushFork, pb_flush_fork, 26)
CLASSIX_PB(CloseFork, pb_close_fork, 26)
CLASSIX_PB(CreateFork, pb_create_fork, 72)
CLASSIX_PB(DeleteFork, pb_delete_fork, 72)
CLASSIX_PB(IterateForks, pb_iterate_forks, 92)
CLASSIX_PB(OpenIterator, pb_open_iterator, 32)
CLASSIX_PB(CloseIterator, pb_close_iterator, 28)
CLASSIX_PB(GetCatalogInfoBulk, pb_get_catalog_info_bulk, 60)
CLASSIX_PB(GetForkCBInfo, pb_get_fork_cb_info, 38)
CLASSIX_PB(GetVolumeInfo, pb_get_volume_info, 44)
CLASSIX_PB(SetVolumeInfo, pb_no_err, 36)
CLASSIX_PB(CatalogSearch, pb_answer<kErrFSIteratorNotSupported>, 24)

// ---- Folder Manager ----------------------------------------------------------

namespace {
int16_t find_folder_ref(Globals* g, State* st, uint32_t volume, uint32_t type, uint32_t create,
                        uint32_t ref) {
  Scratch out(g, 8);
  const int16_t error = s(call(InterfaceLib_FindFolder, g, st,
                               {volume, type, create, out.address(), out.address() + 4}));
  if (error) return error;
  Item item;
  item.dir = r32(g, out.address() + 4);
  return write_ref(g, ref, item);
}
}  // namespace

CLASSIX_TOOLBOX(FSFindFolder) {
  answer(state, find_folder_ref(globals, state, state->r3, state->r4, state->r5, state->r6));
}
CLASSIX_TOOLBOX(FSFindFolderExtended) {
  answer(state, find_folder_ref(globals, state, state->r3, state->r4, state->r5, state->r8));
}
CLASSIX_TOOLBOX(FindFolderExtended) {
  state->r3 = call(InterfaceLib_FindFolder, globals, state,
                   {state->r3, state->r4, state->r5, state->r8, state->r9});
}
// Folders never move under a Classic program, so there is nothing to notify.
CLASSIX_TOOLBOX(FolderManagerRegisterNotificationProc) { answer(state, 0); }
CLASSIX_TOOLBOX(FolderManagerUnregisterNotificationProc) { answer(state, 0); }
CLASSIX_TOOLBOX(FolderManagerRegisterCallNotificationProcs) { answer(state, 0); }

// ---- Alias Manager -------------------------------------------------------------
//
// Alias records come from Leopard's Alias Manager (classix_new_alias): Apple's
// version 2 record, with the volume name at 10, the target's name at 50, and
// tagged extra data from 150 (tag 0 the parent's name, 2 the absolute path).

namespace {
// An FSRef as an FSSpec in scratch memory (or 0 for no ref).
int16_t ref_spec(Globals* g, uint32_t ref, Scratch& spec, uint32_t& address) {
  address = 0;
  if (!ref) return 0;
  Item item;
  if (const int16_t error = ref_existing(g, ref, item)) return error;
  write_item_spec(g, spec.address(), item);
  address = spec.address();
  return 0;
}
int16_t spec_ref(Globals* g, uint32_t spec, uint32_t ref) {
  Item item;
  if (const int16_t error = item_from_spec(g, spec, item)) return error;
  return write_ref(g, ref, item);
}

int16_t is_alias(Globals* g, State* st, const Item& item, uint32_t alias_flag, uint32_t folder_flag) {
  CatInfo info;
  if (const int16_t error = cat_info(g, st, item, info)) return error;
  if (alias_flag && valid(g, alias_flag, 1))
    w8(g, alias_flag, !info.folder && (info.finder[8] & 0x80) ? 1 : 0);
  if (folder_flag && valid(g, folder_flag, 1)) w8(g, folder_flag, info.folder ? 1 : 0);
  return 0;
}

int16_t resolve_alias_file_ref(Globals* g, State* st, uint32_t ref, uint32_t chains,
                               uint32_t is_folder, uint32_t was_aliased) {
  Scratch spec(g, 70);
  uint32_t address = 0;
  if (const int16_t error = ref_spec(g, ref, spec, address)) return error;
  if (!address) return kParamErr;
  const int16_t error = s(call(InterfaceLib_ResolveAliasFile, g, st,
                               {address, chains, is_folder, was_aliased}));
  if (error) return error;
  return spec_ref(g, address, ref);
}

int16_t resolve_alias_ref(Globals* g, State* st, uint32_t from, uint32_t alias, uint32_t target,
                          uint32_t changed) {
  Scratch from_spec(g, 70), target_spec(g, 70);
  uint32_t from_address = 0;
  if (const int16_t error = ref_spec(g, from, from_spec, from_address)) return error;
  Scratch flag(g, 2);
  const int16_t error = s(call(InterfaceLib_ResolveAlias, g, st,
                               {from_address, alias, target_spec.address(),
                                changed ? changed : flag.address()}));
  if (error) return error;
  return spec_ref(g, target_spec.address(), target);
}

// Replaces an alias record's contents with a fresh one for the target.
int16_t update_alias(Globals* g, State* st, uint32_t from, uint32_t target, uint32_t alias,
                     uint32_t changed) {
  if (!alias || !deref(g, alias)) return kParamErr;
  Scratch out(g, 4);
  const int16_t error = s(call(InterfaceLib_NewAlias, g, st, {from, target, out.address()}));
  if (error) return error;
  const uint32_t fresh = r32(g, out.address());
  const uint32_t size = r16(g, deref(g, fresh) + 4);
  const uint32_t old_size = handle_size(g, st, alias);
  const bool differs = old_size != size ||
      std::memcmp(ptr(g, deref(g, alias)), ptr(g, deref(g, fresh)), size) != 0;
  int16_t result = 0;
  if (differs) {
    result = set_handle_size(g, st, alias, size);
    if (!result) std::memmove(ptr(g, deref(g, alias)), ptr(g, deref(g, fresh)), size);
  }
  // classix_new_alias allocates the master pointer and record in one block.
  g->allocator.Deallocate(ptr(g, fresh));
  if (changed && valid(g, changed, 1)) w8(g, changed, differs && !result);
  return result;
}

std::string alias_tag(Globals* g, uint32_t record, uint32_t size, int16_t wanted) {
  for (uint32_t at = 150; at + 4 <= size;) {
    const int16_t tag = s16(g, record + at);
    const uint32_t length = r16(g, record + at + 2);
    if (tag == -1 || at + 4 + length > size) break;
    if (tag == wanted) return std::string(reinterpret_cast<const char*>(ptr(g, record + at + 4)), length);
    at += 4 + length + (length & 1);
  }
  return std::string();
}

int16_t alias_info(Globals* g, State* st, uint32_t alias, int16_t index, uint32_t out) {
  if (!out || !valid(g, out, 64)) return kParamErr;
  const uint32_t record = deref(g, alias);
  if (!record || !valid(g, record, 150)) return kParamErr;
  const uint32_t size = std::min<uint32_t>(r16(g, record + 4), handle_size(g, st, alias));
  std::string text;
  if (index == -1) {
    text = pstring(g, record + 10);
  } else if (index == 0) {
    text = pstring(g, record + 50);
  } else if (index > 0) {
    if (index == 1) {
      const std::string parent = alias_tag(g, record, size, 0);
      if (!parent.empty()) text = parent;
    }
    if (text.empty()) {
      // The absolute path "Volume:folder:...:name": ancestors count back from the name.
      const std::string path = alias_tag(g, record, size, 2);
      std::vector<std::string> parts;
      for (size_t start = 0; start <= path.size();) {
        const size_t end = path.find(':', start);
        parts.push_back(path.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
      }
      while (!parts.empty() && parts.back().empty()) parts.pop_back();
      if (parts.size() > static_cast<size_t>(index) + 1)
        text = parts[parts.size() - 1 - static_cast<size_t>(index)];
    }
  }
  write_pascal(g, out, text.substr(0, 63), 63);
  return 0;
}
}  // namespace

CLASSIX_TOOLBOX(FSNewAlias) {
  Scratch from(globals, 70), target(globals, 70);
  uint32_t from_address = 0, target_address = 0;
  int16_t error = ref_spec(globals, state->r3, from, from_address);
  if (!error) error = ref_spec(globals, state->r4, target, target_address);
  if (!error && !target_address) error = kParamErr;
  if (!error)
    error = s(call(InterfaceLib_NewAlias, globals, state, {from_address, target_address, state->r5}));
  answer(state, error);
}
CLASSIX_TOOLBOX(FSNewAliasMinimal) {
  Scratch target(globals, 70);
  uint32_t address = 0;
  int16_t error = ref_spec(globals, state->r3, target, address);
  if (!error && !address) error = kParamErr;
  if (!error) error = s(call(InterfaceLib_NewAliasMinimal, globals, state, {address, state->r4}));
  answer(state, error);
}
CLASSIX_TOOLBOX(NewAliasMinimalFromFullPath) {
  // "Volume:folder:name" on the only volume becomes a path from its root.
  const uint32_t length = static_cast<uint16_t>(state->r3);
  if (!state->r4 || !valid(globals, state->r4, length ? length : 1) || !length) {
    answer(state, kParamErr);
    return;
  }
  std::string path(reinterpret_cast<const char*>(ptr(globals, state->r4)), length);
  const size_t colon = path.find(':');
  const std::string rest = colon == std::string::npos ? std::string() : path.substr(colon);
  if (rest.size() > 255) {
    answer(state, kBdNamErr);
    return;
  }
  Scratch name(globals, 256), spec(globals, 70);
  write_pascal(globals, name.address(), rest.empty() ? std::string(":") : rest, 255);
  int16_t error = s(call(InterfaceLib_FSMakeFSSpec, globals, state,
                         {arg(-100), 2, name.address(), spec.address()}));
  if (!error)
    error = s(call(InterfaceLib_NewAliasMinimal, globals, state, {spec.address(), state->r7}));
  answer(state, error);
}
CLASSIX_TOOLBOX(FSIsAliasFile) {
  Item item;
  const int16_t error = ref_existing(globals, state->r3, item);
  answer(state, error ? error : is_alias(globals, state, item, state->r4, state->r5));
}
CLASSIX_TOOLBOX(IsAliasFile) {
  Item item;
  const int16_t error = item_from_spec(globals, state->r3, item);
  answer(state, error ? error : is_alias(globals, state, item, state->r4, state->r5));
}
CLASSIX_TOOLBOX(FSResolveAliasFile) {
  answer(state, resolve_alias_file_ref(globals, state, state->r3, state->r4, state->r5, state->r6));
}
CLASSIX_TOOLBOX(FSResolveAliasFileWithMountFlags) {
  answer(state, resolve_alias_file_ref(globals, state, state->r3, state->r4, state->r5, state->r6));
}
CLASSIX_TOOLBOX(ResolveAliasFileWithMountFlags) {
  state->r3 = call(InterfaceLib_ResolveAliasFile, globals, state,
                   {state->r3, state->r4, state->r5, state->r6});
}
CLASSIX_TOOLBOX(FSResolveAlias) {
  answer(state, resolve_alias_ref(globals, state, state->r3, state->r4, state->r5, state->r6));
}
CLASSIX_TOOLBOX(FSResolveAliasWithMountFlags) {
  answer(state, resolve_alias_ref(globals, state, state->r3, state->r4, state->r5, state->r6));
}
CLASSIX_TOOLBOX(ResolveAliasWithMountFlags) {
  state->r3 = call(InterfaceLib_ResolveAlias, globals, state,
                   {state->r3, state->r4, state->r5, state->r6});
}
CLASSIX_TOOLBOX(FollowFinderAlias) {
  state->r3 = call(InterfaceLib_ResolveAlias, globals, state,
                   {state->r3, state->r4, state->r6, state->r7});
}
CLASSIX_TOOLBOX(FSFollowFinderAlias) {
  answer(state, resolve_alias_ref(globals, state, state->r3, state->r4, state->r6, state->r7));
}
CLASSIX_TOOLBOX(UpdateAlias) {
  answer(state, update_alias(globals, state, state->r3, state->r4, state->r5, state->r6));
}
CLASSIX_TOOLBOX(FSUpdateAlias) {
  Scratch from(globals, 70), target(globals, 70);
  uint32_t from_address = 0, target_address = 0;
  int16_t error = ref_spec(globals, state->r3, from, from_address);
  if (!error) error = ref_spec(globals, state->r4, target, target_address);
  if (!error && !target_address) error = kParamErr;
  answer(state, error ? error :
      update_alias(globals, state, from_address, target_address, state->r5, state->r6));
}
CLASSIX_TOOLBOX(MatchAlias) {
  // One volume and stable IDs: the alias resolves to exactly one candidate.
  const uint32_t count = state->r6, list = state->r7;
  if (!valid(globals, count, 2) || s16(globals, count) < 1 || !valid(globals, list, 70)) {
    answer(state, kParamErr);
    return;
  }
  Scratch flag(globals, 2);
  const uint32_t needs_update = state->r8 ? state->r8 : flag.address();
  const int16_t error = s(call(InterfaceLib_ResolveAlias, globals, state,
                               {state->r3, state->r5, list, needs_update}));
  w16(globals, count, error ? 0 : 1);
  answer(state, error);
}
CLASSIX_TOOLBOX(GetAliasInfo) {
  answer(state, alias_info(globals, state, state->r3, s(state->r4), state->r5));
}

// ---- Standard File ---------------------------------------------------------------
//
// Dialog hooks and filters can't run inside the Leopard panels, so the custom
// variants show the standard ones; the reply records are the same.

CLASSIX_TOOLBOX(StandardPutFile) { classix_standard_put_file(globals, state, true, kRoot); }
CLASSIX_TOOLBOX(CustomPutFile) { classix_standard_put_file(globals, state, true, kRoot); }
CLASSIX_TOOLBOX(SFPutFile) { classix_standard_put_file(globals, state, false, kRoot); }
CLASSIX_TOOLBOX(SFPPutFile) { classix_standard_put_file(globals, state, false, kRoot); }
CLASSIX_TOOLBOX(SFPGetFile) {
  // SFGetFile's arguments plus a dialog ID and filter; drop the dialog hook.
  state->r8 = 0;
  classix_standard_file(globals, state, false, kRoot);
}
CLASSIX_TOOLBOX(CustomGetFile) {
  // (fileFilter, numTypes, typeList, reply, ...): StandardGetFile's layout
  // once the filter is ignored.
  state->r3 = 0;
  classix_standard_file(globals, state, true, kRoot);
}

// ---- Code Fragment Manager: fragments in files ------------------------------------
//
// GetDiskFragment(spec, offset, length, fragName, options, &connID, &main, errMsg)
// reads the fragment through the Leopard file bridge into guest memory that
// stays put for the connection, then loads it as GetMemFragment does. The same
// file range always maps to the same copy, so kFindCFrag finds it again.
CLASSIX_TOOLBOX(GetDiskFragment) {
  static std::map<std::tuple<uint32_t, std::string, uint32_t, uint32_t>, std::pair<uint32_t, uint32_t>>
      loaded;
  const uint32_t offset = state->r4, length = state->r5;
  Item item;
  int16_t error = item_from_spec(globals, state->r3, item);
  const auto key = std::make_tuple(item.dir, item.host, offset, length);
  auto found = loaded.find(key);
  if (!error && found == loaded.end()) {
    const int parent = classix_open_directory(globals, item.dir, kRoot);
    const int fd = parent < 0 ? -1 : ::openat(parent, item.host.c_str(), O_RDONLY);
    const int open_error = errno;
    if (parent >= 0) ::close(parent);
    if (fd < 0) {
      error = classix_errno_error(open_error);
    } else {
      struct stat status{};
      ::fstat(fd, &status);
      const uint64_t end = static_cast<uint64_t>(status.st_size);
      const uint64_t size = length ? length : (offset < end ? end - offset : 0);
      if (!size || offset + size > end) {
        error = -2820;  // cfragNoSectionErr: nothing there
      } else {
        auto* bytes = globals->allocator.Allocate("CFM disk fragment", size);
        if (::pread(fd, bytes, size, offset) != static_cast<ssize_t>(size)) {
          globals->allocator.Deallocate(bytes);
          error = -36;  // ioErr
        } else {
          found = loaded.emplace(key, std::make_pair(addr(globals, bytes),
                                                     static_cast<uint32_t>(size))).first;
        }
      }
      ::close(fd);
    }
  }
  if (error) {
    out32(globals, state->r8, 0);
    out32(globals, state->r9, 0);
    if (state->r10) write_pascal(globals, state->r10, item.mac);
    answer(state, error);
    return;
  }
  State load = *state;
  load.r3 = found->second.first;
  load.r4 = found->second.second;
  load.r5 = state->r6;
  load.r6 = state->r7;
  load.r7 = state->r8;
  load.r8 = state->r9;
  load.r9 = state->r10;
  classix_get_mem_fragment(globals, &load);
  state->r3 = load.r3;
}

// ---- Device Manager on file reference numbers ---------------------------------
//
// PBOpen/PBRead/PBWrite/PBClose on a file are the File Manager's calls; names
// starting with '.' are drivers, and there are none (no unit table).

namespace {
constexpr int16_t kControlErr = -17;
constexpr int16_t kStatusErr = -18;
constexpr int16_t kReadErr = -19;
constexpr int16_t kWritErr = -20;

int16_t pb_dev_open(Globals* g, State* st, uint32_t pb) {
  const uint32_t name = r32(g, pb + 18);
  if (valid(g, name, 2) && r8(g, name) && r8(g, name + 1) == '.') {
    w16(g, pb + 24, 0);
    return kFnfErr;
  }
  return pb_open_df(g, st, pb);
}

template <bool write>
int16_t pb_dev_io(Globals* g, State* st, uint32_t pb) {
  const int16_t reference = s16(g, pb + 24);
  w32(g, pb + 40, 0);
  if (!open_file(g, reference)) return reference < 0 ? (write ? kWritErr : kReadErr) : kRfNumErr;
  uint32_t actual = 0;
  const int16_t error = fork_io(g, st, reference, r16(g, pb + 44),
                                static_cast<int32_t>(r32(g, pb + 46)), r32(g, pb + 36),
                                r32(g, pb + 32), actual, write);
  w32(g, pb + 40, actual);
  uint32_t position = 0;
  if (get_fpos(g, st, reference, position) == 0) w32(g, pb + 46, position);
  return error;
}

int16_t pb_dev_close(Globals* g, State* st, uint32_t pb) {
  const int16_t reference = s16(g, pb + 24);
  if (open_file(g, reference)) return s(call(InterfaceLib_FSClose, g, st, {arg(reference)}));
  return reference < 0 ? 0 : kRfNumErr;
}
}  // namespace

CLASSIX_PB(Open, pb_dev_open, 28)
CLASSIX_PB(Read, pb_dev_io<false>, 50)
CLASSIX_PB(Write, pb_dev_io<true>, 50)
CLASSIX_PB(Close, pb_dev_close, 26)
CLASSIX_PB(Control, pb_answer<kControlErr>, 28)
CLASSIX_PB(Status, pb_answer<kStatusErr>, 28)
CLASSIX_PB(KillIO, pb_no_err, 26)
CLASSIX_TOOLBOX(PBOpenImmed) { run_pb(globals, state, pb_dev_open, false, 28); }
CLASSIX_TOOLBOX(PBReadImmed) { run_pb(globals, state, pb_dev_io<false>, false, 50); }
CLASSIX_TOOLBOX(PBWriteImmed) { run_pb(globals, state, pb_dev_io<true>, false, 50); }
CLASSIX_TOOLBOX(PBCloseImmed) { run_pb(globals, state, pb_dev_close, false, 26); }
CLASSIX_TOOLBOX(PBControlImmed) { run_pb(globals, state, pb_answer<kControlErr>, false, 28); }
CLASSIX_TOOLBOX(PBStatusImmed) { run_pb(globals, state, pb_answer<kStatusErr>, false, 28); }
CLASSIX_TOOLBOX(PBKillIOImmed) { run_pb(globals, state, pb_no_err, false, 26); }
// Everything completes before it returns, so the wait is over at once.
CLASSIX_TOOLBOX(PBWaitIOComplete) {
  state->r3 = valid(globals, state->r3, 18) ? err(s16(globals, state->r3 + 16)) : err(kParamErr);
}
// OpenDriver(name, &refNum), CloseDriver(refNum), Control/Status(refNum, code, param), KillIO(refNum)
CLASSIX_TOOLBOX(OpenDriver) {
  out16(globals, state->r4, 0);
  answer(state, kFnfErr);
}
CLASSIX_TOOLBOX(CloseDriver) { answer(state, s(state->r3) < 0 ? 0 : kRfNumErr); }
CLASSIX_TOOLBOX(Control) { answer(state, kControlErr); }
CLASSIX_TOOLBOX(Status) { answer(state, kStatusErr); }
CLASSIX_TOOLBOX(KillIO) { answer(state, 0); }
CLASSIX_TOOLBOX(GetDCtlEntry) { state->r3 = 0; }
CLASSIX_TOOLBOX(DriverInstall) { answer(state, -21); }  // badUnitErr: no unit table
CLASSIX_TOOLBOX(DriverInstallReserveMem) { answer(state, -21); }
CLASSIX_TOOLBOX(DrvrRemove) { answer(state, -21); }
CLASSIX_TOOLBOX(OpenDeskAcc) { state->r3 = 0; }  // no desk accessories
CLASSIX_TOOLBOX(CloseDeskAcc) {}
