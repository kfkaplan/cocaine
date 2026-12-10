#include "kernel/classix_bitmap_font.h"

#include <dirent.h>

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace {

uint16_t u16(const uint8_t* bytes) { return static_cast<uint16_t>(bytes[0] << 8 | bytes[1]); }

uint32_t u32(const uint8_t* bytes) {
  return static_cast<uint32_t>(u16(bytes)) << 16 | u16(bytes + 2);
}

std::string lowercase(std::string_view text) {
  std::string result(text);
  for (char& c : result) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return result;
}

struct Resource {
  uint32_t type;
  int16_t id;
  std::string name;
  uint32_t dataOffset;
};

constexpr uint32_t fourcc(const char (&code)[5]) {
  return static_cast<uint32_t>(static_cast<uint8_t>(code[0])) << 24 |
         static_cast<uint32_t>(static_cast<uint8_t>(code[1])) << 16 |
         static_cast<uint32_t>(static_cast<uint8_t>(code[2])) << 8 |
         static_cast<uint8_t>(code[3]);
}

// A resource file held in a data fork, as Mac OS X's .dfont suitcases are.
class DataForkResources {
 public:
  explicit DataForkResources(std::string path) : path_(std::move(path)) {
    std::ifstream input(path_, std::ios::binary);
    uint8_t header[16];
    if (!input.read(reinterpret_cast<char*>(header), sizeof header)) return;
    dataStart_ = u32(header);
    const uint32_t mapStart = u32(header + 4);
    const uint32_t mapLength = u32(header + 12);
    if (mapLength < 30 || mapLength > 16 * 1024 * 1024) return;
    std::vector<uint8_t> map(mapLength);
    input.seekg(mapStart);
    if (!input.read(reinterpret_cast<char*>(map.data()), map.size())) return;
    const size_t typeList = u16(map.data() + 24);
    const size_t nameList = u16(map.data() + 26);
    if (typeList + 2 > map.size()) return;
    const size_t types = static_cast<uint16_t>(u16(map.data() + typeList) + 1);
    for (size_t t = 0; t < types; ++t) {
      const size_t entry = typeList + 2 + t * 8;
      if (entry + 8 > map.size()) return;
      const uint32_t type = u32(map.data() + entry);
      const size_t count = static_cast<uint16_t>(u16(map.data() + entry + 4) + 1);
      const size_t references = typeList + u16(map.data() + entry + 6);
      for (size_t r = 0; r < count; ++r) {
        const size_t reference = references + r * 12;
        if (reference + 12 > map.size()) return;
        Resource resource{type, static_cast<int16_t>(u16(map.data() + reference)), {},
                          u32(map.data() + reference + 4) & 0xffffff};
        const uint16_t nameOffset = u16(map.data() + reference + 2);
        const size_t name = nameList + nameOffset;
        if (nameOffset != 0xffff && name < map.size() && name + 1 + map[name] <= map.size())
          resource.name.assign(reinterpret_cast<const char*>(map.data() + name + 1), map[name]);
        resources_.push_back(std::move(resource));
      }
    }
  }

  const std::vector<Resource>& resources() const { return resources_; }

  std::optional<std::vector<uint8_t>> read(uint32_t type, int16_t id) const {
    for (const Resource& resource : resources_) {
      if (resource.type != type || resource.id != id) continue;
      std::ifstream input(path_, std::ios::binary);
      uint8_t length[4];
      input.seekg(static_cast<std::streamoff>(dataStart_) + resource.dataOffset);
      if (!input.read(reinterpret_cast<char*>(length), 4)) return std::nullopt;
      const uint32_t size = u32(length);
      if (size > 16 * 1024 * 1024) return std::nullopt;
      std::vector<uint8_t> data(size);
      if (!input.read(reinterpret_cast<char*>(data.data()), size)) return std::nullopt;
      return data;
    }
    return std::nullopt;
  }

 private:
  std::string path_;
  uint32_t dataStart_ = 0;
  std::vector<Resource> resources_;
};

struct Family {
  std::shared_ptr<DataForkResources> file;
  int16_t fond;
};

std::map<std::string, Family> index_families() {
  std::map<std::string, Family> families;
  const char* root = std::getenv("COCAINE_SYSROOT");
  if (root == nullptr || *root == '\0') return families;
  for (const char* folder : {"/System/Library/Fonts", "/Library/Fonts"}) {
    const std::string directory = std::string(root) + folder;
    DIR* listing = opendir(directory.c_str());
    if (listing == nullptr) continue;
    while (const dirent* entry = readdir(listing)) {
      const std::string name = entry->d_name;
      if (name.size() < 6 || lowercase(name.substr(name.size() - 6)) != ".dfont") continue;
      auto file = std::make_shared<DataForkResources>(directory + "/" + name);
      for (const Resource& resource : file->resources())
        if (resource.type == fourcc("FOND") && !resource.name.empty())
          families.emplace(lowercase(resource.name), Family{file, resource.id});
    }
    closedir(listing);
  }
  return families;
}

}  // namespace

