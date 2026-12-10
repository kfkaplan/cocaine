#pragma once

// CFM libraries that classic applications import but this runtime has no
// device behind: QuickTime (no movie can be opened) and the Display Manager
// (no extra display modes). Each export answers as the real library does on a
// Mac without that capability, so the application can carry on without it.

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
