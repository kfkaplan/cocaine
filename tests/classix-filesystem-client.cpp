#include "kernel/classix_filesystem_client.h"

#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  if (argc != 3) return 1;
  char path[] = "/tmp/cocaine-classix-fs-XXXXXX";
  const int file = mkstemp(path);
  if (file < 0) return 1;
  const bool written = write(file, "bridge", 6) == 6;
  const std::string moved = std::string(path) + "-moved";
  if (!written || rename(path, moved.c_str()) != 0) {
    close(file); unlink(path); return 1;
  }
  const int replacement = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
  if (replacement < 0 || write(replacement, "wrong!", 6) != 6) {
    if (replacement >= 0) close(replacement);
    close(file); unlink(path); unlink(moved.c_str()); return 1;
  }
  close(replacement);
  const std::string directory = std::string(path) + "-directory";
  if (mkdir(directory.c_str(), 0700) != 0) {
    close(file); unlink(path); unlink(moved.c_str()); return 1;
  }
  const int dir = open(directory.c_str(), O_RDONLY | O_DIRECTORY);
  const int child = dir < 0 ? -1 : openat(dir, "entry", O_CREAT | O_EXCL | O_WRONLY, 0600);
  if (child < 0) {
    if (dir >= 0) close(dir);
    rmdir(directory.c_str()); close(file); unlink(path); unlink(moved.c_str()); return 1;
  }
  close(child);
  bool ok = false;
  try {
    ClassixFilesystemClient client(argv[1], argv[2]);
    std::vector<uint8_t> output;
    std::vector<std::string> names;
    DIR* stream = fdopendir(dup(dir));
    if (!stream || !readdir(stream)) throw std::runtime_error("cannot advance directory fixture");
    closedir(stream);
    const off_t directory_mark = lseek(dir, 0, SEEK_CUR);
    if (directory_mark < 0) throw std::runtime_error("cannot read directory mark");
    const int16_t list_error = client.list_directory(dir, names, 2);
    if (list_error || names != std::vector<std::string>{"entry"}) {
      std::fprintf(stderr, "directory enumeration error %d, entries %zu\n", list_error, names.size());
      throw std::runtime_error("directory enumeration failed");
    }
    if (lseek(dir, 0, SEEK_CUR) != directory_mark)
      throw std::runtime_error("directory enumeration changed descriptor mark");
    names.clear();
    if (client.list_directory(dir, names, 0) != -108)
      throw std::runtime_error("directory enumeration limit failed");
    int16_t error = client.open_descriptor(file, false, 1, output);
    if (error || output.size() != 2) throw std::runtime_error("FSOpenFork failed");
    const auto reference = output;
    std::vector<uint8_t> direct;
    if (lseek(file, 2, SEEK_SET) != 2 || client.read_descriptor(file, 1, 3, direct) ||
        direct != std::vector<uint8_t>({'r', 'i', 'd'}) || lseek(file, 0, SEEK_CUR) != 2)
      throw std::runtime_error("descriptor read or position preservation failed");
    std::vector<uint8_t> read = reference;
    read.insert(read.end(), 8, 0);
    read.insert(read.end(), {0, 0, 0, 6});
    error = client.request('R', read, output);
    if (error || output.size() != 10 || output[3] != 6 ||
        std::memcmp(output.data() + 4, "bridge", 6))
      throw std::runtime_error("FSReadFork failed");
    error = client.request('C', reference, output);
    if (error || !output.empty()) throw std::runtime_error("FSCloseFork failed");
    uint8_t finder[32] = {};
    std::memcpy(finder, "TESTcoke", 8);
    if (fsetxattr(file, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0) != 0)
      throw std::runtime_error("Cannot set Finder info fixture");
    error = client.finder_info(file, output);
    if (error || output.size() != sizeof(finder) ||
        std::memcmp(output.data(), finder, sizeof(finder)))
      throw std::runtime_error("Finder info read failed");
    std::vector<uint8_t> new_finder(finder, finder + 16);
    std::memcpy(new_finder.data(), "NEW!coke", 8);
    if (client.set_finder_info(file, std::vector<uint8_t>(15)) != -50 ||
        client.set_finder_info(file, new_finder))
      throw std::runtime_error("Finder info update failed");
    if (fgetxattr(file, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0) != sizeof(finder) ||
        std::memcmp(finder, new_finder.data(), 16) ||
        getxattr(path, "com.apple.FinderInfo", nullptr, 0, 0, 0) >= 0)
      throw std::runtime_error("Finder info update did not follow the original descriptor");
    error = client.open_descriptor(file, true, 1, output);
    if (error != -39) throw std::runtime_error("missing resource fork was accepted");
    const char resource[] = "resource";
    if (fsetxattr(file, "com.apple.ResourceFork", resource, sizeof(resource), 0, 0) != 0)
      throw std::runtime_error("Cannot set resource fork fixture");
    error = client.open_descriptor(file, true, 1, output);
    if (error || output.size() != 2) throw std::runtime_error("resource open failed");
    const auto resource_reference = output;
    std::vector<uint8_t> resource_read = resource_reference;
    resource_read.insert(resource_read.end(), 8, 0);
    resource_read.insert(resource_read.end(), {0, 0, 0, sizeof(resource)});
    error = client.request('R', resource_read, output);
    if (error || output.size() != 4 + sizeof(resource) ||
        std::memcmp(output.data() + 4, resource, sizeof(resource)))
      throw std::runtime_error("resource read failed");
    resource_read[9] = 2;
    resource_read[13] = 3;
    error = client.request('R', resource_read, output);
    if (error || output.size() != 7 || std::memcmp(output.data() + 4, "sou", 3))
      throw std::runtime_error("resource partial read failed");
    resource_read[9] = sizeof(resource) - 1;
    error = client.request('R', resource_read, output);
    if (error != -39 || output.size() != 5 || output[3] != 1 || output[4] != 0)
      throw std::runtime_error("resource end-of-file read failed");
    std::vector<uint8_t> resource_write = resource_reference;
    resource_write.insert(resource_write.end(), 8, 0);
    resource_write.insert(resource_write.end(), {0, 0, 0, 1, 'x'});
    error = client.request('W', resource_write, output);
    if (error != -61) throw std::runtime_error("read-only resource write was accepted");
    std::vector<uint8_t> resource_resize = resource_reference;
    resource_resize.insert(resource_resize.end(), 8, 0);
    error = client.request('T', resource_resize, output);
    if (error != -61) throw std::runtime_error("read-only resource resize was accepted");
    error = client.request('G', resource_reference, output);
    if (error || output.size() != 8 || output[7] != sizeof(resource))
      throw std::runtime_error("resource size failed");
    if (client.request('C', resource_reference, output))
      throw std::runtime_error("resource close failed");
    const std::vector<uint8_t> updated(150000, 0x5a);
    if (client.write_resource(file, updated))
      throw std::runtime_error("resource update failed");
    std::vector<uint8_t> observed(updated.size());
    if (fgetxattr(file, "com.apple.ResourceFork", observed.data(), observed.size(), 0, 0) !=
            static_cast<ssize_t>(observed.size()) || observed != updated)
      throw std::runtime_error("resource update did not reach the original file");
    const auto field = [&](size_t offset, size_t size) {
      uint64_t value = 0;
      for (size_t i = 0; i < size; ++i) value = value << 8 | output[offset + i];
      return value;
    };
    // The file was renamed and its old name reused: metadata must follow the descriptor.
    error = client.catalog_info(file, output);
    if (error || output.size() != 46 || (field(0, 2) & 0x10) || !field(2, 4) || !field(6, 4) ||
        field(14, 8) != 6 || field(30, 8) != updated.size())
      throw std::runtime_error("Leopard catalog information for a file failed");
    error = client.catalog_info(dir, output);
    if (error || output.size() != 46 || !(field(0, 2) & 0x10))
      throw std::runtime_error("Leopard catalog information for a directory failed");
    error = client.new_alias(file, -1, output);
    if (error || output.size() < 150)
      throw std::runtime_error("Leopard alias creation failed");
    const auto alias = output;
    error = client.resolve_alias(-1, alias, output);
    if (error || output.size() < 19)
      throw std::runtime_error("Leopard alias resolution failed");
    const size_t path_length = size_t(output[1]) << 8 | output[2];
    char actual[PATH_MAX];
    if (!realpath(moved.c_str(), actual))
      throw std::runtime_error("cannot resolve alias fixture path");
    if (path_length > output.size() - 19 ||
        std::string(output.begin() + 19, output.begin() + 19 + path_length) != actual)
      throw std::runtime_error("Leopard alias resolved to the wrong file");
    error = client.new_alias(file, dir, output);
    if (error || client.resolve_alias(dir, output, direct))
      throw std::runtime_error("Leopard relative alias failed");
    if (client.resolve_alias(-1, std::vector<uint8_t>(150, 0), output) != -50)
      throw std::runtime_error("invalid alias was accepted");
    const int read_only = open(moved.c_str(), O_RDONLY);
    if (read_only < 0) throw std::runtime_error("cannot open read-only fixture");
    const int16_t denied = client.write_resource(read_only, std::vector<uint8_t>{'x'});
    const int16_t denied_finder = client.set_finder_info(read_only, new_finder);
    close(read_only);
    if (denied != -54 || denied_finder != -54)
      throw std::runtime_error("read-only metadata or resource update was accepted");
    if (fgetxattr(file, "com.apple.ResourceFork", observed.data(), observed.size(), 0, 0) !=
            static_cast<ssize_t>(observed.size()) || observed != updated)
      throw std::runtime_error("denied resource update changed the fork");
    const std::string hard_link = moved + "-link";
    if (link(moved.c_str(), hard_link.c_str()) != 0)
      throw std::runtime_error("cannot create hard-link fixture");
    const int16_t linked = client.write_resource(file, std::vector<uint8_t>{'x'});
    const int16_t linked_finder = client.set_finder_info(file, new_finder);
    unlink(hard_link.c_str());
    if (linked != -54 || linked_finder != -54)
      throw std::runtime_error("hard-linked metadata or resource update was accepted");
    ok = true;
  } catch (const std::exception& exception) {
    std::fprintf(stderr, "Classix filesystem client: %s\n", exception.what());
  }
  close(file);
  unlinkat(dir, "entry", 0);
  close(dir);
  rmdir(directory.c_str());
  unlink(path);
  unlink(moved.c_str());
  return ok ? 0 : 1;
}
