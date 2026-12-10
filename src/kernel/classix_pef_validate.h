#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

bool classix_validate_memory_pef(const uint8_t* data, size_t size,
                                std::vector<std::string>& libraries, std::string& error);
