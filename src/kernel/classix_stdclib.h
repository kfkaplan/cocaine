#pragma once

// A 64-bit-clean "StdCLib" for the Classix PEF runtime: the C library classic
// Mac OS applications import (strings, ctype, stdlib, printf formatting,
// setjmp/longjmp and the Metrowerks start-up hooks `exit` and `atexit` use).

#include "Allocator.h"
#include "Managers.h"
#include "SymbolType.h"

void* classix_stdclib_load(Common::Allocator* allocator, OSEnvironment::Managers* managers);
SymbolType classix_stdclib_lookup(void* globals, const char* name, void** symbol);
void classix_stdclib_unload(void* globals);
extern const char* classix_stdclib_code_symbols[];
extern const char* classix_stdclib_data_symbols[];
