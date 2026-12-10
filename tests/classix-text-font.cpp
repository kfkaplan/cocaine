#include "kernel/classix_text_font.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
  char root[] = "/tmp/classix-font-test-XXXXXX";
  if (!mkdtemp(root) || setenv("COCAINE_SYSROOT", root, 1) != 0) return 1;
  const std::filesystem::path directory =
      std::filesystem::path(root) / ".cocaine/classix/fonts";
  std::filesystem::create_directories(directory);
  const auto catalog = directory / "families.tsv";
  {
    std::ofstream out(catalog);
    if (argc > 1 && std::string(argv[1]) == "invalid")
      out << "not-an-id\tFixture Family\tHelvetica\n";
    else
      out << "25000\tFixture Family\tHelvetica\n"
             "25001\tMissing Family\tMissing-Example-Font\n";
    if (!out) return 2;
  }
  bool passed = false;
  if (argc > 1) {
    try {
      (void)classix_text_font_id("Fixture Family");
    } catch (const std::runtime_error&) {
      passed = true;
    }
  } else {
    passed = classix_text_font_id("fIxTuRe FaMiLy") == 25000 &&
        classix_text_font_id("Helvetica") == 21 &&
        classix_text_font_id("not present") == 0 &&
        std::string(classix_text_font_name(25000)) == "Helvetica" &&
        std::string(classix_text_font_name(25001)) == "Geneva";
  }
  std::filesystem::remove(catalog);
  std::filesystem::remove(directory);
  std::filesystem::remove(directory.parent_path());
  std::filesystem::remove(directory.parent_path().parent_path());
  std::filesystem::remove(root);
  if (!passed) std::fprintf(stderr, "Classic font catalog test failed\n");
  return passed ? 0 : 3;
}
