#include "kernel/classix_allocator.h"
#include "kernel/classix_window_record.h"
#include "InterfaceLib.h"
#include "kernel/classix_menu_visibility.h"

#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <string>

int main(int argc, char** argv)
{
	if (argc != 2)
		return 1;
	void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!library) {
		std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
		return 1;
	}
	using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
	using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
	using Unload = void (*)(InterfaceLib::Globals*);
	const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
	const auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetWRefCon"));
	const auto set = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetWRefCon"));
	const auto initWindows = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InitWindows"));
	const auto calcVisBehind = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CalcVisBehind"));
	const auto getHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMGetMBarHeight"));
	const auto setHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMSetMBarHeight"));
	const auto menuHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetMBarHeight"));
	const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
	if (!load || !get || !set || !initWindows || !calcVisBehind || !getHeight || !setHeight ||
			!menuHeight || !unload) {
		std::fprintf(stderr, "InterfaceLib is missing a window entry point\n");
		return 1;
	}
	GuestMemory memory;
	std::string error;
	if (!memory.init(true, error)) {
		std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
		return 1;
	}
	ClassixGuestAllocator allocator(memory);
	OSEnvironment::NativeThreadManager threads;
	OSEnvironment::Managers managers(allocator, threads);
	InterfaceLib::Globals* globals = load(&allocator, &managers);
	int menuUpdates = 0;
	bool lastHidden = false;
	auto publishMenu = [&](bool hidden) { ++menuUpdates; lastHidden = hidden; };
	classix_update_menu_visibility(globals, publishMenu);
	if (menuUpdates) return 22;
	PPCVM::MachineState noWindows{};
	noWindows.r3 = 0;
	noWindows.r4 = 0xfffffffe;
	calcVisBehind(globals, &noWindows);
	if (noWindows.r3 != 0 || noWindows.r4 != 0xfffffffe)
		return 18;
	noWindows.r3 = 1;
	try {
		calcVisBehind(globals, &noWindows);
		return 19;
	} catch (const std::invalid_argument&) {
	}
	PPCVM::MachineState heightState{};
	heightState.r3 = 0x12345678;
	initWindows(globals, &heightState);
	if (heightState.r3 != 0x12345678 || memory.r16(0x0baa) != 20)
		return 14;
	getHeight(globals, &heightState);
	if (heightState.r3 != 20)
		return 15;
	heightState.r3 = 37;
	setHeight(globals, &heightState);
	menuHeight(globals, &heightState);
	if (heightState.r3 != 37 || memory.r16(0x0baa) != 37)
		return 16;
	memory.w16(0x0baa, 0xfffe);
	getHeight(globals, &heightState);
	if (heightState.r3 != 0xfffffffe)
		return 17;
	memory.w16(0x0baa, 0);
	classix_update_menu_visibility(globals, publishMenu);
	classix_update_menu_visibility(globals, publishMenu);
	if (menuUpdates != 1 || !lastHidden) return 20;
	memory.w16(0x0baa, 20);
	classix_update_menu_visibility(globals, publishMenu);
	classix_update_menu_visibility(globals, publishMenu);
	if (menuUpdates != 2 || lastHidden) return 21;
	InterfaceLib::Rect bounds{};
	bounds.top = 12;
	bounds.left = 34;
	bounds.bottom = 212;
	bounds.right = 334;
	auto* record = classix_allocate_window_record(allocator, bounds, "test");
	const uint32_t recordAddress = allocator.ToIntPtr(record);
	Common::UInt32 stateHandle;
	std::memcpy(&stateHandle, reinterpret_cast<uint8_t*>(record) + 130, sizeof(stateHandle));
	Common::UInt32 stateData;
	if (!allocator.ReadGuestMemory(stateHandle.Get(), &stateData, sizeof(stateData)))
		return 12;
	InterfaceLib::Rect savedBounds[2];
	if (!allocator.ReadGuestMemory(stateData.Get(), savedBounds, sizeof(savedBounds)) ||
		std::memcmp(&savedBounds[0], &bounds, sizeof(bounds)) != 0 ||
		std::memcmp(&savedBounds[1], &bounds, sizeof(bounds)) != 0 ||
		stateHandle.Get() != recordAddress + 156 ||
		stateData.Get() != recordAddress + 160 ||
		!allocator.GetDetails(recordAddress + 175) ||
		allocator.GetDetails(recordAddress + 176))
		return 13;
	allocator.Deallocate(record);
	uint8_t* storage = static_cast<Common::Allocator&>(allocator)
		.Allocate("window records", 320);
	std::memset(storage, 0, 320);
	uint8_t* first = storage + 2;
	uint8_t* second = storage + 160;
	PPCVM::MachineState state{};
	state.r3 = allocator.ToIntPtr(first);
	state.r4 = 0x1234abcd;
	set(globals, &state);
	const uint8_t expected[] = {0x12, 0x34, 0xab, 0xcd};
	if (std::memcmp(first + 152, expected, sizeof(expected)) != 0)
		return 2;
	state.r3 = allocator.ToIntPtr(first);
	get(globals, &state);
	if (state.r3 != 0x1234abcd || first[151] != 0 || first[156] != 0)
		return 6;
	state.r3 = allocator.ToIntPtr(second);
	get(globals, &state);
	if (state.r3 != 0)
		return 3;
	const uint8_t guestValue[] = {0xfe, 0xdc, 0xba, 0x98};
	std::memcpy(first + 152, guestValue, sizeof(guestValue));
	state.r3 = allocator.ToIntPtr(first);
	get(globals, &state);
	if (state.r3 != 0xfedcba98)
		return 4;
	state.r3 = 0;
	try {
		get(globals, &state);
		return 5;
	} catch (const std::invalid_argument&) {
	}
	state.r3 = 0xfffffffe;
	try {
		set(globals, &state);
		return 7;
	} catch (const std::invalid_argument&) {
	}
	const uint32_t readOnly = memory.find_free(4096, 0x30000000, 0x40000000);
	if (!readOnly || !memory.map(readOnly, 4096, GuestMemory::kRead | GuestMemory::kWrite))
		return 8;
	std::memcpy(memory.host(readOnly + 152), guestValue, sizeof(guestValue));
	if (!memory.protect(readOnly, 4096, GuestMemory::kRead))
		return 9;
	state.r3 = readOnly;
	get(globals, &state);
	if (state.r3 != 0xfedcba98)
		return 10;
	state.r3 = readOnly;
	try {
		set(globals, &state);
		return 11;
	} catch (const std::invalid_argument&) {
	}
	memory.unmap(readOnly, 4096);
	unload(globals);
	allocator.Deallocate(storage);
	dlclose(library);
	return 0;
}
