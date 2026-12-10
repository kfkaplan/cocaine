#pragma once

#include <string>
#include <vector>

// True when the data fork's PEF application starts at a nonzero offset given by
// the resource fork's 'cfrg' resource (such as a Director projector).
bool classix_has_embedded_pef(const std::string& path);
bool classix_resolve_classic_pef(const std::string& path, const std::string& sysroot,
                                 std::vector<std::string>& libraries, std::string& error);
bool classix_run_classic_pef(const std::string& path, const std::string& sysroot, int argc,
                             const char** argv, const char** envp, int& status,
                             std::string& error);
