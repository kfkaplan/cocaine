#include "kernel/classix_allocator.h"
#include "kernel/classix_window_record.h"
#include "kernel/classix_window_def.h"
#include "InterfaceLib.h"
#include "kernel/classix_menu_visibility.h"

#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>
#include <string>
#include <vector>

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
	using DisposeAux = void (*)(InterfaceLib::Globals*, uint32_t);
	using RegisterDef = void (*)(InterfaceLib::Globals*, uint32_t, uint16_t, bool, bool);
	using WindowRegions = bool (*)(InterfaceLib::Globals*, uint32_t, const InterfaceLib::Point&,
	                               classic_region::Region&, classic_region::Region&, std::string&);
	using SetTitle = void (*)(InterfaceLib::Globals*, uint32_t, const std::string&);
	using Unload = void (*)(InterfaceLib::Globals*);
	const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
	const auto get = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetWRefCon"));
	const auto set = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetWRefCon"));
	const auto getAux = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetAuxWin"));
	const auto setColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetWinColor"));
	const auto newHandle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewHandleClear"));
	const auto disposeHandle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeHandle"));
	const auto setResourceBit = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_HSetRBit"));
	const auto disposeAux = reinterpret_cast<DisposeAux>(dlsym(library, "classix_dispose_aux_window"));
	const auto registerDef = reinterpret_cast<RegisterDef>(dlsym(library, "classix_register_window_def"));
	const auto windowRegions = reinterpret_cast<WindowRegions>(dlsym(library, "classix_window_def_regions"));
	const auto setTitle = reinterpret_cast<SetTitle>(dlsym(library, "classix_set_window_title"));
	const auto disposeTitle = reinterpret_cast<DisposeAux>(dlsym(library, "classix_dispose_window_title"));
	const auto getHandleSize = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetHandleSize"));
	const auto selectWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SelectWindow"));
	const auto showWindow = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ShowWindow"));
	const auto initWindows = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InitWindows"));
	const auto calcVis = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CalcVis"));
	const auto calcVisBehind = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CalcVisBehind"));
	const auto getHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMGetMBarHeight"));
	const auto setHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMSetMBarHeight"));
	const auto menuHeight = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetMBarHeight"));
	const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
	if (!load || !get || !set || !getAux || !setColor || !newHandle || !disposeHandle || !setResourceBit || !disposeAux || !registerDef || !windowRegions || !setTitle || !disposeTitle || !getHandleSize || !selectWindow || !showWindow || !initWindows || !calcVis || !calcVisBehind || !getHeight || !setHeight ||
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
	std::vector<uint8_t> emptyCatalog(286);
	const auto put32 = [&](size_t offset, uint32_t value) {
		for (unsigned i = 0; i < 4; ++i) emptyCatalog[offset + i] = value >> (24 - 8 * i);
	};
	put32(0, 256); put32(4, 256); put32(12, 30);
	emptyCatalog[281] = 28;
	emptyCatalog[283] = 30;
	emptyCatalog[284] = emptyCatalog[285] = 0xff;
	managers.ResourceManager().LoadFileResources("classix-window-refcon-catalog", &emptyCatalog);
	InterfaceLib::Globals* globals = load(&allocator, &managers);
	PPCVM::MachineState nullWindow{};
	try {
		selectWindow(globals, &nullWindow);
		return 49;
	} catch (const std::invalid_argument&) {
	}
	for (const uint32_t invalidWindow : {0u, 0xfffffff0u}) {
		PPCVM::MachineState state{};
		state.r3 = invalidWindow;
		try {
			showWindow(globals, &state);
			return 50;
		} catch (const std::invalid_argument&) {
		}
	}
	PPCVM::MachineState initialWindows{};
	initWindows(globals, &initialWindows);
	if (!memory.r32(0xcd0)) return 35;
	auto& guestAllocator = static_cast<Common::Allocator&>(allocator);
	auto* auxOutput = guestAllocator.Allocate<Common::UInt32>("auxiliary window result");
	auto* colorPort = guestAllocator.Allocate<InterfaceLib::UGrafPort>("auxiliary window port");
	std::memset(colorPort, 0, sizeof(*colorPort));
	colorPort->color.portVersion = 0xc000;
	const uint32_t portAddress = allocator.ToIntPtr(colorPort);
	const uint32_t outputAddress = allocator.ToIntPtr(auxOutput);
	PPCVM::MachineState aux{};
	aux.r3 = portAddress;
	aux.r4 = outputAddress;
	getAux(globals, &aux);
	const uint32_t defaultAux = auxOutput->Get();
	const uint32_t defaultRecord = memory.r32(defaultAux);
	const uint32_t defaultTable = memory.r32(defaultRecord + 8);
	if (aux.r3 || !defaultAux || !defaultRecord || !defaultTable ||
	    memory.r32(defaultRecord + 4) || memory.r16(memory.r32(defaultTable) + 6) != 12)
		return 27;
	const uint32_t defaultData = memory.r32(defaultTable);
	for (uint32_t i = 0; i != 13; ++i)
		if (memory.r16(defaultData + 8 + i * 8) != i) return 36;
	if (memory.r16(defaultData + 8 + 9 * 8 + 2) != 0xcccc ||
	    memory.r16(defaultData + 8 + 11 * 8 + 6) != 0xffff ||
	    memory.r16(defaultData + 8 + 12 * 8 + 2) != 0x3333 ||
	    memory.r16(defaultData + 8 + 12 * 8 + 6) != 0x6666) return 37;
	aux.r3 = 0;
	aux.r4 = outputAddress;
	getAux(globals, &aux);
	if (!aux.r3 || auxOutput->Get() != defaultAux) return 28;
	aux.r3 = 16;
	newHandle(globals, &aux);
	const uint32_t custom = aux.r3;
	const uint32_t customData = memory.r32(custom);
	memory.w16(customData + 6, 0);
	memory.w16(customData + 8, 0);
	memory.w16(customData + 10, 0x1234);
	memory.w16(customData + 12, 0x5678);
	memory.w16(customData + 14, 0x9abc);
	aux.r3 = portAddress;
	aux.r4 = custom;
	setColor(globals, &aux);
	aux.r3 = portAddress;
	aux.r4 = outputAddress;
	getAux(globals, &aux);
	const uint32_t ownAux = auxOutput->Get();
	const uint32_t ownRecord = memory.r32(ownAux);
	if (!aux.r3 || ownAux == defaultAux || memory.r32(ownRecord) != defaultAux ||
	    memory.r32(ownRecord + 4) != portAddress || memory.r32(ownRecord + 8) != custom ||
	    memory.r32(0xcd0) != ownAux || colorPort->color.rgbBgColor.red.Get() != 0x1234 ||
	    colorPort->color.rgbBgColor.green.Get() != 0x5678 ||
	    colorPort->color.rgbBgColor.blue.Get() != 0x9abc)
		return 29;
	memory.w16(customData + 6, 2);
	aux.r3 = portAddress;
	aux.r4 = custom;
	try {
		setColor(globals, &aux);
		return 32;
	} catch (const std::invalid_argument&) {
	}
	if (memory.r32(ownRecord + 8) != custom) return 33;
	memory.w16(customData + 6, 0);
	aux.r3 = portAddress;
	aux.r4 = defaultTable;
	setColor(globals, &aux);
	if (memory.r32(ownRecord + 8) != defaultTable || allocator.GetDetails(custom)) return 30;
	aux.r3 = 8 + 13 * 8;
	newHandle(globals, &aux);
	const uint32_t equalTable = aux.r3;
	std::memcpy(memory.host(memory.r32(equalTable)), memory.host(memory.r32(defaultTable)),
	            8 + 13 * 8);
	aux.r3 = portAddress;
	aux.r4 = equalTable;
	setColor(globals, &aux);
	if (memory.r32(ownRecord + 8) != equalTable) return 31;
	aux.r3 = equalTable;
	setResourceBit(globals, &aux);
	aux.r3 = portAddress;
	aux.r4 = defaultTable;
	setColor(globals, &aux);
	if (memory.r32(ownRecord + 8) != defaultTable || !allocator.GetDetails(equalTable)) return 38;
	aux.r3 = portAddress;
	aux.r4 = 0;
	try {
		getAux(globals, &aux);
		return 34;
	} catch (const std::invalid_argument&) {
	}
	aux.r3 = equalTable;
	disposeHandle(globals, &aux);
	aux.r3 = 16;
	newHandle(globals, &aux);
	const uint32_t replacementDefault = aux.r3;
	const uint32_t replacementData = memory.r32(replacementDefault);
	memory.w16(replacementData + 6, 0);
	memory.w16(replacementData + 10, 0x7777);
	aux.r3 = 0;
	aux.r4 = replacementDefault;
	setColor(globals, &aux);
	aux.r3 = 0;
	aux.r4 = outputAddress;
	getAux(globals, &aux);
	if (!aux.r3 || auxOutput->Get() != defaultAux ||
	    memory.r32(defaultRecord + 8) != replacementDefault ||
	    memory.r16(defaultData + 6) != 12) return 39;
	auto* secondPort = guestAllocator.Allocate<InterfaceLib::UGrafPort>("second auxiliary window");
	std::memset(secondPort, 0, sizeof(*secondPort));
	secondPort->color.portVersion = 0xc000;
	const uint32_t secondAddress = allocator.ToIntPtr(secondPort);
	aux.r3 = secondAddress;
	aux.r4 = replacementDefault;
	setColor(globals, &aux);
	aux.r3 = secondAddress;
	aux.r4 = outputAddress;
	getAux(globals, &aux);
	const uint32_t secondAux = auxOutput->Get();
	if (!aux.r3 || memory.r32(0xcd0) != secondAux ||
	    memory.r32(memory.r32(secondAux)) != ownAux ||
	    memory.r32(ownRecord) != defaultAux) return 40;
	aux.r3 = 0;
	aux.r4 = defaultTable;
	setColor(globals, &aux);
	aux.r3 = secondAddress;
	aux.r4 = defaultTable;
	setColor(globals, &aux);
	if (allocator.GetDetails(replacementDefault)) return 41;
	aux.r3 = 16;
	newHandle(globals, &aux);
	const uint32_t closingTable = aux.r3;
	aux.r3 = secondAddress;
	aux.r4 = closingTable;
	setColor(globals, &aux);
	disposeAux(globals, secondAddress);
	if (memory.r32(0xcd0) != ownAux || allocator.GetDetails(secondAux) ||
	    allocator.GetDetails(closingTable)) return 42;
	aux.r3 = secondAddress;
	aux.r4 = outputAddress;
	getAux(globals, &aux);
	if (aux.r3 || auxOutput->Get() != defaultAux) return 43;
	int menuUpdates = 0;
	bool lastHidden = false;
	auto publishMenu = [&](bool hidden) { ++menuUpdates; lastHidden = hidden; };
	classix_update_menu_visibility(globals, publishMenu);
	if (menuUpdates) return 22;
	PPCVM::MachineState noWindows{};
	noWindows.r3 = 0;
	noWindows.r4 = 0xfffffffe;
	calcVis(globals, &noWindows);
	if (noWindows.r3 != 0 || noWindows.r4 != 0xfffffffe)
		return 23;
	calcVisBehind(globals, &noWindows);
	if (noWindows.r3 != 0 || noWindows.r4 != 0xfffffffe)
		return 18;
	noWindows.r3 = 1;
	try {
		calcVisBehind(globals, &noWindows);
		return 19;
	} catch (const std::invalid_argument&) {
	}
	noWindows.r3 = 0xfffffffe;
	try {
		calcVis(globals, &noWindows);
		return 24;
	} catch (const std::invalid_argument&) {
	}
	auto* visPort = guestAllocator.Allocate<InterfaceLib::UGrafPort>("CalcVis port");
	auto* visHandle = guestAllocator.Allocate<Common::UInt32>("CalcVis handle");
	auto* visRegion = guestAllocator.Allocate<InterfaceLib::MacRegion>("CalcVis region");
	std::memset(visPort, 0, sizeof(*visPort));
	visPort->color.portVersion = 0xc000;
	visPort->color.visRgn = allocator.ToIntPtr(visHandle);
	visPort->color.portRect.left = 3;
	visPort->color.portRect.top = 4;
	visPort->color.portRect.right = 33;
	visPort->color.portRect.bottom = 44;
	*visHandle = allocator.ToIntPtr(visRegion);
	noWindows.r3 = allocator.ToIntPtr(visPort);
	calcVis(globals, &noWindows);
	if (visRegion->rgnSize.Get() != sizeof(*visRegion) ||
			std::memcmp(&visRegion->rgnBBox, &visPort->color.portRect,
			            sizeof(visRegion->rgnBBox)) != 0)
		return 25;
	*visHandle = 0;
	try {
		calcVis(globals, &noWindows);
		return 26;
	} catch (const std::invalid_argument&) {
	}
	allocator.Deallocate(visRegion);
	allocator.Deallocate(visHandle);
	allocator.Deallocate(visPort);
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
	auto* windowRecord = reinterpret_cast<ClassixWindowRecord*>(record);
	const uint8_t savedVisible = windowRecord->visible;
	windowRecord->visible = 1;
	PPCVM::MachineState visibleWindow{};
	visibleWindow.r3 = recordAddress;
	showWindow(globals, &visibleWindow);
	if (windowRecord->visible != 1) return 51;
	windowRecord->visible = savedVisible;
	setTitle(globals, recordAddress, "test");
	const uint32_t titleHandle = windowRecord->titleHandle.Get();
	const uint32_t titleData = memory.r32(titleHandle);
	if (!titleHandle || memory.r8(titleData) != 4 ||
	    std::memcmp(memory.host(titleData + 1), "test", 4)) return 44;
	PPCVM::MachineState titleSize{};
	titleSize.r3 = titleHandle;
	getHandleSize(globals, &titleSize);
	if (titleSize.r3 != 5) return 47;
	const uint8_t definitionCode[] = {
		0x3f,0x3c,0,5, 0x3f,0x3c,0,3, 0xa8,0x9b,
		0x20,0x6f,0,10, 0x22,0x68,0,134, 0x22,0x51,
		0x70,0, 0x10,0x11, 0x21,0x40,0,152,
		0x13,0x7c,0,0x5a,0,1, 0x4e,0x74,0,12};
	PPCVM::MachineState resourceCall{};
	resourceCall.r3 = sizeof(definitionCode);
	newHandle(globals, &resourceCall);
	const uint32_t definitionHandle = resourceCall.r3;
	std::memcpy(memory.host(memory.r32(definitionHandle)), definitionCode, sizeof(definitionCode));
	managers.ResourceManager().AddResource(definitionHandle, Common::FourCharCode("WDEF"), 125, "");
	record->color.portVersion = 0xc000;
	record->color.portRect.right = 300;
	record->color.portRect.bottom = 200;
	registerDef(globals, recordAddress, 2000, false, false);
	classic_region::Region structure, content;
	if (!windowRegions(globals, recordAddress, InterfaceLib::Point{}, structure, content, error) ||
	    windowRecord->titleHandle.Get() != titleHandle || windowRecord->refCon.Get() != 4 ||
	    windowRecord->port.color.pnSize.h.Get() != 5 || windowRecord->port.color.pnSize.v.Get() != 3 ||
	    std::memcmp(memory.host(titleData + 1), "Zest", 4)) return 45;
	setTitle(globals, recordAddress, "changed");
	const uint32_t changedData = memory.r32(titleHandle);
	titleSize.r3 = titleHandle;
	getHandleSize(globals, &titleSize);
	if (windowRecord->titleHandle.Get() != titleHandle || titleSize.r3 != 8 ||
	    memory.r8(changedData) != 7 ||
	    !windowRegions(globals, recordAddress, InterfaceLib::Point{}, structure, content, error) ||
	    windowRecord->refCon.Get() != 7 ||
	    std::memcmp(memory.host(changedData + 1), "Zhanged", 7)) return 46;
	disposeAux(globals, recordAddress);
	globals->windowDefinitions.erase(recordAddress);
	globals->windowProcIDs.erase(recordAddress);
	disposeTitle(globals, recordAddress);
	if (allocator.GetDetails(titleHandle)) return 48;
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
	allocator.Deallocate(secondPort);
	allocator.Deallocate(colorPort);
	allocator.Deallocate(auxOutput);
	allocator.Deallocate(storage);
	dlclose(library);
	return 0;
}
