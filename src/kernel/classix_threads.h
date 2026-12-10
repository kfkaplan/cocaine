#pragma once

// Classic Mac OS Thread Manager ("ThreadsLib") for the Classix PEF runtime.
// Cooperative threads are PowerPC contexts that the native yield and
// state-change calls swap in and out of the interpreter's register file.

#include "Allocator.h"
#include "Managers.h"
#include "SymbolType.h"

void* classix_threads_load(Common::Allocator* allocator, OSEnvironment::Managers* managers);
SymbolType classix_threads_lookup(void* globals, const char* name, void** symbol);
void classix_threads_unload(void* globals);
extern const char* classix_threads_symbols[];
