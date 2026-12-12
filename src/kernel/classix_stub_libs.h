#pragma once

// CFM libraries that classic applications import but this runtime has no
// device behind, such as QuickTime (no movie can be opened). Each export
// answers as a Mac without that capability would.

#include <string>

#include "Allocator.h"
#include "Managers.h"
#include "SymbolType.h"

// Returns the library's descriptor, or null for a name that is not provided.
struct ClassixStubLibrary;
const ClassixStubLibrary* classix_stub_library(const std::string& name);

void* classix_stub_library_load(const ClassixStubLibrary* library, Common::Allocator* allocator);
SymbolType classix_stub_library_lookup(void* globals, const char* name, void** symbol);
void classix_stub_library_unload(void* globals);
// Null-terminated export names of a stub library.
const char** classix_stub_library_symbols(const ClassixStubLibrary* library);
