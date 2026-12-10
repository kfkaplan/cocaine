#include "kernel/classix_toolbox_internal.h"

#include "ResourceManager.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace classix_tb;

namespace {
constexpr uint32_t kTextType = 0x54455854;  // TEXT
constexpr uint32_t kFondType = 0x464F4E44;  // FOND
constexpr uint32_t kScrapHandleLM = 0x0AB4;
constexpr uint32_t kScrapLengthLM = 0x0AB0;
constexpr uint32_t kResErrLM = 0x0A60;
constexpr uint32_t kTEText = 60;
constexpr uint32_t kTEHText = 62;
constexpr uint32_t kTEWordBreak = 38;
constexpr uint32_t kTEClickLoop = 42;
constexpr uint32_t kTEJust = 58;
constexpr uint32_t kTELineHeight = 24;
constexpr uint32_t kTEFontAscent = 26;
constexpr uint32_t kTESelStart = 32;
constexpr uint32_t kTESelEnd = 34;
constexpr uint32_t kTEHook = 86;
constexpr uint32_t kTECaretHook = 90;
constexpr uint32_t kTENLines = 94;
constexpr uint32_t kTELineStarts = 96;
constexpr uint32_t kTEDestRect = 0;
constexpr uint32_t kTEViewRect = 8;
constexpr uint32_t kTETxFont = 74;
constexpr uint32_t kTETxFace = 76;
constexpr uint32_t kTETxSize = 80;
constexpr uint32_t kTEHDispatchRec = 66;

std::map<int16_t, uint16_t>& res_file_attributes() {
  static std::map<int16_t, uint16_t> attributes;
  return attributes;
}
std::set<uint32_t>& te_auto_view_handles() {
  static std::set<uint32_t> handles;
  return handles;
}
std::set<uint32_t>& observed_resource_types() {
  static std::set<uint32_t> types{
      0x434F4445, 0x63667267, 0x76657273, 0x53545220, 0x53545223,
      0x4D454E55, 0x444C4F47, 0x57494E44, 0x43544C23, 0x50494354,
      0x464F4E44, 0x464F4E54, 0x4E464E54, 0x736E6420, 0x534E4420,
      0x69636E23, 0x49434E23, 0x4D424152, 0x44525456, 0x54455854,
      0x50415420, 0x43555253, 0x50494354, 0x5245534F, 0x4150504C,
      0x424E444C, 0x4449544C, 0x414C5254};
  return types;
}
struct PictSummary {
  uint16_t version = 0;
  uint16_t uniqueColors = 0;
  uint16_t totalColors = 0;
  uint16_t type = 0;
  int32_t hRes = 72 << 16;
  int32_t vRes = 72 << 16;
  QRect bounds{};
};
std::map<uint32_t, PictSummary>& pict_infos() {
  static std::map<uint32_t, PictSummary> infos;
  return infos;
}
uint32_t& next_pict_info() {
  static uint32_t next = 1;
  return next;
}

void answer(State* state, int16_t error) {
  state->r3 = err(error);
}
void set_res_error(Globals* globals, State* state, int16_t error) {
  low_memory_set(globals, kResErrLM, static_cast<uint16_t>(error), 2);
  // Classix's ResError keeps its own last-error value; let its own lookup and
  // load paths update it for the common success and not-found cases.
  if (error == 0) {
    call(InterfaceLib_SetResLoad, globals, state,
         {low_memory_get(globals, 0xA5E, 1)});
  } else if (error == kResNotFound) {
    call(InterfaceLib_GetResource, globals, state, {0x3F3F3F3F, 0x7FFF});
  }
}
bool te_record(Globals* globals, uint32_t te, uint32_t& record) {
  if (!valid(globals, te, 4)) return false;
  record = deref(globals, te);
  return valid(globals, record, 96 + 2);
}
uint32_t te_text(Globals* globals, uint32_t record) {
  return deref(globals, r32(globals, record + kTEHText));
}
uint32_t te_length(Globals* globals, uint32_t record) {
  return r16(globals, record + kTEText);
}
uint32_t te_scrap_handle(Globals* globals, State* state) {
  uint32_t handle = low_memory_get(globals, kScrapHandleLM, 4);
  if (!valid(globals, handle, 4)) {
    handle = new_handle(globals, state, 0);
    if (handle) low_memory_set(globals, kScrapHandleLM, handle, 4);
  }
  return handle;
}
void set_text_scrap(Globals* globals, State* state, const uint8_t* bytes,
                    uint32_t length) {
  const uint32_t handle = te_scrap_handle(globals, state);
  if (!handle || set_handle_size(globals, state, handle, length) != 0) return;
  const uint32_t data = deref(globals, handle);
  if (length && valid(globals, data, length)) std::memmove(ptr(globals, data), bytes, length);
  low_memory_set(globals, kScrapLengthLM, length, 2);
}
void write_pict_info(Globals* globals, uint32_t address, const PictSummary& info) {
  if (!valid(globals, address, 48)) return;
  std::memset(ptr(globals, address), 0, 48);
  w16(globals, address, info.version);
  w16(globals, address + 2, info.uniqueColors);
  w16(globals, address + 4, info.totalColors);
  w16(globals, address + 6, info.type);
  w32(globals, address + 8, static_cast<uint32_t>(info.hRes));
  w32(globals, address + 12, static_cast<uint32_t>(info.vRes));
  write_rect(globals, address + 16, info.bounds);
}
PictSummary pict_summary(Globals* globals, uint32_t picture_handle) {
  PictSummary result;
  const uint32_t picture = deref(globals, picture_handle);
  if (!valid(globals, picture, 10)) return result;
  const auto details = globals->allocator.GetDetails(picture);
  const size_t allocation_offset = globals->allocator.GetAllocationOffset(picture);
  if (!details || allocation_offset > details->Size()) return result;
  const size_t size = details->Size() - allocation_offset;
  size_t frame_offset = 2;
  auto plausible_frame = [&](size_t at) {
    if (at + 8 > size) return false;
    const QRect frame = read_rect(globals, picture + static_cast<uint32_t>(at));
    return frame.bottom >= frame.top && frame.right >= frame.left &&
           frame.bottom - frame.top < 32768 && frame.right - frame.left < 32768;
  };
  if (!plausible_frame(frame_offset) && size >= 522 && plausible_frame(514))
    frame_offset = 514;
  if (!plausible_frame(frame_offset)) return result;
  result.bounds = read_rect(globals, picture + static_cast<uint32_t>(frame_offset));
  result.totalColors = result.uniqueColors = 1;
  result.type = 0;
  const bool version_two = size > frame_offset + 10 &&
      r16(globals, picture + static_cast<uint32_t>(frame_offset + 8)) == 0x0011 &&
      r16(globals, picture + static_cast<uint32_t>(frame_offset + 10)) == 0x02FF;
  if (!version_two) return result;
  std::set<uint64_t> colors;
  size_t at = frame_offset + 12;
  for (size_t commands = 0; commands < 8192 && at + 2 <= size; ++commands) {
    const uint16_t opcode = r16(globals, picture + static_cast<uint32_t>(at));
    at += 2;
    size_t payload = 0;
    if (opcode == 0x00FF) break;
    if (opcode == 0x0000 || opcode == 0x001C || opcode == 0x001E) continue;
    if (opcode == 0x0001 || (opcode >= 0x0080 && opcode <= 0x0084)) {
      if (at + 2 > size) break;
      payload = r16(globals, picture + static_cast<uint32_t>(at));
      if (payload < 2 || at + payload > size) break;
      at += payload;
      continue;
    }
    if (opcode == 0x0C00) {
      if (at + 24 > size) break;
      const uint32_t hres = r32(globals, picture + static_cast<uint32_t>(at + 2));
      const uint32_t vres = r32(globals, picture + static_cast<uint32_t>(at + 6));
      if (hres) result.hRes = static_cast<int32_t>(hres);
      if (vres) result.vRes = static_cast<int32_t>(vres);
      at += 24;
      continue;
    }
    if (opcode == 0x001A || opcode == 0x001B || opcode == 0x001D || opcode == 0x001F) {
      if (at + 6 > size) break;
      const uint64_t rgb = uint64_t{r16(globals, picture + static_cast<uint32_t>(at))} << 32 |
          uint64_t{r16(globals, picture + static_cast<uint32_t>(at + 2))} << 16 |
          r16(globals, picture + static_cast<uint32_t>(at + 4));
      colors.insert(rgb);
      at += 6;
      continue;
    }
    if (opcode >= 0x0030 && opcode <= 0x0034) payload = 8;
    else if (opcode >= 0x0040 && opcode <= 0x0044) payload = 8;
    else if (opcode >= 0x0050 && opcode <= 0x0054) payload = 12;
    else if (opcode == 0x0002 || opcode == 0x0009 || opcode == 0x000A) payload = 8;
    else if (opcode == 0x0003 || opcode == 0x0005 || opcode == 0x0008 ||
             opcode == 0x000D || opcode == 0x0011 || opcode == 0x0015 || opcode == 0x0016) payload = 2;
    else if (opcode == 0x0004) payload = 2;
    else if (opcode == 0x0006 || opcode == 0x0007 || opcode == 0x000C) payload = 4;
    else if (opcode == 0x000E || opcode == 0x000F) payload = 4;
    else if (opcode == 0x0010) payload = 8;
    else if (opcode == 0x0020) payload = 8;
    else if (opcode == 0x0021) payload = 4;
    else if (opcode == 0x0022) payload = 6;
    else if (opcode == 0x0023) payload = 2;
    else if (opcode >= 0x0028 && opcode <= 0x002B) {
      const size_t prefix = opcode == 0x0028 ? 5 : opcode == 0x002B ? 2 : 1;
      if (at + prefix > size) break;
      payload = prefix + r8(globals, picture + static_cast<uint32_t>(at + prefix - 1));
      if (at + payload > size) break;
      at += payload;
      if (at & 1) ++at;
      continue;
    } else if (opcode >= 0x0070 && opcode <= 0x0074) {
      if (at + 2 > size) break;
      payload = r16(globals, picture + static_cast<uint32_t>(at));
      if (payload < 2 || at + payload > size) break;
      at += payload;
      if (at & 1) ++at;
      continue;
    } else {
      break;
    }
    if (at + payload > size) break;
    at += payload;
  }
  if (!colors.empty()) result.uniqueColors = result.totalColors =
      static_cast<uint16_t>(std::min<size_t>(colors.size(), 0xFFFF));
  return result;
}
PictSummary pixmap_summary(Globals* globals, uint32_t pixmap_handle) {
  PictSummary result;
  const uint32_t pixmap = deref(globals, pixmap_handle);
  if (!valid(globals, pixmap, 50)) return result;
  result.bounds = read_rect(globals, pixmap + 6);
  result.hRes = static_cast<int32_t>(r32(globals, pixmap + 22));
  result.vRes = static_cast<int32_t>(r32(globals, pixmap + 26));
  const uint16_t depth = r16(globals, pixmap + 32);
  if (depth && depth <= 16) {
    result.totalColors = static_cast<uint16_t>(1u << std::min<uint16_t>(depth, 15));
    result.uniqueColors = result.totalColors;
  } else if (depth > 16) {
    result.totalColors = result.uniqueColors = 0xFFFF;
  }
  const uint32_t table_handle = r32(globals, pixmap + 42);
  const uint32_t table = deref(globals, table_handle);
  if (valid(globals, table, 8)) {
    const uint32_t entries = static_cast<uint32_t>(r16(globals, table + 6)) + 1;
    if (entries <= 256 && valid(globals, table, 8 + entries * 8)) {
      std::set<uint64_t> colors;
      for (uint32_t i = 0; i < entries; ++i) {
        const uint32_t color = table + 8 + i * 8 + 2;
        colors.insert(uint64_t{r16(globals, color)} << 32 |
                      uint64_t{r16(globals, color + 2)} << 16 |
                      r16(globals, color + 4));
      }
      result.totalColors = static_cast<uint16_t>(entries);
      result.uniqueColors = static_cast<uint16_t>(colors.size());
    }
  }
  result.type = 1;
  return result;
}
void copy_selection_to_scrap(Globals* globals, State* state, uint32_t te) {
  uint32_t record;
  if (!te_record(globals, te, record)) return;
  const uint32_t start = r16(globals, record + kTESelStart);
  const uint32_t end = r16(globals, record + kTESelEnd);
  const uint32_t text = te_text(globals, record);
  const uint32_t length = end >= start ? end - start : 0;
  if (!length) return;
  set_text_scrap(globals, state, valid(globals, text + start, length)
      ? ptr(globals, text + start) : nullptr, length);
  call(InterfaceLib_TEToScrap, globals, state);
}
std::vector<uint32_t> types_for(Globals* globals, bool current_only) {
  auto result = std::vector<uint32_t>(observed_resource_types().begin(),
                                      observed_resource_types().end());
  result.erase(std::remove_if(result.begin(), result.end(), [&](uint32_t type) {
    return globals->resources().CountResources(Common::FourCharCode(type),
                                                current_only) == 0;
  }), result.end());
  return result;
}
uint32_t fsspec_for_fsref(Globals* globals, State* state, uint32_t fsref,
                          Scratch& spec) {
  const uint32_t result = call(InterfaceLib_FSGetCatalogInfo, globals, state,
                               {fsref, 0, 0, 0, spec.address(), 0});
  return result;
}
bool resource_file_already_open(Globals* globals, const std::string& name,
                                int16_t& reference) {
  for (const auto& file : globals->classixOpenFiles) {
    if (!file.resource_fork || file.resource_stream || file.name != name) continue;
    reference = file.reference;
    return true;
  }
  return false;
}
}  // namespace

