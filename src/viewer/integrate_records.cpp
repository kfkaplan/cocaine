#include "viewer/integrate.h"

#include <cstdlib>
#include <climits>
#include <sstream>
#include <unistd.h>

namespace {
// The helper sends titles base64-encoded so a window name cannot break the
// line format; "-" stands for an empty title.
bool decode_base64(const std::string& text, std::string& out) {
  auto value = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  out.clear();
  uint32_t held = 0;
  int bits = 0;
  for (char c : text) {
    if (c == '=') break;
    const int v = value(c);
    if (v < 0) return false;
    held = held << 6 | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back((char)(held >> bits & 0xFF));
    }
  }
  return true;
}
}  // namespace

std::string integrated_menu_path(const std::string& session, int pid) {
  if (session.empty() || session.find('/') != std::string::npos ||
      session.find("..") != std::string::npos || pid <= 0) return {};
  char tmp[PATH_MAX] = "/tmp/";
  confstr(_CS_DARWIN_USER_TEMP_DIR, tmp, sizeof tmp);
  return std::string(tmp) + session + "/menus-" + std::to_string(pid);
}

std::string integrated_surface_path(const std::string& session, uint32_t window) {
  if (session.empty() || session.find('/') != std::string::npos ||
      session.find("..") != std::string::npos || !window) return {};
  char tmp[PATH_MAX] = "/tmp/";
  confstr(_CS_DARWIN_USER_TEMP_DIR, tmp, sizeof tmp);
  return std::string(tmp) + session + "/window-" + std::to_string(window);
}

std::string integrated_menu_records(const IntegratedMenus& menus) {
  constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  auto encode = [&](const std::string& text) {
    if (text.empty()) return std::string("-");
    std::string result;
    uint32_t held = 0;
    int bits = 0;
    for (unsigned char c : text) {
      held = held << 8 | c;
      bits += 8;
      while (bits >= 6) {
        bits -= 6;
        result += alphabet[(held >> bits) & 63];
      }
    }
    if (bits) result += alphabet[(held << (6 - bits)) & 63];
    while (result.size() % 4) result += '=';
    return result;
  };
  std::ostringstream out;
  out << "S " << menus.revision << ' ' << menus.active << ' ' << menus.ui_mode << ' '
      << menus.ui_options << '\n';
  for (const auto& item : menus.items)
    out << "M " << item.id << ' ' << item.parent << ' ' << item.flags << ' '
        << item.key << ' ' << item.modifiers << ' ' << encode(item.title) << '\n';
  out << "E\n";
  return out.str();
}

bool parse_integrated_menus(const std::string& text, IntegratedMenus& out) {
  if (text.size() > 1024 * 1024) return false;
  IntegratedMenus next;
  std::istringstream input(text);
  std::string line, kind, extra;
  uint64_t revision;
  int active;
  if (!std::getline(input, line)) return false;
  std::istringstream header(line);
  if (!(header >> kind >> revision >> active) || kind != "S" || !revision ||
      revision > UINT32_MAX || (active != 0 && active != 1)) return false;
  uint64_t ui_mode = 0, ui_options = 0;
  if (header >> ui_mode) {
    if (!(header >> ui_options) || ui_mode > 255 || ui_options > UINT32_MAX) return false;
  }
  header.clear();
  if (header >> extra) return false;
  next.revision = (uint32_t)revision;
  next.active = active != 0;
  next.ui_mode = (uint32_t)ui_mode;
  next.ui_options = (uint32_t)ui_options;
  while (std::getline(input, line)) {
    if (line == "E") {
      if (std::getline(input, line)) return false;
      out = std::move(next);
      return true;
    }
    std::istringstream record(line);
    uint64_t id, parent, flags, key, modifiers;
    std::string title;
    if (!(record >> kind >> id >> parent >> flags >> key >> modifiers >> title) ||
        kind != "M" || record >> extra || id != next.items.size() + 1 ||
        parent >= id || flags > 7 || key > 65535 || modifiers > 15 ||
        next.items.size() >= 4096) return false;
    IntegratedMenuItem item{(uint32_t)id, (uint32_t)parent, (uint32_t)flags,
                            (uint32_t)key, (uint32_t)modifiers, {}};
    if (title != "-" && !decode_base64(title, item.title)) return false;
    next.items.push_back(std::move(item));
  }
  return false;
}

bool parse_integrated_window(const std::string& line, IntegratedGuestWindow& out) {
  std::istringstream in(line);
  std::string kind, title;
  long long id = -1;
  if (!(in >> kind >> id >> out.layer >> out.x >> out.y >> out.width >> out.height >>
        out.alpha_milli >> title) ||
      kind != "W" || id < 0 || id > UINT32_MAX || out.width < 0 || out.height < 0)
    return false;
  out.id = (uint32_t)id;
  if (title == "-") {
    out.title.clear();
    return true;
  }
  return decode_base64(title, out.title);
}

bool integrated_window_presented(const IntegratedGuestWindow& window) {
  // Negative levels are the desktop and what cocaine's wallpaper draws on;
  // levels of 1000 and up are the window server's own (its cursor sits near
  // the top of the range). The guest menu bar (24) and status bar (25) are
  // replaced by the Mac's own menu bar. Ordinary, floating, modal and
  // pop-up menu windows all lie between.
  if (window.layer < 0 || window.layer >= 1000 || window.layer == 24 || window.layer == 25)
    return false;
  return window.alpha_milli > 0 && window.width > 0 && window.height > 0;
}

bool integrated_display_captured(const std::vector<IntegratedGuestWindow>& windows,
                                 int32_t width, int32_t height) {
  for (const IntegratedGuestWindow& window : windows)
    if (window.layer >= 1000 && window.alpha_milli > 0 && window.x <= 0 && window.y <= 0 &&
        window.x + window.width >= width && window.y + window.height >= height)
      return true;
  return false;
}
