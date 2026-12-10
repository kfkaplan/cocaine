#pragma once

#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <array>
#include <cerrno>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <sys/stat.h>
#include <utility>
#include <vector>

struct ClassixFontFamily {
  int16_t id;
  std::string name;
  std::string postscript;
};

inline bool classix_font_name_equal(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

inline const auto& classix_builtin_font_families() {
  static const std::array<std::pair<std::string_view, int16_t>, 14> families{{
      {"Chicago", 0}, {"New York", 2}, {"Geneva", 3}, {"Monaco", 4},
      {"Venice", 5}, {"London", 6}, {"Athens", 7}, {"San Francisco", 8},
      {"Toronto", 9}, {"Palatino", 16}, {"Times", 20}, {"Helvetica", 21},
      {"Courier", 22}, {"Symbol", 23}}};
  return families;
}

inline const std::vector<ClassixFontFamily>& classix_local_font_families() {
  static const auto families = [] {
    std::vector<ClassixFontFamily> result;
    const char* root = std::getenv("COCAINE_SYSROOT");
    if (!root || !*root) return result;
    const std::string path = std::string(root) + "/.cocaine/classix/fonts/families.tsv";
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) {
      if (errno == ENOENT || errno == ENOTDIR) return result;
      throw std::system_error(errno, std::generic_category(), "cannot inspect Classic font catalog " + path);
    }
    if (!S_ISREG(info.st_mode))
      throw std::runtime_error("Classic font catalog is not a regular file: " + path);
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open Classic font catalog: " + path);
    std::string line;
    while (std::getline(input, line)) {
      const auto first = line.find('\t');
      const auto second = first == std::string::npos ? first : line.find('\t', first + 1);
      int id = 0;
      if (first == std::string::npos || second == std::string::npos ||
          line.find('\t', second + 1) != std::string::npos)
        throw std::runtime_error("invalid Classic font catalog entry in " + path);
      const auto parsed = std::from_chars(line.data(), line.data() + first, id);
      std::string name = line.substr(first + 1, second - first - 1);
      std::string postscript = line.substr(second + 1);
      if (parsed.ec != std::errc{} || parsed.ptr != line.data() + first ||
          id < 0 || id > INT16_MAX || name.empty() || postscript.empty() ||
          name.find('/') != std::string::npos || name == "." || name == "..")
        throw std::runtime_error("invalid Classic font catalog entry in " + path);
      for (const auto& family : result)
        if (family.id == id || classix_font_name_equal(family.name, name))
          throw std::runtime_error("duplicate Classic font catalog entry in " + path);
      result.push_back({static_cast<int16_t>(id), std::move(name), std::move(postscript)});
    }
    if (input.bad()) throw std::runtime_error("cannot read Classic font catalog: " + path);
    return result;
  }();
  return families;
}

inline int16_t classix_text_font_id(std::string_view requested) {
  for (const auto& [name, id] : classix_builtin_font_families())
    if (classix_font_name_equal(name, requested)) return id;
  for (const auto& family : classix_local_font_families())
    if (classix_font_name_equal(family.name, requested)) return family.id;
  return 0;
}

inline void classix_register_local_font(const char* name) {
  const char* root = std::getenv("COCAINE_SYSROOT");
  if (!root || !*root) return;
  static std::mutex mutex;
  static std::set<std::string> checked;
  std::lock_guard<std::mutex> lock(mutex);
  if (checked.count(name)) return;
  const std::string path = std::string(root) + "/.cocaine/classix/fonts/" + name + ".ttf";
  struct stat info {};
  if (stat(path.c_str(), &info) != 0) {
    if (errno != ENOENT && errno != ENOTDIR)
      throw std::system_error(errno, std::generic_category(), "cannot inspect Classic font " + path);
    checked.insert(name);
    return;
  }
  if (!S_ISREG(info.st_mode))
    throw std::runtime_error("Classic font is not a regular file: " + path);
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      kCFAllocatorDefault, reinterpret_cast<const UInt8*>(path.c_str()),
      path.size(), false);
  if (!url) throw std::runtime_error("cannot create Classic font URL: " + path);
  CFErrorRef error = nullptr;
  const bool registered = CTFontManagerRegisterFontsForURL(
      url, kCTFontManagerScopeProcess, &error);
  CFRelease(url);
  if (!registered) {
    const CFIndex code = error ? CFErrorGetCode(error) : 0;
    if (error) CFRelease(error);
    throw std::runtime_error("cannot register Classic font " + path +
                             " (Core Text error " + std::to_string(code) + ")");
  }
  if (error) CFRelease(error);
  checked.insert(name);
}

inline bool classix_text_font_available(const char* name) {
  CFStringRef font_name = CFStringCreateWithCString(
      kCFAllocatorDefault, name, kCFStringEncodingUTF8);
  if (!font_name)
    throw std::runtime_error("could not create Classic font name");
  CGFontRef font = CGFontCreateWithFontName(font_name);
  CFRelease(font_name);
  if (!font) return false;
  CGFontRelease(font);
  return true;
}

inline const char* classix_text_font_name(int16_t font) {
  const char* requested = nullptr;
  for (const auto& [name, id] : classix_builtin_font_families()) {
    if (id == font) {
      requested = name.data();
      break;
    }
  }
  const ClassixFontFamily* local = nullptr;
  for (const auto& family : classix_local_font_families()) {
    if ((requested && classix_font_name_equal(family.name, requested)) ||
        (!requested && family.id == font)) {
      local = &family;
      if (!requested) requested = family.name.c_str();
      break;
    }
  }
  if (!requested) requested = "Geneva";
  if (classix_text_font_available(requested)) return requested;
  if (local && classix_text_font_available(local->postscript.c_str()))
    return local->postscript.c_str();
  classix_register_local_font(requested);
  if (classix_text_font_available(requested)) return requested;
  if (local && classix_text_font_available(local->postscript.c_str()))
    return local->postscript.c_str();
  const char* fallback = font == 2 ? "Times" : "Geneva";
  if (classix_text_font_available(fallback)) return fallback;
  if (classix_text_font_available("Helvetica")) return "Helvetica";
  throw std::runtime_error("no usable Classic text font is available");
}
