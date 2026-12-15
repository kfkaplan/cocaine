# ClassixPPCDependencies patches; included in Classix execution order.
# Classix dependency setup and PPC VM/PEF compatibility patches.
  add_library(classic-sound-input STATIC src/kernel/classic_sound_input.cpp
    src/audio/classic_sound_input.mm)
  target_include_directories(classic-sound-input PUBLIC src)
  set_source_files_properties(src/audio/classic_sound_input.mm
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(classic-sound-input PUBLIC "-framework AudioToolbox"
    "-framework CoreAudio" "-framework AVFoundation" "-framework Cocoa")
  target_link_libraries(cocaine PRIVATE classic-sound-input)
  target_link_options(cocaine PRIVATE
    "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_SOURCE_DIR}/src/audio/microphone-info.plist")
  set_property(TARGET cocaine APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/audio/microphone-info.plist")
  enable_language(C)
  include(FetchContent)
  FetchContent_Declare(classix
    GIT_REPOSITORY https://github.com/fay59/classix.git
    GIT_TAG f7deead2244177468380127de1fca8df23dbacfe)
  FetchContent_MakeAvailable(classix)
  set(classix_pef_relocator
    "${classix_SOURCE_DIR}/ClassixCore/CFM/PEFRelocator.cpp")
  file(READ "${classix_pef_relocator}" classix_pef_relocator_text)
  classix_replace(
    "#include <cassert>"
    "#include <cassert>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>"
    classix_pef_relocator_text "${classix_pef_relocator_text}")
  if(NOT classix_pef_relocator_text MATCHES "Classix Sound: PEF import")
    classix_replace(
      "auto symbol = cfm.ResolveSymbol(symbolHeader.LibraryName, symbolHeader.Name);"
      [=[auto symbol = cfm.ResolveSymbol(symbolHeader.LibraryName, symbolHeader.Name);
		const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
		if ((!trace || std::strcmp(trace, "0") != 0) &&
			(symbolHeader.Name.find("Snd") != std::string::npos ||
			 symbolHeader.Name.find("Sound") != std::string::npos ||
			 symbolHeader.Name.find("Audio") != std::string::npos ||
			 symbolHeader.Name.find("MIDI") != std::string::npos ||
			 symbolHeader.Name.find("Channel") != std::string::npos ||
			 symbolHeader.Name.find("Beep") != std::string::npos ||
			 symbolHeader.Name.find("SPB") != std::string::npos))
			std::fprintf(stderr, "Classix Sound: PEF import %s::%s\n",
				symbolHeader.LibraryName.c_str(), symbolHeader.Name.c_str());]=]
      classix_pef_relocator_text "${classix_pef_relocator_text}")
  endif()
  string(FIND "${classix_pef_relocator_text}"
    "symbolHeader.Name.find(\"MIDI\")" classix_pef_midi_trace_position)
  if(classix_pef_midi_trace_position EQUAL -1)
    classix_replace(
      "symbolHeader.Name.find(\"Audio\") != std::string::npos ||"
      "symbolHeader.Name.find(\"Audio\") != std::string::npos ||\n\t\t\tsymbolHeader.Name.find(\"MIDI\") != std::string::npos ||"
      classix_pef_relocator_text "${classix_pef_relocator_text}")
  endif()
  string(FIND "${classix_pef_relocator_text}"
    "symbolHeader.Name.find(\"MIDI\")" classix_pef_midi_trace_position)
  if(classix_pef_midi_trace_position EQUAL -1)
    message(FATAL_ERROR "Could not extend Classix PEF import tracing to MIDI")
  endif()
  if(NOT classix_pef_relocator_text MATCHES "Classix Sound: PEF import")
    message(FATAL_ERROR "Could not patch Classix Sound Manager PEF import tracing")
  endif()
  # Weak libraries and weak symbols resolve to zero only when they are absent.
  if(NOT classix_pef_relocator_text MATCHES "cocaineWeakLibrary")
    classix_replace(
      "#include \"PEFRelocator.h\""
      "#include \"PEFRelocator.h\"\n#include \"LibraryResolutionException.h\"\n#include \"SymbolResolutionException.h\""
      classix_pef_relocator_text "${classix_pef_relocator_text}")
    set(classix_weak_import_old [=[bool weakImport = !symbolHeader.IsStronglyLinked;
		if (!weakImport)
		{
			for (auto library = loaderSection.LibrariesBegin(); library != loaderSection.LibrariesEnd(); library++)
			{
				if (library->Name == symbolHeader.LibraryName)
				{
					weakImport = (library->Header->Options & 0x40) != 0;
					break;
				}
			}
		}
		ResolvedSymbol symbol = ResolvedSymbol::Invalid;
		try
		{
			symbol = cfm.ResolveSymbol(symbolHeader.LibraryName, symbolHeader.Name);
		}
		catch (LibraryResolutionException&)
		{
			if (!weakImport) throw;
		}
		catch (SymbolResolutionException&)
		{
			if (!weakImport) throw;
		}]=])
    set(classix_weak_import_new [=[bool cocaineWeakLibrary = false;
		for (auto library = loaderSection.LibrariesBegin(); library != loaderSection.LibrariesEnd(); ++library)
			if (library->Name == symbolHeader.LibraryName)
			{
				cocaineWeakLibrary = (library->Header->Options & 0x40) != 0;
				break;
			}
		ResolvedSymbol symbol = ResolvedSymbol::Invalid;
		if (!cfm.LoadContainer(symbolHeader.LibraryName))
		{
			if (!cocaineWeakLibrary)
				throw LibraryResolutionException(symbolHeader.LibraryName);
		}
		else
		{
			try
			{
				symbol = cfm.ResolveSymbol(symbolHeader.LibraryName, symbolHeader.Name);
			}
			catch (const SymbolResolutionException&)
			{
				if (symbolHeader.IsStronglyLinked) throw;
			}
		}]=])
    if(classix_pef_relocator_text MATCHES "bool weakImport = !symbolHeader.IsStronglyLinked")
      classix_replace("${classix_weak_import_old}" "${classix_weak_import_new}"
        classix_pef_relocator_text "${classix_pef_relocator_text}")
    else()
      classix_replace(
        "auto symbol = cfm.ResolveSymbol(symbolHeader.LibraryName, symbolHeader.Name);"
        "${classix_weak_import_new}" classix_pef_relocator_text "${classix_pef_relocator_text}")
    endif()
    if(classix_pef_relocator_text MATCHES "if \\(!weakImport\\)")
      classix_replace("if (!weakImport)\n\t\t\t\tthrow std::logic_error"
        "if (!cocaineWeakLibrary && symbolHeader.IsStronglyLinked)\n\t\t\t\tthrow std::logic_error"
        classix_pef_relocator_text "${classix_pef_relocator_text}")
    endif()
    classix_replace(
      [=[		if (symbol.Universe == SymbolUniverse::LostInTimeAndSpace)
			throw std::logic_error("cannot perform fixup: symbol not found");]=]
      [=[		if (symbol.Universe == SymbolUniverse::LostInTimeAndSpace)
		{
			if (!cocaineWeakLibrary && symbolHeader.IsStronglyLinked)
				throw std::logic_error("cannot perform fixup: symbol not found");
			// An unresolved weak import becomes kUnresolvedCFragSymbolAddress (0).
			Common::UInt32 nullValue;
			nullValue = 0;
			memcpy(&data[relocAddress], &nullValue, sizeof nullValue);
			relocAddress += 4;
			return;
		}]=]
      classix_pef_relocator_text "${classix_pef_relocator_text}")
    if(NOT classix_pef_relocator_text MATCHES "cocaineWeakLibrary" OR
       NOT classix_pef_relocator_text MATCHES "kUnresolvedCFragSymbolAddress")
      message(FATAL_ERROR "Could not patch Classix weak library imports in the relocator")
    endif()
  endif()
  file(WRITE "${classix_pef_relocator}" "${classix_pef_relocator_text}")
  set(classix_pef_symbol_resolver
    "${classix_SOURCE_DIR}/ClassixCore/CFM/PEFSymbolResolver.cpp")
  file(READ "${classix_pef_symbol_resolver}" classix_pef_symbol_resolver_text)
  if(NOT classix_pef_symbol_resolver_text MATCHES "weak library")
    classix_replace(
      [=[			bool loaded = cfm.LoadContainer(iter->Name);
			if (!loaded)
				throw LibraryResolutionException(iter->Name);]=]
      [=[			bool loaded = cfm.LoadContainer(iter->Name);
			if (!loaded)
			{
				// A weak library (import option 0x40) may be missing; its
				// imports each resolve to kUnresolvedCFragSymbolAddress.
				if (iter->Header->Options & 0x40)
				{
					std::cerr << "Skipping missing weak library " << iter->Name << std::endl;
					continue;
				}
				throw LibraryResolutionException(iter->Name);
			}]=]
      classix_pef_symbol_resolver_text "${classix_pef_symbol_resolver_text}")
    if(NOT classix_pef_symbol_resolver_text MATCHES "weak library")
      message(FATAL_ERROR "Could not patch Classix weak library imports in the resolver")
    endif()
    file(WRITE "${classix_pef_symbol_resolver}" "${classix_pef_symbol_resolver_text}")
  endif()
  set(classix_allocator_header
    "${classix_SOURCE_DIR}/ClassixCore/Common/Allocator.h")
  file(READ "${classix_allocator_header}" classix_allocator_text)
  if(NOT classix_allocator_text MATCHES "virtual uint8_t\\* AllocateClassicHeap")
    classix_replace(
      "virtual uint8_t* Allocate(const AllocationDetails& details, size_t size) = 0;"
      "virtual uint8_t* Allocate(const AllocationDetails& details, size_t size) = 0;\n\t\tvirtual uint8_t* AllocateClassicHeap(const std::string& name, size_t size)\n\t\t{\n\t\t\treturn Allocate(AllocationDetails(name, size), size);\n\t\t}"
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "virtual uint8_t\\* AllocateClassicHeap")
      message(FATAL_ERROR "Could not add Classix heap allocation entry point")
    endif()
  endif()
  if(NOT classix_allocator_text MATCHES "virtual bool ReadGuestMemory")
    classix_replace(
      "virtual uint32_t GetAllocationOffset(uint32_t address) const = 0;"
      "virtual uint32_t GetAllocationOffset(uint32_t address) const = 0;\n\t\tvirtual bool ReadGuestMemory(uint32_t address, void* destination, size_t size) const\n\t\t{\n\t\t\tif (address == 0 || (size != 0 && destination == nullptr)) return false;\n\t\t\tconst auto details = GetDetails(address);\n\t\t\tif (!details) return false;\n\t\t\tconst size_t offset = GetAllocationOffset(address);\n\t\t\tif (offset > details->Size() || size > details->Size() - offset) return false;\n\t\t\tconst auto* source = static_cast<const uint8_t*>(IntPtrToPointer(address));\n\t\t\tauto* output = static_cast<uint8_t*>(destination);\n\t\t\tfor (size_t index = 0; index < size; ++index) output[index] = source[index];\n\t\t\treturn true;\n\t\t}"
      classix_allocator_text "${classix_allocator_text}")
  endif()
  if(NOT classix_allocator_text MATCHES "virtual bool IsGuestMemoryAccessible")
    classix_replace(
      "virtual bool ReadGuestMemory(uint32_t address, void* destination, size_t size) const"
      [=[virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const
		{
			if (address == 0) return false;
			const auto details = GetDetails(address);
			if (!details) return false;
			const size_t offset = GetAllocationOffset(address);
			return offset <= details->Size() && size <= details->Size() - offset;
		}
		virtual bool ReadGuestMemory(uint32_t address, void* destination, size_t size) const]=]
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "virtual bool IsGuestMemoryAccessible")
      message(FATAL_ERROR "Could not patch Classix guest memory accessibility")
    endif()
  endif()
  if(NOT classix_allocator_text MATCHES "virtual void\\* GetInstructionReadPointer")
    classix_replace(
      "virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const"
      [=[virtual void* GetInstructionReadPointer(uint32_t address, size_t size) const
		{
			AccessViolationException::Check(*this, address, size);
			return IntPtrToPointer(address);
		}
		virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const]=]
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "virtual void\\* GetInstructionReadPointer")
      message(FATAL_ERROR "Could not patch Classix instruction memory reads")
    endif()
  endif()
  # Stores (and the interpreter's other blessed accesses) through one call
  # an allocator can answer quickly; by default exactly Bless's check.
  if(NOT classix_allocator_text MATCHES "virtual void\\* GetInstructionWritePointer")
    classix_replace(
      "virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const"
      [=[virtual void* GetInstructionWritePointer(uint32_t address, size_t size) const
		{
			AccessViolationException::Check(*this, address, size);
			return IntPtrToPointer(address);
		}
		virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const]=]
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "virtual void\\* GetInstructionWritePointer")
      message(FATAL_ERROR "Could not patch Classix instruction memory writes")
    endif()
  endif()
  if(NOT classix_allocator_text MATCHES "virtual uint32_t LargestClassixHandlePayload")
    classix_replace(
      "virtual uint32_t GetAllocationOffset(uint32_t address) const = 0;"
      "virtual uint32_t GetAllocationOffset(uint32_t address) const = 0;\n\t\tvirtual uint32_t LargestClassixHandlePayload() const { return 0; }"
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "virtual uint32_t LargestClassixHandlePayload")
      message(FATAL_ERROR "Could not patch Classix allocation capacity query")
    endif()
  endif()
  if(NOT classix_allocator_text MATCHES "virtual bool WriteGuestMemory")
    classix_replace(
      "virtual uint32_t LargestClassixHandlePayload() const { return 0; }"
      [=[virtual uint32_t LargestClassixHandlePayload() const { return 0; }
		virtual bool WriteGuestMemory(uint32_t address, const void* source, size_t size) const
		{
			if ((size && !source) || !IsGuestMemoryAccessible(address, size)) return false;
			auto* destination = static_cast<uint8_t*>(IntPtrToPointer(address));
			const auto* bytes = static_cast<const uint8_t*>(source);
			for (size_t index = 0; index < size; ++index) destination[index] = bytes[index];
			return true;
		}]=]
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "virtual bool WriteGuestMemory")
      message(FATAL_ERROR "Could not patch Classix guest memory writes")
    endif()
  endif()
  if(NOT classix_allocator_text MATCHES "PollGuestCallbacks")
    classix_replace(
      "virtual uint32_t LargestClassixHandlePayload() const { return 0; }"
      [=[using GuestCallbackPoll = void (*)(void*, void*);
		virtual void SetGuestCallbackPoll(void*, GuestCallbackPoll) {}
		virtual void PollGuestCallbacks(void*) {}
		virtual uint32_t LargestClassixHandlePayload() const { return 0; }]=]
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "PollGuestCallbacks")
      message(FATAL_ERROR "Could not patch Classix guest callback polling")
    endif()
  endif()
  if(NOT classix_allocator_text MATCHES "GuestNativeDepth")
    classix_replace(
      "virtual void PollGuestCallbacks(void*) {}"
      "virtual void PollGuestCallbacks(void*) {}\n\t\tvirtual void EnterGuestNative() {}\n\t\tvirtual void LeaveGuestNative() {}\n\t\tvirtual unsigned GuestNativeDepth() const { return 0; }"
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "GuestNativeDepth")
      message(FATAL_ERROR "Could not patch Classix native call depth")
    endif()
  endif()
  # The interpreter's loads and stores pass a cache the interpreter owns
  # (one per Interpreter, so no thread_local lookups): an allocator may
  # remember there which ranges a check passed for. The interpreter trusts
  # an entry inline while its generations are the ones it read at the start
  # of the run of straight-line code (RefreshInstructionAccessCache); within
  # one nothing on that thread frees or remaps memory.
  if(NOT classix_allocator_text MATCHES "InstructionAccessCache")
    classix_replace(
      "#pragma mark -\n\t// we're not using C++ allocators"
      [=[struct InstructionAccessCache
	{
		struct Entry
		{
			const void* owner = nullptr;
			uint64_t generation = 0, memoryGeneration = 0;
			uint32_t lo = 0;
			uint64_t hi = 0;
		};
		static constexpr unsigned Slots = 4;
		Entry read[Slots], write[Slots];
		// Host address of guest 0 while the generations below are current; null
		// outside a run of straight-line code, where every access asks.
		uint8_t* base = nullptr;
		uint64_t generation = 0, memoryGeneration = 0;
		
		void* PassedRead(uint32_t address, size_t size) const
		{
			const Entry& e = read[(address >> 12) & (Slots - 1)];
			if (base != nullptr && e.generation == generation &&
				e.memoryGeneration == memoryGeneration && address >= e.lo &&
				uint64_t(address) + size <= e.hi)
				return base + address;
			return nullptr;
		}
		void* PassedWrite(uint32_t address, size_t size) const
		{
			// Stores are checked against allocations only, not mappings.
			const Entry& e = write[(address >> 12) & (Slots - 1)];
			if (base != nullptr && e.generation == generation && address >= e.lo &&
				uint64_t(address) + size <= e.hi)
				return base + address;
			return nullptr;
		}
	};

#pragma mark -
	// we're not using C++ allocators]=]
      classix_allocator_text "${classix_allocator_text}")
    classix_replace(
      "virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const"
      [=[virtual void* GetInstructionReadPointer(uint32_t address, size_t size, InstructionAccessCache&) const
		{
			return GetInstructionReadPointer(address, size);
		}
		virtual void* GetInstructionWritePointer(uint32_t address, size_t size, InstructionAccessCache&) const
		{
			return GetInstructionWritePointer(address, size);
		}
		virtual void RefreshInstructionAccessCache(InstructionAccessCache& cache) const
		{
			cache.base = nullptr;
		}
		virtual bool IsGuestMemoryAccessible(uint32_t address, size_t size) const]=]
      classix_allocator_text "${classix_allocator_text}")
    if(NOT classix_allocator_text MATCHES "InstructionAccessCache&\\) const")
      message(FATAL_ERROR "Could not patch Classix instruction access caches")
    endif()
  endif()
  file(WRITE "${classix_allocator_header}" "${classix_allocator_text}")
  FetchContent_Declare(musashi
    GIT_REPOSITORY https://github.com/kstenerud/Musashi.git
    GIT_TAG 313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd)
  FetchContent_MakeAvailable(musashi)
