#include "macho/classic.h"

#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
void put16(std::vector<unsigned char>& b, size_t p, unsigned n) {
  b[p] = n >> 8;
  b[p + 1] = n;
}
void put32(std::vector<unsigned char>& b, size_t p, unsigned n) {
  put16(b, p, n >> 16);
  put16(b, p + 2, n);
}
bool check(const std::vector<unsigned char>& bytes, ClassicForkKind expected,
           std::vector<ClassicResource>* resources = nullptr, const char* diagnostic = nullptr) {
  char path[] = "/tmp/cocaine-classic-fork-XXXXXX";
  const int fd = mkstemp(path);
  if (fd < 0) return false;
  unlink(path);
  const ssize_t written = write(fd, bytes.data(), bytes.size());
  std::string err;
  const ClassicForkKind actual = written == (ssize_t)bytes.size()
      ? inspect_classic_fork(fd, err, resources) : ClassicForkKind::Invalid;
  close(fd);
  if (actual != expected || (actual == ClassicForkKind::Invalid && err.empty()) ||
      (diagnostic && err.find(diagnostic) == std::string::npos)) {
    std::fprintf(stderr, "resource fork classification failed: %s\n", err.c_str());
    return false;
  }
  return true;
}
}

int main() {
  // Two synthetic CODE resources: a CODE 0 header and a short code segment.
  std::vector<unsigned char> b(128);
  put32(b, 0, 16); put32(b, 4, 44);
  put32(b, 8, 28); put32(b, 12, 84);
  put32(b, 16, 16); put32(b, 36, 4);
  put16(b, 44 + 24, 28);
  put16(b, 44 + 26, 84);
  put16(b, 44 + 28, 0);
  b[74] = 'C'; b[75] = 'O'; b[76] = 'D'; b[77] = 'E';
  put16(b, 78, 1); put16(b, 80, 10);
  put16(b, 82, 0); put16(b, 94, 1); b[101] = 20;
  put16(b, 84, 0xffff); put16(b, 96, 0xffff);
  std::vector<ClassicResource> resources;
  if (!check(b, ClassicForkKind::M68kCode, &resources) || resources.size() != 2 ||
      !resources[0].name.empty() || !resources[1].name.empty()) return 1;
  auto named = b;
  named.resize(128 + 4 + 256);
  put32(named, 12, named.size() - 44);
  put16(named, 84, 0); put16(named, 96, 4);
  named[128] = 3; named[129] = 0x80; named[130] = 0; named[131] = 'Z';
  named[132] = 255;
  std::vector<uint8_t> long_name(255);
  for (size_t i = 0; i < long_name.size(); ++i)
    named[133 + i] = long_name[i] = (uint8_t)(i + 1);
  if (!check(named, ClassicForkKind::M68kCode, &resources) || resources.size() != 2 ||
      resources[0].name != std::vector<uint8_t>{0x80, 0, 'Z'} ||
      resources[1].name != long_name) return 1;
  auto invalid_name = named;
  put16(invalid_name, 84, 0xfffe);
  if (!check(invalid_name, ClassicForkKind::Invalid, nullptr,
             "invalid resource name offset")) return 1;
  invalid_name = named;
  invalid_name.pop_back();
  put32(invalid_name, 12, invalid_name.size() - 44);
  if (!check(invalid_name, ClassicForkKind::Invalid, &resources,
             "truncated resource name")) return 1;
  auto bad = b;
  put16(bad, 80, 0xffff);
  if (!check(bad, ClassicForkKind::Invalid)) return 1;
  bad = b;
  put16(bad, 94, 0);
  if (!check(bad, ClassicForkKind::NoCode, &resources) || resources.size() != 2 ||
      resources[0].id != 0 || resources[1].id != 0 ||
      resources[0].offset != 20 || resources[0].size != 16 ||
      resources[1].offset != 40 || resources[1].size != 4 ||
      !check(bad, ClassicForkKind::NoCode)) return 1;
  // The second duplicate cannot make an unusable first CODE 0 loadable.
  auto duplicate_code = b;
  duplicate_code.resize(140);
  put32(duplicate_code, 12, 96); put16(duplicate_code, 70, 96);
  put16(duplicate_code, 78, 2);
  put16(duplicate_code, 82, 0); put16(duplicate_code, 94, 0);
  duplicate_code[89] = 20; duplicate_code[101] = 0;
  put16(duplicate_code, 106, 1); put16(duplicate_code, 108, 0xffff);
  duplicate_code[113] = 20;
  if (!check(duplicate_code, ClassicForkKind::NoCode, &resources) ||
      resources.size() != 3 || resources[0].size != 4 || resources[1].size != 16 ||
      !check(duplicate_code, ClassicForkKind::NoCode)) return 1;
  duplicate_code[89] = 0; duplicate_code[101] = 20;
  if (!check(duplicate_code, ClassicForkKind::M68kCode, &resources) ||
      resources.size() != 3 || resources[0].size != 16 || resources[1].size != 4 ||
      !check(duplicate_code, ClassicForkKind::M68kCode)) return 1;
  // Every duplicate is still bounds-checked when the map is enumerated.
  put32(duplicate_code, 36, 1000);
  if (!check(duplicate_code, ClassicForkKind::Invalid, &resources, "truncated resource") ||
      !check(duplicate_code, ClassicForkKind::Invalid, nullptr, "truncated resource")) return 1;
  auto duplicate_noncode = bad;
  duplicate_noncode[74] = 'D';
  if (!check(duplicate_noncode, ClassicForkKind::NoCode, &resources) ||
      resources.size() != 2 || resources[0].id != 0 || resources[1].id != 0 ||
      resources[0].offset != 20 || resources[1].offset != 40) return 1;
  bad = b;
  b[74] = 'D';
  if (!check(b, ClassicForkKind::NoCode)) return 1;
  put32(bad, 36, 1000);
  if (!check(bad, ClassicForkKind::Invalid)) return 1;
  std::vector<unsigned char> wind(23);
  put16(wind, 0, 0xffec); put16(wind, 2, 40);
  put16(wind, 4, 200); put16(wind, 6, 340);
  put16(wind, 8, 4);
  wind[10] = 1; wind[12] = 1;
  put32(wind, 14, 0x87654321);
  wind[18] = 3; wind[19] = 'a'; wind[20] = 'b'; wind[21] = 'c';
  wind[22] = 0x7f;
  ClassicWindowResource window;
  std::string err;
  if (!parse_classic_window_resource(wind, window, err) ||
      window.bounds != std::array<int16_t, 4>{-20, 40, 200, 340} ||
      window.procedure != 4 || !window.visible || !window.go_away ||
      window.refcon != -2023406815 ||
      window.title != std::vector<uint8_t>{'a', 'b', 'c'}) return 1;
  wind.resize(20);
  if (parse_classic_window_resource(wind, window, err) || err.empty() ||
      window.title != std::vector<uint8_t>{'a', 'b', 'c'}) return 1;
  wind.resize(18);
  if (parse_classic_window_resource(wind, window, err) || err.empty()) return 1;
  wind.resize(19);
  wind[10] = wind[12] = wind[18] = 0;
  if (!parse_classic_window_resource(wind, window, err) || !err.empty() ||
      window.visible || window.go_away || !window.title.empty()) return 1;
  // The positioning word follows the title, aligned to an even offset.
  wind.assign(24, 0);
  wind[18] = 3;
  put16(wind, 22, 0x280a);
  if (!parse_classic_window_resource(wind, window, err) || window.position != 0x280a ||
      classic_resource_position(std::vector<unsigned char>(23), 18) != 0) return 1;
  const std::array<int16_t, 4> screen{0, 0, 480, 640};
  auto placed = [&](uint16_t code, std::array<int16_t, 4> bounds, int title,
                    const std::array<int16_t, 4>* parent) {
    return classic_auto_position(code, bounds, screen, 20, title, parent)
        ? bounds : std::array<int16_t, 4>{-1, -1, -1, -1};
  };
  if (placed(0x280a, {5, 5, 105, 205}, 0, nullptr) != std::array<int16_t, 4>{200, 220, 300, 420} ||
      placed(0x300a, {5, 5, 105, 205}, 0, nullptr) != std::array<int16_t, 4>{140, 220, 240, 420} ||
      placed(0x280a, {5, 5, 105, 205}, 19, nullptr) != std::array<int16_t, 4>{209, 220, 309, 420} ||
      placed(0x0000, {5, 5, 105, 205}, 0, nullptr)[0] != -1 ||
      placed(0x380a, {5, 5, 105, 205}, 19, nullptr) != std::array<int16_t, 4>{49, 10, 149, 210} ||
      placed(0x280a, {0, 0, 600, 800}, 0, nullptr) != std::array<int16_t, 4>{20, 0, 620, 800}) return 1;
  const std::array<int16_t, 4> parent{100, 100, 300, 500};
  if (placed(0xa80a, {5, 5, 105, 205}, 0, &parent) != std::array<int16_t, 4>{150, 200, 250, 400} ||
      placed(0xa80a, {5, 5, 105, 205}, 0, nullptr) != std::array<int16_t, 4>{200, 220, 300, 420})
    return 1;
  return 0;
}