// Resource Manager
CLASSIX_TOOLBOX(GetNamedResource) {
  const auto name = pstring(globals, state->r4);
  auto* entry = globals->resources().GetRawResource(Common::FourCharCode(state->r3), name);
  observed_resource_types().insert(state->r3);
  state->r3 = globals->resources().ResourceHandle(entry,
      low_memory_get(globals, 0xA5E, 1) != 0);
  set_res_error(globals, state, entry ? 0 : kResNotFound);
}
CLASSIX_TOOLBOX(Get1NamedResource) {
  const auto name = pstring(globals, state->r4);
  const uint32_t type = state->r3;
  observed_resource_types().insert(type);
  OSEnvironment::ResourceEntry* found = nullptr;
  for (uint32_t id = 0; id <= 0xFFFF; ++id) {
    auto* entry = globals->resources().CurrentResource(Common::FourCharCode(type),
                                                        static_cast<uint16_t>(id));
    if (entry && entry->name == name) { found = entry; break; }
  }
  state->r3 = globals->resources().ResourceHandle(found,
      low_memory_get(globals, 0xA5E, 1) != 0);
  set_res_error(globals, state, found ? 0 : kResNotFound);
}
CLASSIX_TOOLBOX(CountTypes) {
  const auto types = types_for(globals, false);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(types.size()));
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(Count1Types) {
  const auto types = types_for(globals, true);
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(types.size()));
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(GetIndType) {
  const int16_t index = static_cast<int16_t>(state->r4);
  const auto types = types_for(globals, false);
  if (!valid(globals, state->r3, 4) || index <= 0 ||
      static_cast<size_t>(index) > types.size()) {
    set_res_error(globals, state, kResNotFound);
    return;
  }
  w32(globals, state->r3, types[static_cast<size_t>(index - 1)]);
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(Get1IndType) {
  const int16_t index = static_cast<int16_t>(state->r4);
  const auto types = types_for(globals, true);
  if (!valid(globals, state->r3, 4) || index <= 0 ||
      static_cast<size_t>(index) > types.size()) {
    set_res_error(globals, state, kResNotFound);
    return;
  }
  w32(globals, state->r3, types[static_cast<size_t>(index - 1)]);
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(RGetResource) {
  const uint32_t handle = call(InterfaceLib_GetResource, globals, state,
                               {state->r3, state->r4});
  set_res_error(globals, state, handle ? 0 : kResNotFound);
  state->r3 = handle;
}
CLASSIX_TOOLBOX(UniqueID) {
  const uint32_t type = state->r3;
  static std::mt19937 generator(std::random_device{}());
  std::uniform_int_distribution<uint32_t> choose(128, 32767);
  for (uint32_t tries = 0; tries < 32768; ++tries) {
    const uint16_t id = static_cast<uint16_t>(choose(generator));
    if (!globals->resources().GetRawResource(Common::FourCharCode(type), id)) {
      state->r3 = id;
      set_res_error(globals, state, 0);
      return;
    }
  }
  state->r3 = 0;
  set_res_error(globals, state, -28);
}
CLASSIX_TOOLBOX(Unique1ID) {
  const uint32_t type = state->r3;
  static std::mt19937 generator(std::random_device{}());
  std::uniform_int_distribution<uint32_t> choose(128, 32767);
  for (uint32_t tries = 0; tries < 32768; ++tries) {
    const uint16_t id = static_cast<uint16_t>(choose(generator));
    if (!globals->resources().CurrentResource(Common::FourCharCode(type), id)) {
      state->r3 = id;
      set_res_error(globals, state, 0);
      return;
    }
  }
  state->r3 = 0;
  set_res_error(globals, state, -28);
}
CLASSIX_TOOLBOX(GetResAttrs) {
  uint8_t attributes = 0;
  if (!globals->resources().ResourceHandleAttributes(state->r3, attributes)) {
    state->r3 = 0;
    set_res_error(globals, state, kResNotFound);
    return;
  }
  state->r3 = attributes;
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(SetResAttrs) {
  auto* entry = globals->resources().ResourceForHandle(state->r3);
  if (!entry) { set_res_error(globals, state, kResNotFound); return; }
  const int16_t home = globals->resources().ResourceFileForHandle(state->r3);
  const auto writable = globals->resourceFileWritable.find(home);
  if (writable != globals->resourceFileWritable.end() && !writable->second) {
    set_res_error(globals, state, -61);
    return;
  }
  entry->attributes = static_cast<uint8_t>(state->r4);
  globals->resources().ResourceFileForHandle(state->r3, true);
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(GetResFileAttrs) {
  state->r3 = res_file_attributes()[static_cast<int16_t>(state->r3)];
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(SetResFileAttrs) {
  res_file_attributes()[static_cast<int16_t>(state->r3)] = static_cast<uint16_t>(state->r4);
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(SetResInfo) {
  auto* entry = globals->resources().ResourceForHandle(state->r3);
  if (!entry || !valid(globals, state->r5)) {
    set_res_error(globals, state, entry ? kParamErr : kResNotFound);
    return;
  }
  const uint16_t id = static_cast<uint16_t>(state->r4);
  const int16_t home = globals->resources().ResourceFileForHandle(state->r3);
  if (id != entry->id || home != globals->resources().CurrentResourceFile()) {
    set_res_error(globals, state, kUnimpErr);
    return;
  }
  const auto writable = globals->resourceFileWritable.find(home);
  if (writable != globals->resourceFileWritable.end() && !writable->second) {
    set_res_error(globals, state, -61);
    return;
  }
  const uint8_t attributes = entry->attributes;
  uint16_t current_id = 0;
  uint32_t current_type = 0;
  std::string current_name;
  if (!globals->resources().ResourceMetadata(state->r3, current_id, current_type, current_name)) {
    set_res_error(globals, state, kResNotFound);
    return;
  }
  globals->resources().AddResource(state->r3, Common::FourCharCode(current_type), id,
                                   pstring(globals, state->r5));
  entry = globals->resources().ResourceForHandle(state->r3);
  if (entry) entry->attributes = attributes;
  set_res_error(globals, state, entry ? 0 : kResNotFound);
}
CLASSIX_TOOLBOX(RemoveResource) {
  const int16_t home = globals->resources().ResourceFileForHandle(state->r3);
  if (!home) { set_res_error(globals, state, kResNotFound); return; }
  const auto writable = globals->resourceFileWritable.find(home);
  if (writable != globals->resourceFileWritable.end() && !writable->second) {
    set_res_error(globals, state, -61);
    return;
  }
  if (!globals->resources().DetachResource(state->r3)) {
    set_res_error(globals, state, kResNotFound);
    return;
  }
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(HomeResFile) {
  state->r3 = static_cast<uint32_t>(static_cast<int32_t>(
      globals->resources().ResourceFileForHandle(state->r3)));
  set_res_error(globals, state, state->r3 ? 0 : kResNotFound);
}
CLASSIX_TOOLBOX(GetMaxResourceSize) {
  state->r3 = 0x7FFFFFFFu;
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(GetResourceSizeOnDisk) {
  auto* entry = globals->resources().ResourceForHandle(state->r3);
  state->r3 = entry ? static_cast<uint32_t>(entry->end() - entry->begin()) : 0;
  set_res_error(globals, state, entry ? 0 : kResNotFound);
}
CLASSIX_TOOLBOX(SetResourceSize) {
  const uint32_t handle = state->r3;
  auto* entry = globals->resources().ResourceForHandle(handle);
  const int32_t requested = static_cast<int32_t>(state->r4);
  if (!entry) { set_res_error(globals, state, kResNotFound); return; }
  if (requested < 0) { set_res_error(globals, state, kParamErr); return; }
  const int16_t home = globals->resources().ResourceFileForHandle(handle);
  const auto writable = globals->resourceFileWritable.find(home);
  if (writable != globals->resourceFileWritable.end() && !writable->second) {
    set_res_error(globals, state, -61);
    return;
  }
  const int16_t error = set_handle_size(globals, state, handle,
                                        static_cast<uint32_t>(requested));
  if (error == 0) globals->resources().ResourceFileForHandle(handle, true);
  set_res_error(globals, state, error);
}
CLASSIX_TOOLBOX(WritePartialResource) {
  const uint32_t handle = state->r3;
  auto* entry = globals->resources().ResourceForHandle(handle);
  const int32_t offset = static_cast<int32_t>(state->r4);
  const int32_t count = static_cast<int32_t>(state->r6);
  const uint32_t data = deref(globals, handle);
  if (!entry) { set_res_error(globals, state, kResNotFound); return; }
  const int16_t home = globals->resources().ResourceFileForHandle(handle);
  const auto writable = globals->resourceFileWritable.find(home);
  if (writable != globals->resourceFileWritable.end() && !writable->second) {
    set_res_error(globals, state, -61);
    return;
  }
  if (offset < 0 || count < 0 || (count && !valid(globals, state->r5, count)) ||
      static_cast<uint64_t>(offset) + static_cast<uint32_t>(count) >
          static_cast<uint64_t>(entry->end() - entry->begin()) ||
      !valid(globals, data + static_cast<uint32_t>(offset), static_cast<size_t>(count))) {
    set_res_error(globals, state, kParamErr);
    return;
  }
  if (count) std::memmove(ptr(globals, data + offset), ptr(globals, state->r5), count);
  globals->resources().ResourceFileForHandle(handle, true);
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(SetResPurge) { set_res_error(globals, state, 0); }
CLASSIX_TOOLBOX(RsrcMapEntry) {
  state->r3 = 0;
  set_res_error(globals, state, 0);
}
CLASSIX_TOOLBOX(GetNextFOND) {
  const uint32_t count = static_cast<uint32_t>(globals->resources().CountResources(
      Common::FourCharCode(kFondType), false));
  auto* current = globals->resources().ResourceForHandle(state->r3);
  bool next = state->r3 == 0;
  for (uint32_t i = 1; i <= count; ++i) {
    auto* entry = globals->resources().IndexedResource(Common::FourCharCode(kFondType),
                                                        static_cast<int16_t>(i), false);
    if (!entry) continue;
    if (next) {
      state->r3 = globals->resources().ResourceHandle(entry, true);
      set_res_error(globals, state, 0);
      return;
    }
    if (entry == current) next = true;
  }
  state->r3 = 0;
  set_res_error(globals, state, kResNotFound);
}
CLASSIX_TOOLBOX(InitResources) { answer(state, 0); }
CLASSIX_TOOLBOX(RsrcZoneInit) { answer(state, 0); }
CLASSIX_TOOLBOX(TempInsertROMMap) { answer(state, 0); }
CLASSIX_TOOLBOX(FSResourceFileAlreadyOpen) {
  int16_t reference = 0;
  Scratch spec(globals, 70);
  if (fsspec_for_fsref(globals, state, state->r3, spec) != 0) {
    out16(globals, state->r5, 0);
    if (valid(globals, state->r4, 1)) w8(globals, state->r4, 0);
    state->r3 = 0;
    return;
  }
  const std::string name = pstring(globals, spec.address() + 6);
  const bool found = resource_file_already_open(globals, name, reference);
  if (valid(globals, state->r4, 1)) w8(globals, state->r4, found ? 1 : 0);
  out16(globals, state->r5, static_cast<uint16_t>(reference));
  state->r3 = found ? 1 : 0;
}
CLASSIX_TOOLBOX(FSpResourceFileAlreadyOpen) {
  int16_t reference = 0;
  const std::string name = pstring(globals, state->r3 + 6);
  const bool found = resource_file_already_open(globals, name, reference);
  if (valid(globals, state->r4, 1)) w8(globals, state->r4, found ? 1 : 0);
  out16(globals, state->r5, static_cast<uint16_t>(reference));
  state->r3 = found ? 1 : 0;
}
CLASSIX_TOOLBOX(FSOpenResFile) {
  Scratch spec(globals, 70);
  if (fsspec_for_fsref(globals, state, state->r3, spec) != 0) {
    state->r3 = err(-1);
    set_res_error(globals, state, -43);
    return;
  }
  const uint32_t reference = call(InterfaceLib_FSpOpenResFile, globals, state,
                                  {spec.address(), state->r4});
  const int16_t error = static_cast<int16_t>(call(InterfaceLib_ResError, globals, state));
  set_res_error(globals, state, error);
  state->r3 = reference;
}
CLASSIX_TOOLBOX(OpenRFPerm) {
  Scratch spec(globals, 70), fsref(globals, 80), fork_name(globals, 24), reference(globals, 2);
  const uint32_t made = call(InterfaceLib_FSMakeFSSpec, globals, state,
      {state->r4, 0, state->r3, spec.address()});
  if (static_cast<int16_t>(made) != 0) { state->r3 = made; return; }
  const uint32_t converted = call(InterfaceLib_FSpMakeFSRef, globals, state,
                                 {spec.address(), fsref.address()});
  if (static_cast<int16_t>(converted) != 0) { state->r3 = converted; return; }
  const char16_t resource_fork[] = u"ResourceFork";
  for (size_t i = 0; i < 12; ++i)
    w16(globals, fork_name.address() + static_cast<uint32_t>(i * 2), resource_fork[i]);
  const uint32_t error = call(InterfaceLib_FSOpenFork, globals, state,
      {fsref.address(), 12, fork_name.address(), state->r5, reference.address()});
  state->r3 = static_cast<int16_t>(error) == 0
      ? static_cast<uint32_t>(static_cast<int32_t>(s16(globals, reference.address())))
      : error;
}
CLASSIX_TOOLBOX(CreateResFile) {
  Scratch spec(globals, 70);
  const uint32_t make = call(InterfaceLib_FSMakeFSSpec, globals, state,
                             {0, 0, state->r3, spec.address()});
  if (static_cast<int16_t>(make) != 0 && static_cast<int16_t>(make) != -43) {
    set_res_error(globals, state, static_cast<int16_t>(make));
    return;
  }
  call(InterfaceLib_FSpCreateResFile, globals, state,
       {spec.address(), 0, 0, 0});
  const uint32_t error = call(InterfaceLib_ResError, globals, state);
  set_res_error(globals, state, static_cast<int16_t>(error));
}
CLASSIX_TOOLBOX(FSCreateResFile) {
  Scratch spec(globals, 70);
  const uint32_t create = call(InterfaceLib_FSCreateFileUnicode, globals, state,
      {state->r3, state->r4, state->r5, state->r6, state->r7, state->r8,
       state->r9 ? state->r9 : spec.address()});
  if (static_cast<int16_t>(create) != 0) {
    set_res_error(globals, state, static_cast<int16_t>(create));
    return;
  }
  const uint32_t spec_address = state->r9 ? state->r9 : spec.address();
  call(InterfaceLib_FSpCreateResFile, globals, state, {spec_address, 0, 0, 0});
  const uint32_t error = call(InterfaceLib_ResError, globals, state);
  set_res_error(globals, state, static_cast<int16_t>(error));
}

// TextEdit uses the same fixed TERec layout as Classix's TENew/TEClick/
// TEInsert/TESetText/TEUpdate implementations.
CLASSIX_TOOLBOX(TEGetText) {
  uint32_t record;
  state->r3 = te_record(globals, state->r3, record) ? r32(globals, record + kTEHText) : 0;
}
CLASSIX_TOOLBOX(TEGetHeight) {
  uint32_t record;
  if (!te_record(globals, state->r5, record)) { state->r3 = 0; return; }
  const int32_t start = static_cast<int32_t>(state->r4);
  const int32_t end = static_cast<int32_t>(state->r3);
  const int32_t line_height = std::max<int16_t>(1, s16(globals, record + kTELineHeight));
  const int32_t lines = std::max<int32_t>(0, std::min<int32_t>(end, 16000) -
                                                std::max<int32_t>(start, 0));
  state->r3 = static_cast<uint32_t>(lines * line_height);
}
CLASSIX_TOOLBOX(TEGetOffset) {
  const int16_t v = point_v(state->r3), h = point_h(state->r3);
  uint32_t record;
  if (!te_record(globals, state->r4, record)) { state->r3 = 0; return; }
  const int32_t line_height = std::max<int16_t>(1, s16(globals, record + kTELineHeight));
  const int32_t top = s16(globals, record + kTEDestRect);
  const int32_t left = s16(globals, record + kTEDestRect + 2);
  const int32_t line = std::max<int32_t>(0, (v - top) / line_height);
  const int32_t line_count = std::max<int16_t>(1, s16(globals, record + kTENLines));
  const int32_t actual_line = std::min(line, line_count - 1);
  const int32_t line_start = static_cast<int16_t>(r16(globals, record + kTELineStarts + actual_line * 2));
  const int32_t line_end = actual_line + 1 < line_count
      ? static_cast<int16_t>(r16(globals, record + kTELineStarts + (actual_line + 1) * 2))
      : static_cast<int32_t>(te_length(globals, record));
  state->r3 = static_cast<uint32_t>(std::clamp(line_start + std::max<int32_t>(0, (h - left) / 8),
                                               line_start, line_end));
}
CLASSIX_TOOLBOX(TEGetPoint) {
  const int32_t offset = static_cast<int16_t>(state->r3);
  uint32_t record;
  if (!te_record(globals, state->r4, record)) { state->r3 = 0; return; }
  const int32_t lines = std::max<int16_t>(1, s16(globals, record + kTENLines));
  int32_t line = 0;
  for (int32_t i = 1; i < lines; ++i) {
    if (static_cast<int16_t>(r16(globals, record + kTELineStarts + i * 2)) > offset) break;
    line = i;
  }
  const int32_t start = static_cast<int16_t>(r16(globals, record + kTELineStarts + line * 2));
  const int32_t top = s16(globals, record + kTEDestRect);
  const int32_t left = s16(globals, record + kTEDestRect + 2);
  const int32_t height = std::max<int16_t>(1, s16(globals, record + kTELineHeight));
  state->r3 = make_point(top + line * height, left + std::max(0, offset - start) * 8);
}
CLASSIX_TOOLBOX(TECut) {
  const uint32_t te = state->r3;
  copy_selection_to_scrap(globals, state, te);
  call(InterfaceLib_TEDelete, globals, state, {te});
}
CLASSIX_TOOLBOX(TECopy) { copy_selection_to_scrap(globals, state, state->r3); }
CLASSIX_TOOLBOX(TEPaste) {
  const uint32_t te = state->r3;
  if (static_cast<int32_t>(call(InterfaceLib_TEFromScrap, globals, state)) != 0) return;
  const uint32_t scrap = low_memory_get(globals, kScrapHandleLM, 4);
  const uint32_t length = low_memory_get(globals, kScrapLengthLM, 2);
  const uint32_t data = deref(globals, scrap);
  if (length && valid(globals, data, length))
    call(InterfaceLib_TEInsert, globals, state, {data, length, te});
}
CLASSIX_TOOLBOX(TEToScrap) {
  const uint32_t handle = te_scrap_handle(globals, state);
  const uint32_t length = low_memory_get(globals, kScrapLengthLM, 2);
  const uint32_t data = deref(globals, handle);
  call(InterfaceLib_ZeroScrap, globals, state);
  const uint32_t status = call(InterfaceLib_PutScrap, globals, state,
      {length, kTextType, data});
  state->r3 = status;
}
CLASSIX_TOOLBOX(TEFromScrap) {
  const uint32_t handle = te_scrap_handle(globals, state);
  Scratch offset(globals, 4);
  const uint32_t length = call(InterfaceLib_GetScrap, globals, state,
                               {handle, kTextType, offset.address()});
  if (static_cast<int32_t>(length) < 0) {
    low_memory_set(globals, kScrapLengthLM, 0, 2);
    state->r3 = length;
    return;
  }
  low_memory_set(globals, kScrapLengthLM, length, 2);
  state->r3 = 0;
}
CLASSIX_TOOLBOX(TEGetScrapLength) { state->r3 = low_memory_get(globals, kScrapLengthLM, 2); }
CLASSIX_TOOLBOX(TESetScrapLength) {
  const uint32_t length = std::min<uint32_t>(state->r3, 0xFFFF);
  low_memory_set(globals, kScrapLengthLM, length, 2);
  const uint32_t handle = te_scrap_handle(globals, state);
  if (handle) set_handle_size(globals, state, handle, length);
}
CLASSIX_TOOLBOX(TEScrapHandle) { state->r3 = te_scrap_handle(globals, state); }
CLASSIX_TOOLBOX(TEAutoView) {
  uint32_t record;
  if (!te_record(globals, state->r4, record)) return;
  if (state->r3) te_auto_view_handles().insert(state->r4);
  else te_auto_view_handles().erase(state->r4);
  (void)record;
}
CLASSIX_TOOLBOX(TESetAlignment) {
  uint32_t record;
  if (te_record(globals, state->r4, record)) w16(globals, record + kTEJust, state->r3);
}
CLASSIX_TOOLBOX(TESetClickLoop) {
  uint32_t record;
  if (te_record(globals, state->r4, record)) w32(globals, record + kTEClickLoop, state->r3);
}
CLASSIX_TOOLBOX(TESetWordBreak) {
  uint32_t record;
  if (te_record(globals, state->r4, record)) w32(globals, record + kTEWordBreak, state->r3);
}
CLASSIX_TOOLBOX(TEScroll) {
  const int16_t dh = static_cast<int16_t>(state->r3), dv = static_cast<int16_t>(state->r4);
  const uint32_t te = state->r5;
  uint32_t record;
  if (!te_record(globals, te, record)) return;
  w16(globals, record + kTEDestRect, static_cast<uint16_t>(s16(globals, record + kTEDestRect) + dv));
  w16(globals, record + kTEDestRect + 2, static_cast<uint16_t>(s16(globals, record + kTEDestRect + 2) + dh));
  call(InterfaceLib_TEUpdate, globals, state, {0, te});
}
CLASSIX_TOOLBOX(TEPinScroll) {
  const uint32_t te = state->r5;
  uint32_t record;
  if (!te_record(globals, te, record)) return;
  const int32_t line_height = std::max<int16_t>(1, s16(globals, record + kTELineHeight));
  const int32_t lines = std::max<int16_t>(1, s16(globals, record + kTENLines));
  const int32_t text_height = lines * line_height;
  const int32_t view_top = s16(globals, record + kTEViewRect);
  const int32_t view_left = s16(globals, record + kTEViewRect + 2);
  const int32_t view_bottom = s16(globals, record + kTEViewRect + 4);
  const int32_t view_right = s16(globals, record + kTEViewRect + 6);
  const int32_t view_height = std::max(0, view_bottom - view_top);
  const int32_t view_width = std::max(0, view_right - view_left);
  const int32_t text_length = static_cast<int32_t>(te_length(globals, record));
  int32_t max_columns = 0;
  for (int32_t i = 0; i < lines; ++i) {
    const int32_t start = static_cast<int16_t>(r16(globals, record + kTELineStarts + i * 2));
    const int32_t end = i + 1 < lines
        ? static_cast<int16_t>(r16(globals, record + kTELineStarts + (i + 1) * 2))
        : text_length;
    max_columns = std::max(max_columns, end - start);
  }
  const int32_t text_width = max_columns * 8;
  const int32_t old_top = s16(globals, record + kTEDestRect);
  const int32_t old_left = s16(globals, record + kTEDestRect + 2);
  const int32_t min_top = text_height > view_height ? view_bottom - text_height : view_top;
  const int32_t min_left = text_width > view_width ? view_right - text_width : view_left;
  const int32_t new_top = std::clamp(old_top + static_cast<int16_t>(state->r4),
                                     min_top, view_top);
  const int32_t new_left = std::clamp(old_left + static_cast<int16_t>(state->r3),
                                      min_left, view_left);
  call(InterfaceLib_TEScroll, globals, state,
       {static_cast<uint32_t>(new_left - old_left),
        static_cast<uint32_t>(new_top - old_top), te});
}
CLASSIX_TOOLBOX(TESelView) {
  const uint32_t te = state->r3;
  uint32_t record;
  if (!te_record(globals, te, record)) return;
  const int32_t selection = r16(globals, record + kTESelEnd);
  const int32_t lines = std::max<int16_t>(1, s16(globals, record + kTENLines));
  int32_t line = 0;
  for (int32_t i = 1; i < lines; ++i) {
    if (static_cast<int16_t>(r16(globals, record + kTELineStarts + i * 2)) > selection) break;
    line = i;
  }
  const int32_t start = static_cast<int16_t>(r16(globals, record + kTELineStarts + line * 2));
  const int32_t height = std::max<int16_t>(1, s16(globals, record + kTELineHeight));
  const int32_t x = s16(globals, record + kTEDestRect + 2) + (selection - start) * 8;
  const int32_t y = s16(globals, record + kTEDestRect) + line * height;
  const int32_t view_top = s16(globals, record + kTEViewRect);
  const int32_t view_left = s16(globals, record + kTEViewRect + 2);
  const int32_t view_bottom = s16(globals, record + kTEViewRect + 4);
  const int32_t view_right = s16(globals, record + kTEViewRect + 6);
  const int32_t dh = x < view_left ? view_left - x : x >= view_right ? view_right - x - 1 : 0;
  const int32_t dv = y < view_top ? view_top - y : y + height > view_bottom ? view_bottom - y - height : 0;
  if (dh || dv) call(InterfaceLib_TEScroll, globals, state,
                     {static_cast<uint32_t>(dh), static_cast<uint32_t>(dv), te});
  else call(InterfaceLib_TEUpdate, globals, state, {0, te});
}
CLASSIX_TOOLBOX(TEFeatureFlag) { state->r3 = 0; }
CLASSIX_TOOLBOX(TECustomHook) {
  uint32_t record;
  if (!te_record(globals, state->r5, record)) return;
  const uint32_t hook = valid(globals, state->r4, 4) ? r32(globals, state->r4) : 0;
  if (state->r3 == 0) w32(globals, record + kTEHook, hook);
  else if (state->r3 == 1) w32(globals, record + kTECaretHook, hook);
}
CLASSIX_TOOLBOX(TEGetStyle) {
  const uint32_t offset = state->r3;
  const uint32_t style = state->r4, line = state->r5, ascent = state->r6;
  uint32_t record;
  if (!te_record(globals, state->r7, record)) return;
  if (valid(globals, style, 12)) {
    w16(globals, style, r16(globals, record + kTETxFont));
    w16(globals, style + 2, static_cast<uint16_t>(r8(globals, record + kTETxFace + 1)) << 8);
    w16(globals, style + 4, r16(globals, record + kTETxSize));
    for (uint32_t i = 6; i < 12; i += 2) w16(globals, style + i, 0);
  }
  if (line) out16(globals, line, static_cast<uint16_t>(s16(globals, record + kTELineHeight)));
  if (ascent) out16(globals, ascent, static_cast<uint16_t>(s16(globals, record + kTEFontAscent)));
  (void)offset;
}
CLASSIX_TOOLBOX(TESetStyle) {
  const uint32_t te = state->r6;
  uint32_t record;
  if (!te_record(globals, te, record) || !valid(globals, state->r4, 6)) return;
  w16(globals, record + kTETxFont, r16(globals, state->r4));
  w16(globals, record + kTETxFace, static_cast<uint16_t>(r16(globals, state->r4 + 2) & 0xFF00));
  w16(globals, record + kTETxSize, r16(globals, state->r4 + 4));
  if (state->r5) call(InterfaceLib_TEUpdate, globals, state, {0, te});
}
CLASSIX_TOOLBOX(TEReplaceStyle) { /* Plain TextEdit has one uniform style. */ }
CLASSIX_TOOLBOX(TEContinuousStyle) {
  const uint32_t mode = state->r3, style = state->r4;
  uint32_t record;
  if (!te_record(globals, state->r5, record)) { state->r3 = 0; return; }
  if (valid(globals, mode, 2)) w16(globals, mode, 0);
  if (valid(globals, style, 12)) {
    w16(globals, style, r16(globals, record + kTETxFont));
    w16(globals, style + 2, static_cast<uint16_t>(r8(globals, record + kTETxFace + 1)) << 8);
    w16(globals, style + 4, r16(globals, record + kTETxSize));
    std::memset(ptr(globals, style + 6), 0, 6);
  }
  state->r3 = 1;
}
CLASSIX_TOOLBOX(TENumStyles) {
  const int32_t start = static_cast<int32_t>(state->r3), end = static_cast<int32_t>(state->r4);
  state->r3 = start <= end ? 1 : 0;
}
CLASSIX_TOOLBOX(TEStyleNew) {
  state->r3 = call(InterfaceLib_TENew, globals, state, {state->r3, state->r4});
  uint32_t record;
  if (te_record(globals, state->r3, record)) {
    const uint32_t style = new_handle(globals, state, 12);
    w32(globals, record + kTEHDispatchRec, style);
  }
}
CLASSIX_TOOLBOX(TEGetStyleHandle) {
  uint32_t record;
  state->r3 = te_record(globals, state->r3, record) ? r32(globals, record + kTEHDispatchRec) : 0;
}
CLASSIX_TOOLBOX(TESetStyleHandle) {
  uint32_t record;
  if (te_record(globals, state->r4, record)) w32(globals, record + kTEHDispatchRec, state->r3);
}
CLASSIX_TOOLBOX(TEGetStyleScrapHandle) {
  uint32_t record;
  state->r3 = te_record(globals, state->r3, record)
      ? r32(globals, record + kTEHDispatchRec) : 0;
}
CLASSIX_TOOLBOX(TEStyleInsert) {
  call(InterfaceLib_TEInsert, globals, state, {state->r3, state->r4, state->r6});
}
CLASSIX_TOOLBOX(TEStylePaste) { call(InterfaceLib_TEPaste, globals, state, {state->r3}); }
CLASSIX_TOOLBOX(TEUseStyleScrap) { /* Styled runs are flattened by this TE implementation. */ }

// Text Utilities: all matches are replaced in place, preserving handle size.
CLASSIX_TOOLBOX(ReplaceText) {
  const uint32_t base = state->r3;
  const std::string key = pstring(globals, state->r4);
  const std::string replacement = pstring(globals, state->r5);
  if (!base || key.empty()) { answer(state, kParamErr); return; }
  const uint32_t length = handle_size(globals, state, base);
  const uint32_t data = deref(globals, base);
  if (!valid(globals, data, length)) { answer(state, kParamErr); return; }
  std::string text(reinterpret_cast<const char*>(ptr(globals, data)), length);
  size_t position = 0;
  while ((position = text.find(key, position)) != std::string::npos) {
    text.replace(position, key.size(), replacement);
    position += replacement.size();
  }
  if (text.size() > std::numeric_limits<uint32_t>::max() ||
      set_handle_size(globals, state, base, static_cast<uint32_t>(text.size())) != 0) {
    answer(state, kMemFullErr);
    return;
  }
  const uint32_t resized = deref(globals, base);
  if (!text.empty()) std::memcpy(ptr(globals, resized), text.data(), text.size());
  answer(state, 0);
}

// Picture Utilities. PICT frame and PixMap metadata are collected without
// decoding pixel data; unknown opcode-specific statistics remain zero.
CLASSIX_TOOLBOX(GetPictInfo) {
  PictSummary info = pict_summary(globals, state->r3);
  info.version = static_cast<uint16_t>(state->r8);
  write_pict_info(globals, state->r4, info);
  answer(state, valid(globals, state->r4, 48) ? 0 : kParamErr);
}
CLASSIX_TOOLBOX(GetPixMapInfo) {
  PictSummary info = pixmap_summary(globals, state->r3);
  info.version = static_cast<uint16_t>(state->r8);
  write_pict_info(globals, state->r4, info);
  answer(state, valid(globals, state->r4, 48) ? 0 : kParamErr);
}
CLASSIX_TOOLBOX(NewPictInfo) {
  const uint32_t output = state->r3;
  if (!valid(globals, output, 4)) { answer(state, kParamErr); return; }
  uint32_t id = next_pict_info()++;
  if (id == 0) id = next_pict_info()++;
  pict_infos()[id] = {};
  pict_infos()[id].version = static_cast<uint16_t>(state->r7);
  w32(globals, output, id);
  answer(state, 0);
}
CLASSIX_TOOLBOX(RecordPictInfo) {
  auto found = pict_infos().find(state->r3);
  if (found == pict_infos().end()) { answer(state, kParamErr); return; }
  const uint16_t version = found->second.version;
  found->second = pict_summary(globals, state->r4);
  found->second.version = version;
  answer(state, 0);
}
CLASSIX_TOOLBOX(RecordPixMapInfo) {
  auto found = pict_infos().find(state->r3);
  if (found == pict_infos().end()) { answer(state, kParamErr); return; }
  const uint16_t version = found->second.version;
  found->second = pixmap_summary(globals, state->r4);
  found->second.version = version;
  answer(state, 0);
}
CLASSIX_TOOLBOX(RetrievePictInfo) {
  auto found = pict_infos().find(state->r3);
  if (found == pict_infos().end()) { answer(state, kParamErr); return; }
  write_pict_info(globals, state->r4, found->second);
  answer(state, valid(globals, state->r4, 48) ? 0 : kParamErr);
}
CLASSIX_TOOLBOX(DisposePictInfo) {
  pict_infos().erase(state->r3);
  answer(state, 0);
}

// QuickDraw's legacy cursor component API is absent from Classix.
CLASSIX_TOOLBOX(CloseCursorComponent) { answer(state, 0); }
CLASSIX_TOOLBOX(CursorComponentChanged) { answer(state, 0); }
CLASSIX_TOOLBOX(CursorComponentSetData) { answer(state, 0); }
CLASSIX_TOOLBOX(OpenCursorComponent) {
  out32(globals, state->r4, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(SetCursorComponent) { answer(state, 0); }
CLASSIX_TOOLBOX(GetPortCustomXFerProc) {
  out32(globals, state->r4, 0);
  out32(globals, state->r5, 0);
  out32(globals, state->r6, 0);
  answer(state, 0);
}
CLASSIX_TOOLBOX(CopyDeepMask) {
  call(InterfaceLib_CopyMask, globals, state,
       {state->r3, state->r4, state->r5, state->r6, state->r7, state->r8});
}

// QuickDraw's NQDMisc entry point has no additional functionality in this
// guest implementation.
CLASSIX_TOOLBOX(NQDMisc) { answer(state, 0); }