size_t ClassixBitmapStrike::index(uint8_t character) const {
  const size_t missing = static_cast<size_t>(lastChar - firstChar + 1);
  if (character < firstChar || character > lastChar) return missing;
  const size_t glyph = static_cast<size_t>(character - firstChar);
  return offsetWidths[glyph] == 0xffff ? missing : glyph;
}

int ClassixBitmapStrike::width(uint8_t character) const {
  const uint16_t ow = offsetWidths[index(character)];
  return ow == 0xffff ? 0 : ow & 0xff;
}

int ClassixBitmapStrike::width(const uint8_t* text, size_t length) const {
  int total = 0;
  for (size_t i = 0; i < length; ++i) total += width(text[i]);
  return total;
}

std::unique_ptr<ClassixBitmapStrike> classix_parse_bitmap_font(const uint8_t* data,
                                                               size_t length) {
  if (data == nullptr || length < 26) return nullptr;
  const uint16_t fontType = u16(data);
  auto strike = std::make_unique<ClassixBitmapStrike>();
  strike->firstChar = static_cast<int16_t>(u16(data + 2));
  strike->lastChar = static_cast<int16_t>(u16(data + 4));
  strike->widMax = static_cast<int16_t>(u16(data + 6));
  strike->kernMax = static_cast<int16_t>(u16(data + 8));
  const int nDescent = static_cast<int16_t>(u16(data + 10));
  strike->fRectHeight = static_cast<int16_t>(u16(data + 14));
  const uint32_t owTLoc = (nDescent > 0 ? static_cast<uint32_t>(nDescent) << 16 : 0) |
                          u16(data + 16);
  strike->ascent = static_cast<int16_t>(u16(data + 18));
  strike->descent = static_cast<int16_t>(u16(data + 20));
  strike->leading = static_cast<int16_t>(u16(data + 22));
  const int rowWords = static_cast<int16_t>(u16(data + 24));
  // Color (deeper than 1-bit) strikes and malformed headers are left to outlines.
  if ((fontType & 0x000c) != 0 || strike->firstChar < 0 || strike->lastChar > 255 ||
      strike->firstChar > strike->lastChar || strike->fRectHeight <= 0 ||
      strike->fRectHeight > 255 || rowWords <= 0)
    return nullptr;
  strike->rowBytes = static_cast<size_t>(rowWords) * 2;
  const size_t imageBytes = strike->rowBytes * strike->fRectHeight;
  const size_t entries = static_cast<size_t>(strike->lastChar - strike->firstChar + 3);
  const size_t locations = 26 + imageBytes;
  const size_t offsetWidths = 16 + static_cast<size_t>(owTLoc) * 2;
  if (locations + entries * 2 > length || offsetWidths + entries * 2 > length) return nullptr;
  strike->image.assign(data + 26, data + 26 + imageBytes);
  for (size_t i = 0; i < entries; ++i) {
    strike->locations.push_back(u16(data + locations + i * 2));
    strike->offsetWidths.push_back(u16(data + offsetWidths + i * 2));
  }
  const size_t bitWidth = strike->rowBytes * 8;
  for (size_t i = 0; i + 1 < entries; ++i)
    if (strike->offsetWidths[i] != 0xffff &&
        (strike->locations[i] > strike->locations[i + 1] || strike->locations[i + 1] > bitWidth))
      return nullptr;
  return strike;
}

const ClassixBitmapStrike* classix_bitmap_strike(std::string_view family, int size) {
  if (size <= 0 || size > 127 || family.empty()) return nullptr;
  static std::mutex mutex;
  static std::map<std::string, Family>* families = nullptr;
  static std::map<std::pair<std::string, int>, std::unique_ptr<ClassixBitmapStrike>> strikes;
  std::lock_guard<std::mutex> lock(mutex);
  if (families == nullptr) families = new std::map<std::string, Family>(index_families());
  const std::string key = lowercase(family);
  const auto cached = strikes.find({key, size});
  if (cached != strikes.end()) return cached->second.get();
  std::unique_ptr<ClassixBitmapStrike>& strike = strikes[{key, size}];
  const auto found = families->find(key);
  if (found == families->end()) return nullptr;
  const auto fond = found->second.file->read(fourcc("FOND"), found->second.fond);
  if (!fond || fond->size() < 54) return nullptr;
  const size_t count = static_cast<uint16_t>(u16(fond->data() + 52) + 1);
  for (size_t i = 0; i < count && 54 + i * 6 + 6 <= fond->size(); ++i) {
    const uint8_t* entry = fond->data() + 54 + i * 6;
    if (u16(entry) != size || u16(entry + 2) != 0) continue;
    const int16_t id = static_cast<int16_t>(u16(entry + 4));
    for (uint32_t type : {fourcc("NFNT"), fourcc("FONT")}) {
      if (const auto data = found->second.file->read(type, id)) {
        strike = classix_parse_bitmap_font(data->data(), data->size());
        if (strike) return strike.get();
      }
    }
  }
  return nullptr;
}
