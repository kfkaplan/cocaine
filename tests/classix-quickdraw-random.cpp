#include "kernel/classix_allocator.h"
#include "kernel/classic_region.h"
#include "kernel/classix_copybits.h"
#include "kernel/classix_pict.h"
#include "InterfaceLib.h"

#include <CoreGraphics/CoreGraphics.h>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <new>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <utility>

static_assert(offsetof(InterfaceLib::QDGlobals, thePort) -
	offsetof(InterfaceLib::QDGlobals, randSeed) == 126);

void classix_open_cport(InterfaceLib::Globals*, uint32_t);
void classix_close_cport(InterfaceLib::Globals*, uint32_t);

int main(int argc, char** argv)
{
	const bool clipOnly = argc == 5 && std::strcmp(argv[4], "--clip-only") == 0;
	if (argc != 4 && !clipOnly)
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
	const auto initGraf = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InitGraf"));
	const auto getMainDevice = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetMainDevice"));
	const auto configureColor = reinterpret_cast<void (*)(const char*, const char*)>(
		dlsym(library, "classix_configure_color_manager"));
	const auto makeITable = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_MakeITable"));
	const auto setEntries = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetEntries"));
	const auto index2Color = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Index2Color"));
	const auto color2Index = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Color2Index"));
	const auto getCTable = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetCTable"));
	const auto disposeCTable = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeCTable"));
	const auto invertColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_InvertColor"));
	const auto getHandleSize = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetHandleSize"));
	const auto disposeHandle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeHandle"));
	const auto newHandleClear = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewHandleClear"));
	const auto setGDevice = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetGDevice"));
	const auto protectEntry = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ProtectEntry"));
	const auto reserveEntry = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ReserveEntry"));
	const auto setClientID = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetClientID"));
	const auto setDeviceAttribute = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetDeviceAttribute"));
	const auto getCTSeed = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetCTSeed"));
	const auto qdError = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_QDError"));
	const auto getTime = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMGetTime"));
	const auto getTicks = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LMGetTicks"));
	const auto tickCount = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TickCount"));
	const auto getKeys = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetKeys"));
	const auto desktopBounds = reinterpret_cast<CGRect (*)()>(dlsym(library, "classix_desktop_bounds"));
	const auto getWMgrPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetWMgrPort"));
	const auto getCWMgrPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetCWMgrPort"));
	const auto openCPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_OpenCPort"));
	const auto closeCPort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CloseCPort"));
	const auto closePort = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ClosePort"));
	const auto clipRect = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ClipRect"));
	const auto foreColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ForeColor"));
	const auto rgbForeColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_RGBForeColor"));
	const auto getForeColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetForeColor"));
	const auto backColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_BackColor"));
	const auto rgbBackColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_RGBBackColor"));
	const auto getBackColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetBackColor"));
	const auto eraseRect = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_EraseRect"));
	const auto paintRect = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PaintRect"));
	const auto penPat = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PenPat"));
	const auto penMode = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PenMode"));
	const auto penNormal = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PenNormal"));
	const auto setPortBits = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetPortBits"));
	const auto copyBits = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CopyBits"));
	const auto copyMaskBits = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CopyMask"));
	const auto newGWorld = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewGWorld"));
	const auto disposeGWorld = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeGWorld"));
	const auto getGWorldPixMap = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetGWorldPixMap"));
	const auto getPixBaseAddr = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetPixBaseAddr"));
	const auto getCPixel = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetCPixel"));
	const auto setOrigin = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SetOrigin"));
	const auto localToGlobal = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LocalToGlobal"));
	const auto globalToLocal = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GlobalToLocal"));
	const auto random = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Random"));
	const auto getFNum = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetFNum"));
	const auto textFont = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TextFont"));
	const auto textSize = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TextSize"));
	const auto teNew = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TENew"));
	const auto teDispose = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_TEDispose"));
	const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
	if (!load || !initGraf || !getMainDevice || !configureColor || !makeITable || !setEntries ||
			!index2Color || !color2Index || !getCTable || !disposeCTable || !invertColor ||
			!getHandleSize || !disposeHandle || !newHandleClear || !setGDevice || !protectEntry ||
			!reserveEntry || !setClientID || !setDeviceAttribute || !getCTSeed || !qdError ||
			!getTime || !getTicks || !tickCount || !getKeys || !desktopBounds ||
			!getWMgrPort || !getCWMgrPort || !openCPort || !closeCPort || !closePort ||
			!clipRect || !foreColor || !rgbForeColor ||
			!getForeColor || !backColor || !rgbBackColor || !getBackColor ||
			!eraseRect || !paintRect || !penPat || !penMode || !penNormal || !setPortBits ||
			!copyBits || !copyMaskBits || !newGWorld || !disposeGWorld ||
			!getGWorldPixMap || !getPixBaseAddr || !getCPixel ||
			!setOrigin || !localToGlobal || !globalToLocal ||
			!random || !getFNum || !textFont || !textSize || !teNew || !teDispose || !unload) {
		std::fprintf(stderr, "InterfaceLib is missing a QuickDraw entry point\n");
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
	configureColor(argv[2], argv[3]);
	for (const uint32_t size : {0u, 1u, 257u}) {
		PPCVM::MachineState state{};
		state.r3 = size;
		newHandleClear(globals, &state);
		const uint32_t address = state.r3;
		if (!address || !allocator.GetDetails(address)) {
			std::fprintf(stderr, "NewHandleClear returned an invalid handle\n");
			return 113;
		}
		const uint32_t data = allocator.ToPointer<Common::UInt32>(address)->Get();
		if (!data || (size && !allocator.IsGuestMemoryAccessible(data, size))) {
			std::fprintf(stderr, "NewHandleClear returned invalid handle data\n");
			return 114;
		}
		for (uint32_t i = 0; i < size; ++i) {
			if (allocator.ToPointer<const uint8_t>(data)[i] != 0) {
				std::fprintf(stderr, "NewHandleClear did not clear byte %u\n", i);
				return 115;
			}
		}
		state.r3 = address;
		getHandleSize(globals, &state);
		if (state.r3 != size) {
			std::fprintf(stderr, "NewHandleClear size: got %u, expected %u\n", state.r3, size);
			return 116;
		}
		state.r3 = address;
		disposeHandle(globals, &state);
		if (allocator.GetDetails(address)) {
			std::fprintf(stderr, "DisposeHandle did not release a cleared handle\n");
			return 117;
		}
	}
	struct FixMathCase {
		const char* name;
		int32_t first;
		int32_t second;
		int32_t expected;
	};
	const FixMathCase fixMathCases[] = {
		{"FixRatio", 2, 3, 43691},
		{"FixRatio", -1, 3, -21845},
		{"FixRatio", -1, 0, INT32_MIN},
		{"FixRatio", 0, 0, INT32_MAX},
		{"FixDiv", 1, 131072, 1},
		{"FixDiv", -1, 131072, 0},
		{"FixDiv", INT32_MIN, -1, INT32_MAX},
		{"FixMul", -1, 32768, 0},
		{"FixMul", INT32_MAX, INT32_MAX, INT32_MAX},
		{"Fix2Frac", 65536, 0, 1073741824},
		{"Fix2Frac", INT32_MAX, 0, INT32_MAX},
		{"Fix2Long", INT32_MAX, 0, 32768},
		{"FixRound", INT32_MAX, 0, 32767},
		{"FixRound", -32768, 0, 0},
		{"Frac2Fix", -8192, 0, 0},
		{"Frac2Fix", 8192, 0, 1},
		{"FracDiv", 1, 3, 357913941},
		{"FracDiv", -1, 0, INT32_MIN},
		{"FracMul", 65536, 196608, 12},
		{"Long2Fix", 32768, 0, INT32_MAX},
		{"Long2Fix", -32768, 0, INT32_MIN},
		{"FixATan2", 12345, 67890, 91156},
		{"FracCos", 65536, 0, 580149540},
		{"FracSin", 65536, 0, 903519974},
		{"FracSqrt", 65536, 0, 8388608},
	};
	for (const auto& test : fixMathCases) {
		const std::string symbol = std::string("InterfaceLib_") + test.name;
		const auto function = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!function) {
			std::fprintf(stderr, "missing FixMath function %s\n", test.name);
			return 111;
		}
		PPCVM::MachineState state{};
		state.r3 = static_cast<uint32_t>(test.first);
		state.r4 = static_cast<uint32_t>(test.second);
		function(globals, &state);
		if (static_cast<int32_t>(state.r3) != test.expected) {
			std::fprintf(stderr, "%s(%d, %d): got %d, expected %d\n", test.name,
				test.first, test.second, static_cast<int32_t>(state.r3), test.expected);
			return 112;
		}
	}
	struct FixMathDoubleCase {
		const char* name;
		int32_t input;
		double output;
	};
	for (const auto& test : {FixMathDoubleCase{"Fix2X", -32768, -0.5},
			FixMathDoubleCase{"Frac2X", 536870912, 0.5}}) {
		const std::string symbol = std::string("InterfaceLib_") + test.name;
		const auto function = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!function) return 113;
		PPCVM::MachineState state{};
		state.r3 = static_cast<uint32_t>(test.input);
		function(globals, &state);
		if (state.fpr[1] != test.output) return 114;
	}
	for (const auto& test : {FixMathDoubleCase{"X2Fix", 1, 1.0 / 131072},
			FixMathDoubleCase{"X2Frac", -536870912, -0.5}}) {
		const std::string symbol = std::string("InterfaceLib_") + test.name;
		const auto function = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!function) return 115;
		PPCVM::MachineState state{};
		state.fpr[1] = test.output;
		function(globals, &state);
		if (static_cast<int32_t>(state.r3) != test.input) return 116;
	}
	struct WideValue { Common::UInt32 high, low; };
	auto& wideAllocator = static_cast<Common::Allocator&>(allocator);
	auto* wide = wideAllocator.Allocate<WideValue>("wide math target");
	auto* wideOther = wideAllocator.Allocate<WideValue>("wide math source");
	auto* wideRemainder = wideAllocator.Allocate<Common::UInt32>("wide math remainder");
	const uint32_t wideAddress = allocator.ToIntPtr(wide);
	const uint32_t otherAddress = allocator.ToIntPtr(wideOther);
	const uint32_t remainderAddress = allocator.ToIntPtr(wideRemainder);
	auto wideCall = [&](const char* name, uint32_t first, uint32_t second, uint32_t third) {
		const std::string symbol = std::string("InterfaceLib_") + name;
		const auto function = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!function) throw std::runtime_error("Missing " + symbol);
		PPCVM::MachineState state{};
		state.r3 = first;
		state.r4 = second;
		state.r5 = third;
		function(globals, &state);
		return state.r3;
	};
	wide->high = 0; wide->low = 7;
	wideOther->high = 0; wideOther->low = 3;
	if (wideCall("WideAdd", wideAddress, otherAddress, 0) != wideAddress ||
			wide->high.Get() != 0 || wide->low.Get() != 10) return 117;
	if (wideCall("WideSubtract", wideAddress, otherAddress, 0) != wideAddress ||
			wide->low.Get() != 7) return 118;
	if (wideCall("WideCompare", wideAddress, otherAddress, 0) != 1 ||
			static_cast<int32_t>(wideCall("WideCompare", otherAddress, wideAddress, 0)) != -1)
		return 119;
	wide->high = UINT32_MAX; wide->low = static_cast<uint32_t>(-7);
	if (wideCall("WideShift", wideAddress, 1, 0) != wideAddress ||
			wide->high.Get() != UINT32_MAX || wide->low.Get() != static_cast<uint32_t>(-3))
		return 120;
	wide->high = UINT32_MAX; wide->low = static_cast<uint32_t>(-7);
	if (wideCall("WideBitShift", wideAddress, 1, 0) != wideAddress ||
			wide->high.Get() != UINT32_MAX || wide->low.Get() != static_cast<uint32_t>(-4))
		return 121;
	if (wideCall("WideNegate", wideAddress, 0, 0) != wideAddress ||
			wide->high.Get() != 0 || wide->low.Get() != 4) return 122;
	if (wideCall("WideMultiply", static_cast<uint32_t>(-7), 3, wideAddress) != wideAddress ||
			wide->high.Get() != UINT32_MAX || wide->low.Get() != static_cast<uint32_t>(-21))
		return 123;
	if (static_cast<int32_t>(wideCall("WideDivide", wideAddress, 4, remainderAddress)) != -5 ||
			static_cast<int32_t>(wideRemainder->Get()) != -1 ||
			wide->low.Get() != static_cast<uint32_t>(-21)) return 124;
	if (wideCall("WideWideDivide", wideAddress, 4, remainderAddress) != wideAddress ||
			wide->high.Get() != UINT32_MAX ||
			wide->low.Get() != static_cast<uint32_t>(-5) ||
			static_cast<int32_t>(wideRemainder->Get()) != -1) return 125;
	wide->high = UINT32_MAX; wide->low = static_cast<uint32_t>(-21);
	if (wideCall("WideWideDivide", wideAddress, 4, wideAddress + 4) != wideAddress ||
			wide->high.Get() != UINT32_MAX ||
			wide->low.Get() != static_cast<uint32_t>(-5)) return 128;
	wide->high = 0; wide->low = 0x80000000;
	if (wideCall("WideDivide", wideAddress, 1, UINT32_MAX) != 0x80000000) return 126;
	wide->high = 0; wide->low = 144;
	if (wideCall("WideSquareRoot", wideAddress, 0, 0) != 12) return 127;
	constexpr uint32_t wideReadOnly = 0x32000000;
	const uint8_t wideBytes[] = {0, 0, 0, 0, 0, 0, 0, 7};
	if (!memory.map(wideReadOnly, GuestMemory::kPageSize,
			GuestMemory::kRead | GuestMemory::kWrite) ||
			!memory.copy_out(wideReadOnly, wideBytes, sizeof wideBytes) ||
			!memory.protect(wideReadOnly, GuestMemory::kPageSize, GuestMemory::kRead))
		return 129;
	if (wideCall("WideDivide", wideReadOnly, 3, remainderAddress) != 2 ||
			wideRemainder->Get() != 1) return 130;
	bool rejectedReadOnly = false;
	try {
		wideCall("WideNegate", wideReadOnly, 0, 0);
	} catch (const std::runtime_error&) {
		rejectedReadOnly = true;
	}
	if (!rejectedReadOnly) return 131;
	memory.unmap(wideReadOnly, GuestMemory::kPageSize);
	wideAllocator.Deallocate(wide);
	wideAllocator.Deallocate(wideOther);
	wideAllocator.Deallocate(wideRemainder);
	struct PickerCase {
		const char* name;
		uint16_t input[3];
		uint16_t output[3];
	};
	const PickerCase pickerCases[] = {
		{"RGB2HSL", {65535, 0, 0}, {0, 65535, 32767}},
		{"RGB2HSL", {12345, 45678, 23456}, {25486, 37649, 29011}},
		{"RGB2HSL", {32768, 32768, 32768}, {0, 0, 32768}},
		{"HSL2RGB", {21845, 65535, 32767}, {4, 65534, 0}},
		{"HSL2RGB", {12345, 45678, 23456}, {35548, 39805, 7107}},
		{"RGB2HSV", {12345, 45678, 23456}, {25486, 47824, 45678}},
		{"HSV2RGB", {21845, 65535, 65535}, {3, 65535, 1}},
		{"HSV2RGB", {50000, 0, 23456}, {23456, 23456, 23456}},
		{"RGB2CMY", {12345, 45678, 23456}, {53190, 19857, 42079}},
		{"CMY2RGB", {12345, 45678, 23456}, {53190, 19857, 42079}},
	};
	auto& pickerAllocator = static_cast<Common::Allocator&>(allocator);
	auto* pickerInput = pickerAllocator.Allocate<InterfaceLib::RGBColor>("ColorPicker input");
	auto* pickerOutput = pickerAllocator.Allocate<InterfaceLib::RGBColor>("ColorPicker output");
	PPCVM::MachineState pickerState{};
	const auto getColor = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetColor"));
	if (!getColor) return 110;
	pickerOutput->red = 0x1234;
	for (int missing = 0; missing < 3; ++missing) {
		pickerState.r3 = 0;
		pickerState.r4 = missing == 0 ? 0 : allocator.ToIntPtr(pickerInput);
		pickerState.r5 = missing == 1 ? 0 : allocator.ToIntPtr(pickerInput);
		pickerState.r6 = missing == 2 ? 0 : allocator.ToIntPtr(pickerOutput);
		getColor(globals, &pickerState);
		if (pickerState.r3 != 206 || pickerOutput->red.Get() != 0x1234) return 111;
	}
	constexpr uint32_t pickerMapped = 0x31000000;
	const uint8_t pickerPrompt[] = {4, 'T', 'e', 's', 't'};
	if (!memory.map(pickerMapped, GuestMemory::kPageSize,
			GuestMemory::kRead | GuestMemory::kWrite) ||
			!memory.copy_out(pickerMapped, pickerPrompt, sizeof pickerPrompt) ||
			!memory.copy_out(pickerMapped + 32, pickerInput, sizeof(*pickerInput)) ||
			!memory.protect(pickerMapped, GuestMemory::kPageSize, GuestMemory::kRead))
		return 112;
	pickerState.r3 = 0;
	pickerState.r4 = pickerMapped;
	pickerState.r5 = pickerMapped + 32;
	pickerState.r6 = allocator.ToIntPtr(pickerOutput);
	bool needsUI = false;
	try {
		getColor(globals, &pickerState);
	} catch (const std::runtime_error& error) {
		needsUI = std::string(error.what()) == "ColorPicker requires a host UI";
	}
	if (!needsUI || pickerOutput->red.Get() != 0x1234) return 113;
	pickerState.r6 = pickerMapped;
	bool badOutput = false;
	try {
		getColor(globals, &pickerState);
	} catch (const std::runtime_error& error) {
		badOutput = std::string(error.what()) == "Invalid ColorPicker output";
	}
	if (!badOutput) return 114;
	memory.unmap(pickerMapped, GuestMemory::kPageSize);
	for (const auto& test : pickerCases) {
		const std::string symbol = std::string("InterfaceLib_") + test.name;
		const auto convert = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!convert) return 101;
		pickerInput->red = test.input[0];
		pickerInput->green = test.input[1];
		pickerInput->blue = test.input[2];
		pickerState.r3 = allocator.ToIntPtr(pickerInput);
		pickerState.r4 = allocator.ToIntPtr(pickerOutput);
		convert(globals, &pickerState);
		if (pickerOutput->red.Get() != test.output[0] ||
				pickerOutput->green.Get() != test.output[1] ||
				pickerOutput->blue.Get() != test.output[2])
			return 102;
		pickerState.r3 = allocator.ToIntPtr(pickerInput);
		pickerState.r4 = pickerState.r3;
		convert(globals, &pickerState);
		if (pickerInput->red.Get() != test.output[0] ||
				pickerInput->green.Get() != test.output[1] ||
				pickerInput->blue.Get() != test.output[2])
			return 103;
	}
	const auto fix2SmallFract =
		reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Fix2SmallFract"));
	const auto smallFract2Fix =
		reinterpret_cast<Call>(dlsym(library, "InterfaceLib_SmallFract2Fix"));
	if (!fix2SmallFract || !smallFract2Fix) return 104;
	for (const auto& test : {std::pair<uint32_t, uint32_t>{0, 0}, {32768, 32768},
	                         {65536, 65535}, {0xffffffff, 65535}}) {
		pickerState.r3 = test.first;
		fix2SmallFract(globals, &pickerState);
		if (pickerState.r3 != test.second) return 105;
	}
	pickerState.r3 = 0x1234ffff;
	smallFract2Fix(globals, &pickerState);
	if (pickerState.r3 != 65535) return 106;
	const auto rgb2HSL = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_RGB2HSL"));
	pickerState.r3 = 0;
	pickerState.r4 = allocator.ToIntPtr(pickerOutput);
	bool badPickerInput = false;
	try {
		rgb2HSL(globals, &pickerState);
	} catch (const std::runtime_error&) {
		badPickerInput = true;
	}
	if (!badPickerInput) return 107;
	configureColor("/nonexistent/cocaine-color-helper", argv[3]);
	pickerState.r3 = allocator.ToIntPtr(pickerInput);
	bool missingPickerHelper = false;
	try {
		rgb2HSL(globals, &pickerState);
	} catch (const std::runtime_error&) {
		missingPickerHelper = true;
	}
	if (!missingPickerHelper) return 108;
	configureColor(argv[2], argv[3]);
	pickerInput->red = 65535;
	pickerInput->green = 0;
	pickerInput->blue = 0;
	rgb2HSL(globals, &pickerState);
	if (pickerOutput->red.Get() != 0 || pickerOutput->green.Get() != 65535 ||
			pickerOutput->blue.Get() != 32767)
		return 109;
	pickerAllocator.Deallocate(pickerInput);
	pickerAllocator.Deallocate(pickerOutput);
	PPCVM::MachineState tableState{};
	tableState.r3 = 8;
	getCTable(globals, &tableState);
	const uint32_t firstCTable = tableState.r3;
	tableState.r3 = 8;
	getCTable(globals, &tableState);
	const uint32_t secondCTable = tableState.r3;
	if (!firstCTable || !secondCTable || firstCTable == secondCTable)
		return 92;
	auto* firstData = allocator.ToPointer<InterfaceLib::ColorTable>(
		allocator.ToPointer<Common::UInt32>(firstCTable)->Get());
	const auto* secondData = allocator.ToPointer<InterfaceLib::ColorTable>(
		allocator.ToPointer<Common::UInt32>(secondCTable)->Get());
	if (firstData->count.Get() != 255 || secondData->count.Get() != 255)
		return 93;
	std::array<InterfaceLib::RGBColor, 256> standardDeviceColors{};
	for (size_t i = 0; i < standardDeviceColors.size(); ++i)
		standardDeviceColors[i] = secondData->table[i].rgb;
	const uint16_t secondRed = secondData->table[0].rgb.red.Get();
	firstData->table[0].rgb.red = static_cast<uint16_t>(secondRed ^ 0xffff);
	if (secondData->table[0].rgb.red.Get() != secondRed)
		return 94;
	tableState.r3 = firstCTable;
	disposeCTable(globals, &tableState);
	tableState.r3 = secondCTable;
	disposeCTable(globals, &tableState);
	if (allocator.GetDetails(firstCTable) || allocator.GetDetails(secondCTable))
		return 95;
	tableState.r3 = static_cast<uint32_t>(-1);
	getCTable(globals, &tableState);
	if (tableState.r3 != 0)
		return 96;
	qdError(globals, &tableState);
	if (static_cast<int32_t>(tableState.r3) != -50)
		return 97;
	PPCVM::MachineState timeState{};
	auto localSeconds = [] {
		const std::time_t now = std::time(nullptr);
		std::tm local{};
		if (!localtime_r(&now, &local)) throw std::runtime_error("localtime failed");
		return static_cast<uint32_t>(timegm(&local)) + 2082844800u;
	};
	const uint32_t before = localSeconds();
	getTime(globals, &timeState);
	const uint32_t after = localSeconds();
	if (timeState.r3 < before || timeState.r3 > after)
		return 60;
	const auto currentTime = timeState.r3;
	auto dateCall = [&](const char* name, uint32_t first, uint32_t second = 0) {
		const std::string symbol = std::string("InterfaceLib_") + name;
		const auto function = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!function) throw std::runtime_error("Missing " + symbol);
		timeState.r3 = first;
		timeState.r4 = second;
		function(globals, &timeState);
		return timeState.r3;
	};
	struct ClassicDate { Common::SInt16 fields[7]; };
	auto& dateAllocator = static_cast<Common::Allocator&>(allocator);
	auto* date = dateAllocator.Allocate<ClassicDate>("Classic date");
	auto* dateSeconds = dateAllocator.Allocate<Common::UInt32>("Classic date seconds");
	const uint32_t dateAddress = allocator.ToIntPtr(date);
	const uint32_t secondsAddress = allocator.ToIntPtr(dateSeconds);
	dateCall("SecondsToDate", 0, dateAddress);
	const int16_t epoch[] = {1904, 1, 1, 0, 0, 0, 6};
	for (int i = 0; i < 7; ++i) if (date->fields[i].Get() != epoch[i]) return 132;
	dateCall("DateToSeconds", dateAddress, secondsAddress);
	if (dateSeconds->Get() != 0) return 133;
	const int16_t leap[] = {2000, 2, 29, 12, 34, 56, 1};
	for (int i = 0; i < 7; ++i) date->fields[i] = leap[i];
	dateCall("DateToSeconds", dateAddress, secondsAddress);
	if (dateSeconds->Get() != 3034672496u) return 134;
	dateCall("SecondsToDate", dateSeconds->Get(), dateAddress);
	for (int i = 0; i < 6; ++i) if (date->fields[i].Get() != leap[i]) return 135;
	const std::time_t hostClockBefore = std::time(nullptr);
	if (dateCall("SetDateTime", 0) != 0) return 136;
	const std::time_t hostClockAfter = std::time(nullptr);
	if (hostClockBefore == static_cast<std::time_t>(-1) ||
			hostClockAfter < hostClockBefore)
		return 144;
	if (dateCall("ReadDateTime", secondsAddress) != 0 || dateSeconds->Get() > 1)
		return 137;
	dateCall("GetTime", dateAddress);
	for (int i = 0; i < 6; ++i) {
		const int16_t actual = date->fields[i].Get();
		if (i == 5 ? actual < 0 || actual > 1 : actual != epoch[i]) return 138;
	}
	for (int i = 0; i < 7; ++i) date->fields[i] = leap[i];
	dateCall("SetTime", dateAddress);
	dateCall("GetDateTime", secondsAddress);
	if (dateSeconds->Get() < 3034672496u || dateSeconds->Get() > 3034672497u)
		return 139;
	struct ClassicLongDate { Common::SInt16 fields[14]; };
	auto* longDate = dateAllocator.Allocate<ClassicLongDate>("Classic long date");
	auto* longSeconds = dateAllocator.Allocate<Common::SInt64>("Classic long date seconds");
	const uint32_t longDateAddress = allocator.ToIntPtr(longDate);
	const uint32_t longSecondsAddress = allocator.ToIntPtr(longSeconds);
	*longSeconds = 0;
	longDate->fields[13] = 1234;
	dateCall("LongSecondsToDate", longSecondsAddress, longDateAddress);
	if (longDate->fields[0].Get() != 0 || longDate->fields[1].Get() != 1904 ||
			longDate->fields[2].Get() != 1 || longDate->fields[3].Get() != 1 ||
			longDate->fields[7].Get() != 6 || longDate->fields[13].Get() != 1234)
		return 140;
	dateCall("LongDateToSeconds", longDateAddress, longSecondsAddress);
	if (longSeconds->Get() != 0) return 141;
	for (int i = 0; i < 7; ++i) longDate->fields[i + 1] = leap[i];
	timeState.r3 = longDateAddress;
	timeState.r4 = 0;
	timeState.r5 = longSecondsAddress;
	const auto validDate = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ValidDate"));
	if (!validDate) return 142;
	validDate(globals, &timeState);
	if (static_cast<int32_t>(timeState.r3) != -1 || longSeconds->Get() != 3034672496LL)
		return 143;
	dateAllocator.Deallocate(longDate);
	dateAllocator.Deallocate(longSeconds);
	dateCall("SetDateTime", currentTime);
	dateAllocator.Deallocate(date);
	dateAllocator.Deallocate(dateSeconds);
	tickCount(globals, &timeState);
	const uint32_t ticksBefore = timeState.r3;
	getTicks(globals, &timeState);
	const uint32_t ticks = timeState.r3;
	tickCount(globals, &timeState);
	if (ticks < ticksBefore || ticks > timeState.r3)
		return 61;
	struct FontName { uint8_t length; char bytes[255]; };
	auto* fontName = static_cast<Common::Allocator&>(allocator)
		.Allocate<FontName>("Font family name");
	auto* fontID = static_cast<Common::Allocator&>(allocator)
		.Allocate<Common::SInt16>("Font family ID");
	const char helvetica[] = "hELVeTICa";
	fontName->length = sizeof(helvetica) - 1;
	std::memcpy(fontName->bytes, helvetica, fontName->length);
	PPCVM::MachineState fontState{};
	fontState.r3 = allocator.ToIntPtr(fontName);
	fontState.r4 = allocator.ToIntPtr(fontID);
	getFNum(globals, &fontState);
	if (fontID->Get() != 21) {
		std::fprintf(stderr, "GetFNum did not resolve Helvetica\n");
		return 55;
	}
	if (std::getenv("COCAINE_TEST_FONT_CATALOG")) {
		const char fixture[] = "fIxTuRe FaMiLy";
		fontName->length = sizeof(fixture) - 1;
		std::memcpy(fontName->bytes, fixture, fontName->length);
		getFNum(globals, &fontState);
		if (fontID->Get() != 25000) {
			std::fprintf(stderr, "GetFNum did not resolve the local font catalog\n");
			return 56;
		}
	}
	auto* qd = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::QDGlobals>("QuickDraw test globals");
	auto* portOutput = static_cast<Common::Allocator&>(allocator)
		.Allocate<Common::UInt32>("QuickDraw test port output");
	PPCVM::MachineState state{};
	bool rejected = false;
	auto regionCall = [&](const char* name, uint32_t a = 0, uint32_t b = 0,
			uint32_t c = 0, uint32_t d = 0, uint32_t e = 0) {
		const std::string symbol = std::string("InterfaceLib_") + name;
		const auto function = reinterpret_cast<Call>(dlsym(library, symbol.c_str()));
		if (!function) throw std::runtime_error("missing " + symbol);
		PPCVM::MachineState args{};
		args.r3 = a; args.r4 = b; args.r5 = c; args.r6 = d; args.r7 = e;
		function(globals, &args);
		return args.r3;
	};
	try {
		getWMgrPort(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected)
		return 9;
	state.r3 = allocator.ToIntPtr(portOutput);
	rejected = false;
	try {
		getWMgrPort(globals, &state);
	} catch (const std::runtime_error&) {
		rejected = true;
	}
	if (!rejected)
		return 10;
	state.r3 = allocator.ToIntPtr(&qd->thePort);
	initGraf(globals, &state);
	{
		const uint32_t previous = qd->thePort.Get();
		// This fixture has no UI channel; register screen-backed ports locally.
		auto& a = static_cast<Common::Allocator&>(allocator);
		auto* color = a.Allocate<InterfaceLib::UGrafPort>("test color manager port");
		auto* gray = a.Allocate<InterfaceLib::UGrafPort>("test gray manager port");
		const uint32_t colorManager = allocator.ToIntPtr(color);
		const uint32_t grayManager = allocator.ToIntPtr(gray);
		classix_open_cport(globals, colorManager);
		globals->grafPorts.InitializeScreenGrayGrafPort(*gray);
		globals->colorWindowManagerPortAddress = colorManager;
		globals->windowManagerPortAddress = grayManager;
		state.r3 = allocator.ToIntPtr(portOutput);
		getCWMgrPort(globals, &state);
		if (portOutput->Get() != colorManager || !color->IsColor() || qd->thePort.Get() != previous ||
				globals->grafPorts.SurfaceOfGrafPort(*color) !=
					globals->grafPorts.SurfaceOfGrafPort(globals->grafPorts.GetScreenPort()))
			return 228;
		state.r3 = allocator.ToIntPtr(portOutput);
		getCWMgrPort(globals, &state);
		if (portOutput->Get() != colorManager || qd->thePort.Get() != previous)
			return 229;
		state.r3 = allocator.ToIntPtr(portOutput);
		getWMgrPort(globals, &state);
		if (portOutput->Get() != grayManager || grayManager == colorManager || gray->IsColor() ||
				qd->thePort.Get() != previous)
			return 230;
		state.r3 = 0;
		bool invalid = false;
		try { getCWMgrPort(globals, &state); }
		catch (const std::invalid_argument&) { invalid = true; }
		if (!invalid) return 231;
		globals->colorWindowManagerPortAddress = 0;
		globals->windowManagerPortAddress = 0;
		classix_close_cport(globals, colorManager);
		globals->grafPorts.DestroyGrafPort(*gray);
		allocator.Deallocate(color);
		allocator.Deallocate(gray);
	}
	auto* keyMap = static_cast<Common::Allocator&>(allocator).Allocate("KeyMap", 16);
	state.r3 = allocator.ToIntPtr(keyMap);
	rejected = false;
	try { getKeys(globals, &state); }
	catch (const std::runtime_error&) { rejected = true; }
	if (!rejected) return 226;
	state.r3 = 0;
	rejected = false;
	try { getKeys(globals, &state); }
	catch (const std::invalid_argument&) { rejected = true; }
	if (!rejected) return 227;
	const CGRect desktop = desktopBounds();
	if (qd->screenBits.bounds.right.Get() != desktop.size.width ||
			qd->screenBits.bounds.bottom.Get() != desktop.size.height) {
		std::fprintf(stderr, "QuickDraw screen does not match the usable logical desktop\n");
		return 57;
	}
	{
		auto& previousPort = globals->grafPorts.GetCurrentPort();
		InterfaceLib::Rect clipBounds{};
		clipBounds.right = 32;
		clipBounds.bottom = 32;
		auto& clipPort = globals->grafPorts.AllocateColorGrafPort(
			clipBounds, nullptr, "SetClip complex-region test");
		globals->grafPorts.SetCurrentPort(clipPort);
		CGContextRef clipContext = globals->grafPorts.ContextOfGrafPort(clipPort);
		const uint32_t fullVisible = regionCall("NewRgn");
		const uint32_t fullClip = regionCall("NewRgn");
		const uint32_t testClip = regionCall("NewRgn");
		const uint32_t clipHole = regionCall("NewRgn");
		clipPort.color.clipRgn = fullClip;
		clipPort.color.visRgn = fullVisible;
		regionCall("SetRectRgn", fullClip, 0, 0, 32, 32);
		regionCall("SetRectRgn", fullVisible, 0, 0, 32, 32);
		regionCall("SetRectRgn", testClip, 2, 2, 18, 18);
		regionCall("SetRectRgn", clipHole, 7, 7, 13, 13);
		regionCall("DiffRgn", testClip, clipHole, testClip);
		const size_t clipWidth = CGBitmapContextGetWidth(clipContext);
		const size_t clipHeight = CGBitmapContextGetHeight(clipContext);
		const size_t clipStride = CGBitmapContextGetBytesPerRow(clipContext);
		CGContextSetBlendMode(clipContext, kCGBlendModeCopy);
		CGContextSetRGBFillColor(clipContext, 0, 0, 0, 1);
		CGContextFillRect(clipContext, CGRectMake(0, 0, clipWidth, clipHeight));
		CGContextFlush(clipContext);
		regionCall("SetClip", testClip);
		CGContextSetRGBFillColor(clipContext, 1, 0, 0, 1);
		CGContextFillRect(clipContext, CGRectMake(0, 0, clipWidth, clipHeight));
		CGContextFlush(clipContext);
		const auto* clipPixels = static_cast<const uint8_t*>(
			CGBitmapContextGetData(clipContext));
		size_t redPixels = 0;
		size_t blackPixels = 0;
		for (size_t y = 0; y < clipHeight; ++y)
			for (size_t x = 0; x < clipWidth; ++x) {
				const auto* pixel = clipPixels + y * clipStride + x * 4;
				redPixels += pixel[1] == 255 && pixel[2] == 0 && pixel[3] == 0;
				blackPixels += pixel[1] == 0 && pixel[2] == 0 && pixel[3] == 0;
			}
		const bool clipApplied = redPixels == 220 &&
			blackPixels == clipWidth * clipHeight - 220;
		if (clipOnly) {
			auto& sourcePort = globals->grafPorts.AllocateColorGrafPort(clipBounds);
			auto* copyRects = static_cast<Common::Allocator&>(allocator)
				.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>("Trace rectangles", 1);
			copyRects[0].left = 0; copyRects[0].top = 0;
			copyRects[0].right = 1; copyRects[0].bottom = 1;
			copyRects[1].left = 3; copyRects[1].top = 3;
			copyRects[1].right = 4; copyRects[1].bottom = 4;
			PPCVM::MachineState copy{};
			copy.r3 = allocator.ToIntPtr(&sourcePort.gray.portBits);
			copy.r4 = allocator.ToIntPtr(&clipPort.gray.portBits);
			copy.r5 = allocator.ToIntPtr(&copyRects[0]);
			copy.r6 = allocator.ToIntPtr(&copyRects[1]);
			const char* previousTrace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			const bool hadTrace = previousTrace != nullptr;
			const std::string savedTrace = previousTrace ? previousTrace : "";
			FILE* capture = std::tmpfile();
			const int previousStderr = dup(STDERR_FILENO);
			if (!capture || previousStderr < 0 ||
					dup2(fileno(capture), STDERR_FILENO) < 0) {
				std::fprintf(stderr, "Cannot capture CopyBits trace\n");
				return 243;
			}
			setenv("COCAINE_CLASSIX_TRACE_DRAWING", "1", 1);
			globals->grafPorts.BeginUpdate(clipPort, {CGRectMake(0, 0, 32, 32)});
			for (int i = 0; i < 40; ++i) copyBits(globals, &copy);
			copyRects[1].left = 24; copyRects[1].top = 24;
			copyRects[1].right = 25; copyRects[1].bottom = 25;
			copyBits(globals, &copy);
			globals->grafPorts.EndUpdate(clipPort);
			std::fflush(stderr);
			dup2(previousStderr, STDERR_FILENO);
			close(previousStderr);
			if (hadTrace) setenv("COCAINE_CLASSIX_TRACE_DRAWING", savedTrace.c_str(), 1);
			else unsetenv("COCAINE_CLASSIX_TRACE_DRAWING");
			std::rewind(capture);
			std::string trace;
			char buffer[1024];
			size_t length;
			while ((length = std::fread(buffer, 1, sizeof(buffer), capture)) != 0)
				trace.append(buffer, length);
			std::fclose(capture);
			allocator.Deallocate(copyRects);
			globals->grafPorts.DestroyGrafPort(sourcePort);
			allocator.Deallocate(&sourcePort);
			size_t records = 0, pos = 0;
			while ((pos = trace.find("COPYBITS ", pos)) != std::string::npos) {
				++records;
				pos += 9;
			}
			if (records != 10 || trace.find("emptyAt=none") == std::string::npos ||
					trace.find("emptyAt=port") == std::string::npos) {
				std::fprintf(stderr, "CopyBits trace did not sample or report clipping: %s\n",
					trace.c_str());
				return 244;
			}
			auto* replacement = static_cast<Common::Allocator&>(allocator)
				.Allocate<InterfaceLib::Rect>("ClipRect replacement");
			*replacement = {};
			replacement->right = 24; replacement->bottom = 24;
			PPCVM::MachineState clipState{};
			clipState.r3 = allocator.ToIntPtr(replacement);
			clipRect(globals, &clipState);
			const bool replacedComplex = regionCall("PtInRgn", (uint32_t(1) << 16) | 1, fullClip) &&
				regionCall("PtInRgn", (uint32_t(8) << 16) | 8, fullClip) &&
				!regionCall("PtInRgn", (uint32_t(25) << 16) | 25, fullClip);
			replacement->left = 10; replacement->right = 5;
			clipRect(globals, &clipState);
			const bool becameEmpty = !regionCall("PtInRgn", (uint32_t(1) << 16) | 1, fullClip);
			replacement->left = 0; replacement->right = 24;
			clipRect(globals, &clipState);
			CGContextSetRGBFillColor(clipContext, 0, 0, 1, 1);
			CGContextFillRect(clipContext, CGRectMake(0, 0, clipWidth, clipHeight));
			CGContextFlush(clipContext);
			size_t bluePixels = 0;
			for (size_t y = 0; y < clipHeight; ++y)
				for (size_t x = 0; x < clipWidth; ++x) {
					const auto* pixel = clipPixels + y * clipStride + x * 4;
					bluePixels += pixel[1] == 0 && pixel[2] == 0 && pixel[3] == 255;
				}
			allocator.Deallocate(replacement);
			if (!replacedComplex || !becameEmpty || bluePixels != 24 * 24) {
				std::fprintf(stderr, "ClipRect failed to replace the previous or empty clip: "
					"complex=%d empty=%d blue=%zu\n", replacedComplex, becameEmpty, bluePixels);
				return 245;
			}
		}
		regionCall("SetClip", fullClip);
		globals->grafPorts.SetCurrentPort(previousPort);
		globals->grafPorts.DestroyGrafPort(clipPort);
		allocator.Deallocate(&clipPort);
		regionCall("DisposeRgn", fullVisible);
		regionCall("DisposeRgn", fullClip);
		regionCall("DisposeRgn", testClip);
		regionCall("DisposeRgn", clipHole);
		if (!clipApplied) {
			std::fprintf(stderr, "SetClip pixel mismatch: red=%zu black=%zu expected=%zu\n",
				redPixels, blackPixels, clipWidth * clipHeight);
			return 242;
		}
	}
	if (clipOnly) {
		auto& a = static_cast<Common::Allocator&>(allocator);
		InterfaceLib::Rect bounds{};
		bounds.right = 16; bounds.bottom = 2;
		auto& source = globals->grafPorts.AllocateColorGrafPort(bounds);
		CGContextRef context = globals->grafPorts.ContextOfGrafPort(source);
		CGContextSetBlendMode(context, kCGBlendModeCopy);
		const double colors[][3] = {{0, 0, 0}, {240.0 / 255, 13.0 / 255, 11.0 / 255},
			{6.0 / 255, 236.0 / 255, 6.0 / 255}, {0.04, 0.04, 0.94}};
		const unsigned pattern[] = {0, 1, 1, 2, 2, 1, 3, 3};
		for (int x = 0; x < 16; ++x) {
			const auto& color = colors[pattern[x % 8]];
			CGContextSetRGBFillColor(context, color[0], color[1], color[2], 1);
			CGContextFillRect(context, CGRectMake(x, 0, 1, 2));
		}
		auto* data = a.Allocate("Indexed destination pixels", 32);
		auto* table = a.AllocateVariableSize<InterfaceLib::ColorTable,
			InterfaceLib::ColorSpec>("Indexed destination palette", 5);
		auto* handle = a.Allocate<Common::UInt32>("Indexed destination palette handle");
		auto* map = a.Allocate<InterfaceLib::PixMap>("Indexed destination map");
		auto* rect = a.Allocate<InterfaceLib::Rect>("Indexed destination rectangle");
		std::memset(data, 0, 32);
		*table = {};
		table->count = 4;
		for (int i = 0; i < 5; ++i) {
			table->table[i] = {};
			table->table[i].value = i;
			if (i == 1 || i == 2) table->table[i].rgb.red = 65535;
			if (i == 3) table->table[i].rgb.green = 65535;
			if (i == 4) table->table[i].rgb.blue = 65535;
		}
		handle->Set(allocator.ToIntPtr(table));
		*map = {};
		map->baseAddr.Set(allocator.ToIntPtr(data));
		map->rowBytes = static_cast<int16_t>(0x8010);
		map->bounds = bounds;
		map->pixelSize = map->cmpSize = 8; map->cmpCount = 1;
		map->pmTable.Set(allocator.ToIntPtr(handle));
		*rect = bounds;
		PPCVM::MachineState copy{};
		copy.r3 = allocator.ToIntPtr(&source.gray.portBits);
		copy.r4 = allocator.ToIntPtr(map);
		copy.r5 = copy.r6 = allocator.ToIntPtr(rect);
		copyBits(globals, &copy);
		const uint8_t expected[] = {0, 1, 1, 3, 3, 1, 4, 4};
		for (int i = 0; i < 32; ++i) {
			if (data[i] != expected[i % 8]) {
				std::fprintf(stderr, "Indexed destination color mismatch at %d: %u\n", i, data[i]);
				return 246;
			}
		}
		globals->grafPorts.DestroyGrafPort(source);
		a.Deallocate(&source);
		for (void* allocation : {static_cast<void*>(data), static_cast<void*>(table),
				static_cast<void*>(handle), static_cast<void*>(map), static_cast<void*>(rect)})
			a.Deallocate(allocation);
		return 0;
	}
	getMainDevice(globals, &state);
	const auto* deviceHandle = allocator.ToPointer<Common::UInt32>(state.r3);
	const auto* deviceBounds = allocator.ToPointer<InterfaceLib::Rect>(deviceHandle->Get() + 34);
	if (deviceBounds->right.Get() != qd->screenBits.bounds.right.Get() ||
			deviceBounds->bottom.Get() != qd->screenBits.bounds.bottom.Get()) {
		std::fprintf(stderr, "Main graphics device and QuickDraw screen disagree\n");
		return 58;
	}
	const auto* pixmapHandleAddress =
		allocator.ToPointer<Common::UInt32>(deviceHandle->Get() + 22);
	const auto* pixmapHandle =
		allocator.ToPointer<Common::UInt32>(pixmapHandleAddress->Get());
	const auto* tableHandleAddress =
		allocator.ToPointer<Common::UInt32>(pixmapHandle->Get() + 42);
	const auto* tableHandle = allocator.ToPointer<Common::UInt32>(tableHandleAddress->Get());
	const auto* table = allocator.ToPointer<InterfaceLib::ColorTable>(tableHandle->Get());
	if (table->count.Get() != 255 ||
			allocator.GetDetails(tableHandle->Get())->Size() <
				sizeof(InterfaceLib::ColorTable) + 256 * sizeof(InterfaceLib::ColorSpec)) {
		std::fprintf(stderr, "Main device color table does not describe 256 entries\n");
		return 59;
	}
	for (size_t i = 0; i < standardDeviceColors.size(); ++i) {
		const auto& actual = table->table[i].rgb;
		const auto& expected = standardDeviceColors[i];
		if (actual.red.Get() != expected.red.Get() ||
				actual.green.Get() != expected.green.Get() ||
				actual.blue.Get() != expected.blue.Get()) {
			std::fprintf(stderr, "Main display palette entry %zu is %04x,%04x,%04x; Leopard GetCTable(8) returned %04x,%04x,%04x\n",
				i, actual.red.Get(), actual.green.Get(), actual.blue.Get(),
				expected.red.Get(), expected.green.Get(), expected.blue.Get());
			return 232;
		}
	}
	auto& colorAllocator = static_cast<Common::Allocator&>(allocator);
	auto* smallTable = reinterpret_cast<InterfaceLib::ColorTable*>(
		colorAllocator.Allocate("inverse test color table", 8 + 2 * sizeof(InterfaceLib::ColorSpec)));
	std::memset(smallTable, 0, 8 + 2 * sizeof(InterfaceLib::ColorSpec));
	smallTable->seed = 0x12345678;
	smallTable->count = 1;
	smallTable->table[1].value = 1;
	smallTable->table[1].rgb.red = 65535;
	smallTable->table[1].rgb.green = 65535;
	smallTable->table[1].rgb.blue = 65535;
	auto* smallTableHandle = colorAllocator.Allocate<Common::UInt32>("inverse test color handle");
	smallTableHandle->Set(allocator.ToIntPtr(smallTable));
	auto* oldInverse = colorAllocator.Allocate("inverse test old data", 8);
	auto* inverseHandle = colorAllocator.Allocate<Common::UInt32>("inverse test handle");
	inverseHandle->Set(allocator.ToIntPtr(oldInverse));
	const uint32_t inverseAddress = allocator.ToIntPtr(inverseHandle);
	for (const auto& test : {std::pair<int16_t, uint32_t>{3, 1036},
	                         std::pair<int16_t, uint32_t>{5, 33292}}) {
		state.r3 = allocator.ToIntPtr(smallTableHandle);
		state.r4 = inverseAddress;
		state.r5 = test.first;
		makeITable(globals, &state);
		const auto* inverse = allocator.ToPointer<uint8_t>(inverseHandle->Get());
		state.r3 = inverseAddress;
		getHandleSize(globals, &state);
		const size_t last = 6 + (size_t{1} << (3 * test.first)) - 1;
		if (state.r3 != test.second || inverse[0] != 0x12 || inverse[1] != 0x34 ||
				inverse[2] != 0x56 || inverse[3] != 0x78 || inverse[5] != test.first ||
				inverse[6] != 0 || inverse[last] != 1)
			return 78;
	}
	state.r3 = inverseAddress;
	disposeHandle(globals, &state);
	if (allocator.GetDetails(inverseAddress))
		return 79;
	allocator.Deallocate(oldInverse);
	allocator.Deallocate(smallTableHandle);
	allocator.Deallocate(smallTable);
	allocator.ToPointer<Common::SInt16>(deviceHandle->Get() + 10)->Set(3);
	state.r3 = 0;
	state.r4 = 0;
	state.r5 = 0;
	makeITable(globals, &state);
	const uint32_t defaultInverseHandle =
		allocator.ToPointer<Common::UInt32>(deviceHandle->Get() + 6)->Get();
	state.r3 = defaultInverseHandle;
	getHandleSize(globals, &state);
	if (state.r3 != 1036)
		return 80;
	allocator.ToPointer<Common::SInt16>(deviceHandle->Get() + 10)->Set(0);
	auto* mutableTable = allocator.ToPointer<InterfaceLib::ColorTable>(tableHandle->Get());
	auto* converted = colorAllocator.Allocate<InterfaceLib::RGBColor>("color conversion output");
	converted->red = 0x1234;
	converted->green = 0x5678;
	converted->blue = 0x9abc;
	state.r3 = allocator.ToIntPtr(converted);
	invertColor(globals, &state);
	if (converted->red.Get() != 0xedcb || converted->green.Get() != 0xa987 ||
			converted->blue.Get() != 0x6543)
		return 98;
	state.r3 = 5;
	state.r4 = allocator.ToIntPtr(converted);
	index2Color(globals, &state);
	if (converted->red.Get() != standardDeviceColors[5].red.Get() ||
			converted->green.Get() != standardDeviceColors[5].green.Get() ||
			converted->blue.Get() != standardDeviceColors[5].blue.Get())
		return 86;
	const auto saved0 = mutableTable->table[0];
	const auto saved1 = mutableTable->table[1];
	const int16_t savedCount = mutableTable->count.Get();
	const int32_t savedSeed = mutableTable->seed.Get();
	mutableTable->count = 1;
	mutableTable->seed = 0x12345678;
	mutableTable->table[0].value = 0;
	mutableTable->table[0].rgb.red = 0;
	mutableTable->table[0].rgb.green = 0;
	mutableTable->table[0].rgb.blue = 0;
	mutableTable->table[1].value = 1;
	mutableTable->table[1].rgb.red = 65535;
	mutableTable->table[1].rgb.green = 65535;
	mutableTable->table[1].rgb.blue = 65535;
	state.r3 = 99;
	state.r4 = allocator.ToIntPtr(converted);
	index2Color(globals, &state);
	if (converted->red.Get() != 65535)
		return 87;
	converted->red = 0;
	converted->green = 65535;
	converted->blue = 0;
	state.r3 = allocator.ToIntPtr(converted);
	color2Index(globals, &state);
	if (state.r3 != 1)
		return 88;
	mutableTable->table[1].rgb.green = 0;
	mutableTable->table[1].rgb.blue = 0;
	converted->red = 65535;
	converted->green = 0;
	converted->blue = 0;
	state.r3 = allocator.ToIntPtr(converted);
	color2Index(globals, &state);
	if (state.r3 != 1)
		return 89;
	auto* paletteChange = colorAllocator.Allocate<InterfaceLib::ColorSpec>("inverse palette update");
	mutableTable->seed = 0x23456789;
	mutableTable->table[0].value = 0;
	mutableTable->table[1].value = 1;
	state.r3 = allocator.ToIntPtr(converted);
	color2Index(globals, &state);
	if (state.r3 != 1)
		return 99;
	paletteChange->value = 1;
	paletteChange->rgb.red = 0;
	paletteChange->rgb.green = 0;
	paletteChange->rgb.blue = 65535;
	state.r3 = 1;
	state.r4 = 0;
	state.r5 = allocator.ToIntPtr(paletteChange);
	setEntries(globals, &state);
	state.r3 = allocator.ToIntPtr(converted);
	color2Index(globals, &state);
	if (state.r3 != 0)
		return 100;
	colorAllocator.Deallocate(paletteChange);
	mutableTable->table[0] = saved0;
	mutableTable->table[1] = saved1;
	mutableTable->count = savedCount;
	mutableTable->seed = savedSeed;
	allocator.Deallocate(converted);
	state.r3 = 0x67;
	setClientID(globals, &state);
	if (allocator.ToPointer<Common::SInt16>(deviceHandle->Get() + 2)->Get() != 0x67)
		return 73;
	const auto originalColor = mutableTable->table[5].rgb;
	mutableTable->table[5].value = 0x4035;
	state.r3 = 5;
	state.r4 = 1;
	protectEntry(globals, &state);
	if (static_cast<uint16_t>(mutableTable->table[5].value.Get()) != 0xc035 ||
			std::memcmp(&mutableTable->table[5].rgb, &originalColor, sizeof(originalColor)) != 0)
		return 62;
	qdError(globals, &state);
	if (state.r3 != 0)
		return 63;
	state.r3 = 5;
	state.r4 = 1;
	protectEntry(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -154 ||
			static_cast<uint16_t>(mutableTable->table[5].value.Get()) != 0xc035)
		return 64;
	state.r3 = 5;
	state.r4 = 0;
	protectEntry(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -154 ||
			static_cast<uint16_t>(mutableTable->table[5].value.Get()) != 0x4035)
		return 65;
	state.r3 = static_cast<uint32_t>(-1);
	state.r4 = 1;
	protectEntry(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -154)
		return 66;
	state.r3 = 256;
	state.r4 = 1;
	protectEntry(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -153)
		return 67;
	state.r3 = 0x67;
	setClientID(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -153)
		return 74;
	auto* flags = allocator.ToPointer<Common::UInt16>(deviceHandle->Get() + 20);
	const uint16_t originalFlags = flags->Get();
	state.r3 = allocator.ToIntPtr(deviceHandle);
	state.r4 = 7;
	state.r5 = 1;
	setDeviceAttribute(globals, &state);
	qdError(globals, &state);
	if (flags->Get() != (originalFlags | 0x80) || state.r3 != 0)
		return 75;
	state.r3 = allocator.ToIntPtr(deviceHandle);
	state.r4 = 7;
	state.r5 = 0;
	setDeviceAttribute(globals, &state);
	if (flags->Get() != (originalFlags & ~0x80))
		return 76;
	flags->Set(originalFlags);
	auto* paletteInput = reinterpret_cast<InterfaceLib::ColorSpec*>(
		colorAllocator.Allocate("palette test entries", 2 * sizeof(InterfaceLib::ColorSpec)));
	const auto saved20 = mutableTable->table[20];
	const auto saved21 = mutableTable->table[21];
	const auto saved22 = mutableTable->table[22];
	const auto saved23 = mutableTable->table[23];
	const auto saved24 = mutableTable->table[24];
	for (int index = 20; index <= 24; ++index)
		mutableTable->table[index].value = index;
	paletteInput[0].value = 22;
	paletteInput[0].rgb.red = 0x1111;
	paletteInput[0].rgb.green = 0x2222;
	paletteInput[0].rgb.blue = 0x3333;
	paletteInput[1].value = 24;
	paletteInput[1].rgb.red = 0x4444;
	paletteInput[1].rgb.green = 0x5555;
	paletteInput[1].rgb.blue = 0x6666;
	const int32_t paletteSeed = mutableTable->seed.Get();
	state.r3 = 20;
	state.r4 = 1;
	state.r5 = allocator.ToIntPtr(paletteInput);
	setEntries(globals, &state);
	qdError(globals, &state);
	if (state.r3 != 0 || mutableTable->seed.Get() != paletteSeed ||
			mutableTable->table[20].value.Get() != 0x67 ||
			mutableTable->table[20].rgb.red.Get() != 0x1111 ||
			mutableTable->table[21].rgb.blue.Get() != 0x6666)
		return 81;
	state.r3 = static_cast<uint32_t>(-1);
	state.r4 = 1;
	state.r5 = allocator.ToIntPtr(paletteInput);
	setEntries(globals, &state);
	if (mutableTable->table[22].rgb.red.Get() != 0x1111 ||
			mutableTable->table[24].rgb.red.Get() != 0x4444)
		return 82;
	const auto beforeProtected = mutableTable->table[22];
	mutableTable->table[23].value = static_cast<int16_t>(0x8000);
	state.r3 = 22;
	state.r4 = 1;
	state.r5 = allocator.ToIntPtr(paletteInput);
	setEntries(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -154 ||
			std::memcmp(&beforeProtected, &mutableTable->table[22], sizeof(beforeProtected)) != 0)
		return 83;
	state.r3 = 255;
	state.r4 = 1;
	state.r5 = allocator.ToIntPtr(paletteInput);
	setEntries(globals, &state);
	qdError(globals, &state);
	if (static_cast<int32_t>(state.r3) != -153)
		return 84;
	mutableTable->table[20].value = 0x4067;
	state.r3 = 20;
	state.r4 = 0;
	state.r5 = allocator.ToIntPtr(paletteInput);
	setEntries(globals, &state);
	qdError(globals, &state);
	if (state.r3 != 0 || mutableTable->table[20].value.Get() != 0x4067)
		return 85;
	mutableTable->table[20] = saved20;
	mutableTable->table[21] = saved21;
	mutableTable->table[22] = saved22;
	mutableTable->table[23] = saved23;
	mutableTable->table[24] = saved24;
	allocator.Deallocate(paletteInput);
	struct ReserveCase {
		uint16_t value;
		int16_t index;
		uint32_t reserve;
		uint16_t result;
		int32_t error;
	};
	const ReserveCase reserveCases[] = {
		{0x0035, 5, 1, 0x4067, 0},
		{0x8035, 5, 1, 0xc067, 0},
		{0x4035, 5, 1, 0x4067, -154},
		{0xc035, 5, 0, 0x8035, 0},
		{0x0035, 5, 0, 0x0035, 0},
		{0x0035, -1, 1, 0x0035, 0},
		{0x0035, 256, 1, 0x0035, -153},
	};
	for (const auto& test : reserveCases) {
		mutableTable->seed = 0x1234;
		mutableTable->table[5].value = static_cast<int16_t>(test.value);
		state.r3 = static_cast<uint32_t>(test.index);
		state.r4 = test.reserve;
		reserveEntry(globals, &state);
		if (static_cast<uint16_t>(mutableTable->table[5].value.Get()) != test.result ||
				mutableTable->seed.Get() == 0x1234 ||
				std::memcmp(&mutableTable->table[5].rgb, &originalColor, sizeof(originalColor)) != 0)
			return 69;
		qdError(globals, &state);
		if (static_cast<int32_t>(state.r3) != test.error)
			return 70;
	}
	const uint32_t previousSeed = static_cast<uint32_t>(mutableTable->seed.Get());
	getCTSeed(globals, &state);
	if (state.r3 == previousSeed)
		return 71;
	mutableTable->table[5].value = 0x4035;
	auto& genericAllocator = static_cast<Common::Allocator&>(allocator);
	auto* secondDevice = genericAllocator.Allocate("second graphics device", 62);
	auto* secondPixmap = genericAllocator.Allocate("second device pixmap", 50);
	const size_t tableSize = sizeof(InterfaceLib::ColorTable) + 256 * sizeof(InterfaceLib::ColorSpec);
	auto* secondTable = genericAllocator.Allocate("second device color table", tableSize);
	auto* secondDeviceHandle = genericAllocator.Allocate<Common::UInt32>("second device handle");
	auto* secondPixmapHandle = genericAllocator.Allocate<Common::UInt32>("second pixmap handle");
	auto* secondTableHandle = genericAllocator.Allocate<Common::UInt32>("second color table handle");
	std::memcpy(secondDevice, allocator.ToPointer<uint8_t>(deviceHandle->Get()), 62);
	std::memcpy(secondPixmap, allocator.ToPointer<uint8_t>(pixmapHandle->Get()), 50);
	std::memcpy(secondTable, mutableTable, tableSize);
	secondDeviceHandle->Set(allocator.ToIntPtr(secondDevice));
	secondPixmapHandle->Set(allocator.ToIntPtr(secondPixmap));
	secondTableHandle->Set(allocator.ToIntPtr(secondTable));
	allocator.ToPointer<Common::UInt32>(allocator.ToIntPtr(secondDevice) + 22)
		->Set(allocator.ToIntPtr(secondPixmapHandle));
	allocator.ToPointer<Common::UInt32>(allocator.ToIntPtr(secondPixmap) + 42)
		->Set(allocator.ToIntPtr(secondTableHandle));
	state.r3 = allocator.ToIntPtr(secondDeviceHandle);
	setGDevice(globals, &state);
	state.r3 = 0x199;
	setClientID(globals, &state);
	if (allocator.ToPointer<Common::SInt16>(allocator.ToIntPtr(secondDevice) + 2)->Get() != 0x199 ||
			allocator.ToPointer<Common::SInt16>(deviceHandle->Get() + 2)->Get() != 0x67)
		return 77;
	state.r3 = 5;
	state.r4 = 1;
	protectEntry(globals, &state);
	const auto* secondColors = reinterpret_cast<InterfaceLib::ColorTable*>(secondTable);
	if (static_cast<uint16_t>(secondColors->table[5].value.Get()) != 0xc035 ||
			static_cast<uint16_t>(mutableTable->table[5].value.Get()) != 0x4035)
		return 68;
	const int32_t mainSeed = mutableTable->seed.Get();
	state.r3 = 5;
	state.r4 = 1;
	reserveEntry(globals, &state);
	if (static_cast<uint16_t>(secondColors->table[5].value.Get()) != 0xc099 ||
			static_cast<uint16_t>(mutableTable->table[5].value.Get()) != 0x4035 ||
			mutableTable->seed.Get() != mainSeed)
		return 72;
	state.r3 = allocator.ToIntPtr(deviceHandle);
	setGDevice(globals, &state);
	allocator.Deallocate(secondDeviceHandle);
	allocator.Deallocate(secondPixmapHandle);
	allocator.Deallocate(secondTableHandle);
	allocator.Deallocate(secondDevice);
	allocator.Deallocate(secondPixmap);
	allocator.Deallocate(secondTable);
	if (static_cast<int32_t>(qd->randSeed) != 1)
		return 2;
	random(globals, &state);
	if (state.r3 != 16807 || static_cast<int32_t>(qd->randSeed) != 16807)
		return 3;
	random(globals, &state);
	if (state.r3 != 15089 || static_cast<int32_t>(qd->randSeed) != 282475249)
		return 4;
	random(globals, &state);
	if (state.r3 != static_cast<uint32_t>(-21287) ||
		static_cast<int32_t>(qd->randSeed) != 1622650073)
		return 5;
	qd->randSeed = 1;
	random(globals, &state);
	if (state.r3 != 16807 || static_cast<int32_t>(qd->randSeed) != 16807)
		return 6;
	qd->randSeed = static_cast<int32_t>(-2147483647 - 1);
	random(globals, &state);
	if (state.r3 != 16807 || static_cast<int32_t>(qd->randSeed) != 16807)
		return 7;
	qd->randSeed = 2147483647;
	random(globals, &state);
	if (state.r3 != 0 || static_cast<int32_t>(qd->randSeed) != 0)
		return 8;

	auto* color = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::RGBColor>("QuickDraw test color");
	const uint32_t colorAddress = allocator.ToIntPtr(color);
	struct ColorCase { uint32_t value; uint16_t red, green, blue; };
	const ColorCase cases[] = {
		{30, 0xffff, 0xffff, 0xffff}, {33, 0, 0, 0},
		{69, 0xfc00, 0xf37d, 0x052f}, {137, 0xf2d7, 0x0856, 0x84ec},
		{205, 0xdd6b, 0x08c2, 0x06a2}, {273, 0x0241, 0xab54, 0xeaff},
		{341, 0, 0x8000, 0x11b0}, {409, 0, 0, 0xd400},
		{67, 0xfc00, 0xf37d, 0x052f}, {34, 0xffff, 0xffff, 0xffff},
		{0x100cd, 0xdd6b, 0x08c2, 0x06a2}
	};
	for (const auto& test : cases) {
		state.r3 = test.value;
		foreColor(globals, &state);
		state.r3 = colorAddress;
		getForeColor(globals, &state);
		if (color->red.Get() != test.red || color->green.Get() != test.green ||
				color->blue.Get() != test.blue) {
			std::fprintf(stderr, "wrong ForeColor result for %u\n", test.value);
			return 11;
		}
		state.r3 = test.value;
		backColor(globals, &state);
		state.r3 = colorAddress;
		getBackColor(globals, &state);
		if (color->red.Get() != test.red || color->green.Get() != test.green ||
				color->blue.Get() != test.blue) {
			std::fprintf(stderr, "wrong BackColor result for %u\n", test.value);
			return 18;
		}
	}
	auto& screen = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(screen);
	regionCall("InitWindows");
	const uint32_t grayRegion = regionCall("GetGrayRgn");
	if (!grayRegion || regionCall("LMGetGrayRgn") != grayRegion ||
			regionCall("PtInRgn", (uint32_t(19) << 16) | 1, grayRegion) ||
			!regionCall("PtInRgn", (uint32_t(20) << 16) | 1, grayRegion))
		return 178;
	regionCall("SetRectRgn", grayRegion, 2, 3, 4, 5);
	if (regionCall("GetGrayRgn") != grayRegion ||
			!regionCall("PtInRgn", (uint32_t(3) << 16) | 2, grayRegion))
		return 179;
	regionCall("InitWindows");
	if (regionCall("GetGrayRgn") != grayRegion ||
			!regionCall("PtInRgn", (uint32_t(20) << 16) | 1, grayRegion))
		return 180;
	const uint32_t desktopDamage = regionCall("NewRgn");
	regionCall("SetRectRgn", desktopDamage, 30, 30, 32, 32);
	CGContextFlush(context);
	auto* desktopPixels = static_cast<uint8_t*>(CGBitmapContextGetData(context));
	const size_t desktopStride = CGBitmapContextGetBytesPerRow(context);
	auto desktopPixel = [&](int x, int y) { return desktopPixels + y * desktopStride + x * 4; };
	std::memset(desktopPixel(29, 30), 0x66, 12);
	regionCall("PaintBehind", 0, desktopDamage);
	if (desktopPixel(29, 30)[0] != 0x66 || desktopPixel(30, 30)[1] != 0 ||
			desktopPixel(31, 30)[1] != 255 || desktopPixel(30, 31)[1] != 255 ||
			desktopPixel(31, 31)[1] != 0)
		return 181;
	regionCall("DisposeRgn", desktopDamage);
	const auto vis = screen.IsColor() ? screen.color.pnVis.Get() : screen.gray.pnVis.Get();
	const auto penLocation = screen.IsColor() ? screen.color.pnLoc : screen.gray.pnLoc;
	CGContextFlush(context);
	const auto* regionPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
	const size_t regionPixelBytes = CGBitmapContextGetBytesPerRow(context) *
		CGBitmapContextGetHeight(context);
	const std::vector<uint8_t> beforeRegionPixels(regionPixels, regionPixels + regionPixelBytes);
	if (screen.IsColor()) screen.color.pnVis = 0;
	else screen.gray.pnVis = 0;
	const uint32_t regionA = regionCall("NewRgn");
	const uint32_t regionB = regionCall("NewRgn");
	auto* regionRect = static_cast<Common::Allocator&>(allocator).Allocate<InterfaceLib::Rect>("region test rect");
	const uint32_t regionRectAddress = allocator.ToIntPtr(regionRect);
	regionRect->left = 10; regionRect->top = 12;
	regionRect->right = 30; regionRect->bottom = 32;
	regionCall("OpenRgn");
	if ((screen.IsColor() ? screen.color.pnVis.Get() : screen.gray.pnVis.Get()) != -1)
		return 169;
	regionCall("FrameRect", regionRectAddress);
	regionRect->left = 15; regionRect->top = 17;
	regionRect->right = 25; regionRect->bottom = 27;
	regionCall("FrameRect", regionRectAddress);
	regionCall("CloseRgn", regionA);
	if ((screen.IsColor() ? screen.color.pnVis.Get() : screen.gray.pnVis.Get()) != 0)
		return 170;
	CGContextFlush(context);
	if (std::memcmp(regionPixels, beforeRegionPixels.data(), regionPixelBytes) != 0)
		return 177;
	const uint32_t regionData = allocator.ToPointer<Common::UInt32>(regionA)->Get();
	const auto* recordedBytes = allocator.ToPointer<const uint8_t>(regionData);
	const size_t regionSize = (size_t(recordedBytes[0]) << 8) | recordedBytes[1];
	classic_region::Region recorded;
	if (!classic_region::decode({recordedBytes, regionSize}, recorded) ||
			!classic_region::contains_point(recorded, 11, 13) ||
			classic_region::contains_point(recorded, 16, 18) ||
			classic_region::contains_point(recorded, 31, 13))
		return 171;
	regionCall("SetRectRgn", regionB, 10, 12, 30, 32);
	regionCall("DiffRgn", regionB, regionA, regionB);
	if (!regionCall("PtInRgn", (uint32_t(18) << 16) | 16, regionB) ||
			regionCall("PtInRgn", (uint32_t(13) << 16) | 11, regionB))
		return 172;
	regionCall("OpenRgn");
	regionCall("MoveTo", 5, 6);
	regionCall("LineTo", 15, 6);
	regionCall("LineTo", 15, 16);
	regionCall("LineTo", 5, 16);
	regionCall("LineTo", 5, 6);
	regionCall("CloseRgn", regionA);
	if (!regionCall("PtInRgn", (uint32_t(7) << 16) | 6, regionA) ||
			regionCall("PtInRgn", (uint32_t(16) << 16) | 6, regionA))
		return 173;
	regionCall("OpenRgn");
	bool rejectedDiagonal = false;
	try {
		regionCall("LineTo", 7, 8);
	} catch (const std::runtime_error&) {
		rejectedDiagonal = true;
	}
	if (!rejectedDiagonal) return 174;
	regionCall("CloseRgn", regionA);
	if (!regionCall("EmptyRgn", regionA)) return 175;
	regionCall("DisposeRgn", regionA);
	regionCall("DisposeRgn", regionB);
	allocator.Deallocate(regionRect);
	if (screen.IsColor()) screen.color.pnVis = vis;
	else screen.gray.pnVis = vis;
	if (screen.IsColor()) screen.color.pnLoc = penLocation;
	else screen.gray.pnLoc = penLocation;
	InterfaceLib::Rect roundBounds{};
	roundBounds.right = 32;
	roundBounds.bottom = 32;
	auto& roundPort = globals->grafPorts.AllocateColorGrafPort(roundBounds);
	globals->grafPorts.SetCurrentPort(roundPort);
	if (roundPort.color.pnSize.h.Get() != 1 || roundPort.color.pnSize.v.Get() != 1 ||
			roundPort.color.pnMode.Get() != 8 || roundPort.color.pnLoc.h.Get() != 0 ||
			roundPort.color.pnLoc.v.Get() != 0)
		return 188;
	roundPort.color.pnSize.h = 2;
	roundPort.color.pnSize.v = 3;
	roundPort.color.pnMode = 8;
	roundPort.color.pnVis = 0;
	roundPort.color.rgbFgColor.red = 0;
	roundPort.color.rgbFgColor.green = 0;
	roundPort.color.rgbFgColor.blue = 0;
	roundPort.color.rgbBgColor.red = 65535;
	roundPort.color.rgbBgColor.green = 65535;
	roundPort.color.rgbBgColor.blue = 65535;
	CGContextRef roundContext = globals->grafPorts.ContextOfGrafPort(roundPort);
	CGContextSetRGBFillColor(roundContext, 1, 1, 1, 1);
	CGContextFillRect(roundContext, CGRectMake(0, 0, 32, 32));
	auto* roundRect = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::Rect>("rounded rectangle test");
	roundRect->left = 4; roundRect->top = 4;
	roundRect->right = 28; roundRect->bottom = 24;
	const uint32_t roundAddress = allocator.ToIntPtr(roundRect);
	globals->grafPorts.BeginUpdate(roundPort, {CGRectMake(0, 0, 32, 32)});
	regionCall("FrameRoundRect", roundAddress, 12, 8);
	globals->grafPorts.EndUpdate(roundPort);
	CGContextFlush(roundContext);
	const auto* roundPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(roundContext));
	const size_t roundStride = CGBitmapContextGetBytesPerRow(roundContext);
	auto roundPixel = [&](int x, int y) { return roundPixels + y * roundStride + x * 4; };
	if (roundPixel(4, 4)[1] != 255 || roundPixel(15, 4)[1] != 0 ||
			roundPixel(15, 6)[1] != 0 || roundPixel(15, 7)[1] != 255 ||
			roundPixel(4, 14)[1] != 0 || roundPixel(5, 14)[1] != 0 ||
			roundPixel(6, 14)[1] != 255 || roundPixel(15, 23)[1] != 0 ||
			roundPort.color.pnLoc.h.Get() != 0 || roundPort.color.pnLoc.v.Get() != 0)
		return 182;
	CGContextSetRGBFillColor(roundContext, 1, 1, 1, 1);
	CGContextFillRect(roundContext, CGRectMake(0, 0, 32, 32));
	globals->grafPorts.BeginUpdate(roundPort, {CGRectMake(0, 0, 32, 32)});
	regionCall("FrameRoundRect", roundAddress, 0, 0);
	globals->grafPorts.EndUpdate(roundPort);
	CGContextFlush(roundContext);
	if (roundPixel(4, 4)[1] != 0 || roundPixel(6, 7)[1] != 255)
		return 190;
	bool rejectedRoundAddress = false;
	try { regionCall("FrameRoundRect", 0, 12, 8); }
	catch (const std::invalid_argument&) { rejectedRoundAddress = true; }
	if (!rejectedRoundAddress) return 191;
	CGContextSetRGBFillColor(roundContext, 1, 1, 1, 1);
	CGContextFillRect(roundContext, CGRectMake(0, 0, 32, 32));
	InterfaceLib::Pattern striped{};
	std::fill(std::begin(striped.pat), std::end(striped.pat), 0xaa);
	globals->penPatterns[allocator.ToIntPtr(&roundPort)] = striped;
	globals->grafPorts.BeginUpdate(roundPort, {CGRectMake(10, 25, 4, 3)});
	regionCall("FrameRoundRect", roundAddress, 12, 8);
	globals->grafPorts.EndUpdate(roundPort);
	CGContextFlush(roundContext);
	if (roundPixel(9, 5)[1] != 255 || roundPixel(14, 5)[1] != 255 ||
			roundPixel(10, 5)[1] == roundPixel(11, 5)[1])
		return 183;
	roundPort.color.pnVis = -1;
	CGContextSetRGBFillColor(roundContext, 1, 1, 1, 1);
	CGContextFillRect(roundContext, CGRectMake(0, 0, 32, 32));
	regionCall("FrameRoundRect", roundAddress, 12, 8);
	CGContextFlush(roundContext);
	if (roundPixel(15, 4)[1] != 255) return 184;
	roundPort.color.pnVis = 0;
	roundPort.color.pnSize.h = 0;
	regionCall("FrameRoundRect", roundAddress, 12, 8);
	if (roundPixel(15, 4)[1] != 255) return 185;
	roundPort.color.pnSize.h = 2;
	roundPort.color.pnMode = 10;
	bool rejectedRoundMode = false;
	try { regionCall("FrameRoundRect", roundAddress, 12, 8); }
	catch (const std::runtime_error&) { rejectedRoundMode = true; }
	if (!rejectedRoundMode) return 186;
	roundPort.color.pnMode = 8;
	regionCall("OpenRgn");
	bool rejectedRoundRegion = false;
	try { regionCall("FrameRoundRect", roundAddress, 12, 8); }
	catch (const std::runtime_error&) { rejectedRoundRegion = true; }
	const uint32_t roundRegion = regionCall("NewRgn");
	regionCall("CloseRgn", roundRegion);
	regionCall("DisposeRgn", roundRegion);
	if (!rejectedRoundRegion) return 187;
	globals->penPatterns.erase(allocator.ToIntPtr(&roundPort));
	allocator.Deallocate(roundRect);
	globals->grafPorts.SetCurrentPort(screen);
	globals->grafPorts.DestroyGrafPort(roundPort);
	CGContextFillRect(context, CGRectMake(1, 1, 1, 1));
	CGContextSetLineWidth(context, 2);
	CGContextMoveToPoint(context, 1, 4);
	CGContextAddLineToPoint(context, 7, 4);
	CGContextStrokePath(context);
	CGContextFlush(context);
	const auto* pixels = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
	const size_t stride = CGBitmapContextGetBytesPerRow(context);
	const size_t height = CGBitmapContextGetHeight(context);
	const uint8_t* fill = pixels + (height - 2) * stride + 4;
	const uint8_t* stroke = pixels + (height - 5) * stride + 4 * 4;
	if (fill[1] < 220 || fill[1] > 222 || fill[2] < 8 || fill[2] > 9 ||
			fill[3] < 6 || fill[3] > 7 ||
			stroke[1] < 220 || stroke[1] > 222 || stroke[2] < 8 || stroke[2] > 9 ||
			stroke[3] < 6 || stroke[3] > 7)
		return 12;

	color->red = 0x1234;
	color->green = 0x5678;
	color->blue = 0x9abc;
	state.r3 = colorAddress;
	rgbForeColor(globals, &state);
	color->red = 0;
	state.r3 = colorAddress;
	getForeColor(globals, &state);
	if (color->red.Get() != 0x1234 || color->green.Get() != 0x5678 ||
			color->blue.Get() != 0x9abc)
		return 13;

	color->red = 0x3456;
	color->green = 0x789a;
	color->blue = 0xbcde;
	state.r3 = colorAddress;
	rgbBackColor(globals, &state);
	color->red = 0;
	state.r3 = colorAddress;
	getBackColor(globals, &state);
	if (color->red.Get() != 0x3456 || color->green.Get() != 0x789a ||
			color->blue.Get() != 0xbcde)
		return 19;
	constexpr uint32_t readOnlyAddress = 0x30000000;
	if (!memory.map(readOnlyAddress, GuestMemory::kPageSize,
			GuestMemory::kRead | GuestMemory::kWrite) ||
			!memory.copy_out(readOnlyAddress, color, sizeof(*color)) ||
			!memory.protect(readOnlyAddress, GuestMemory::kPageSize, GuestMemory::kRead))
		return 26;
	state.r3 = readOnlyAddress;
	rgbBackColor(globals, &state);
	rejected = false;
	try {
		getBackColor(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected)
		return 27;
	memory.unmap(readOnlyAddress, GuestMemory::kPageSize);
	for (const auto call : {getBackColor, rgbBackColor}) {
		for (uint32_t address : {uint32_t(0), uint32_t(0xfffffffe)}) {
			state.r3 = address;
			rejected = false;
			try {
				call(globals, &state);
			} catch (const std::invalid_argument&) {
				rejected = true;
			}
			if (!rejected)
				return 20;
		}
	}

	auto* rect = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::Rect>("QuickDraw test erase rectangle");
	rect->left = 10;
	rect->top = 10;
	rect->right = 11;
	rect->bottom = 11;
	globals->grafPorts.BeginUpdate(screen, {CGRectMake(0, 0,
		CGBitmapContextGetWidth(context), height)});
	state.r3 = allocator.ToIntPtr(rect);
	eraseRect(globals, &state);
	globals->grafPorts.EndUpdate(screen);
	const uint8_t* erased = pixels + 10 * stride + 10 * 4;
	if (erased[1] < 51 || erased[1] > 53 || erased[2] < 120 || erased[2] > 121 ||
			erased[3] < 188 || erased[3] > 189)
		return 21;
	CGContextFillRect(context, CGRectMake(12, 12, 1, 1));
	CGContextFlush(context);
	const uint8_t* afterErase = pixels + (height - 13) * stride + 12 * 4;
	if (afterErase[1] < 18 || afterErase[1] > 19 ||
			afterErase[2] < 86 || afterErase[2] > 87 ||
			afterErase[3] < 154 || afterErase[3] > 155)
		return 22;

	auto* gray = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::UGrafPort>("QuickDraw test gray port");
	globals->grafPorts.InitializeScreenGrayGrafPort(*gray);
	globals->grafPorts.SetCurrentPort(*gray);
	{
		auto& a = static_cast<Common::Allocator&>(allocator);
		auto* bits = a.Allocate<InterfaceLib::BitMap>("offscreen port bitmap");
		auto* data = a.Allocate("offscreen port pixels", 16);
		std::memset(data, 0xff, 16);
		bits->baseAddr = allocator.ToIntPtr(data);
		bits->rowBytes = 4;
		bits->bounds.left = 0; bits->bounds.top = 0;
		bits->bounds.right = 16; bits->bounds.bottom = 4;
		const auto savedBits = gray->gray.portBits;
		const auto savedBackground = gray->gray.bkColor.Get();
		const std::vector<uint8_t> screenBefore(pixels, pixels + stride * height);
		state.r3 = allocator.ToIntPtr(bits);
		setPortBits(globals, &state);
		gray->gray.bkColor = -1;
		rect->left = 2; rect->top = 1; rect->right = 6; rect->bottom = 3;
		state.r3 = allocator.ToIntPtr(rect);
		eraseRect(globals, &state);
		if (data[4] != 0xc3 || data[8] != 0xc3 ||
				data[0] != 0xff || data[6] != 0xff || data[10] != 0xff ||
				std::memcmp(pixels, screenBefore.data(), screenBefore.size()))
			return 220;
		auto* alias = a.Allocate<InterfaceLib::UGrafPort>("shared offscreen port");
		globals->grafPorts.InitializeScreenGrayGrafPort(*alias);
		globals->grafPorts.SetCurrentPort(*alias);
		state.r3 = allocator.ToIntPtr(bits);
		setPortBits(globals, &state);
		alias->gray.bkColor = -1;
		data[4] = 0xff;
		rect->left = 6; rect->top = 1; rect->right = 8; rect->bottom = 2;
		state.r3 = allocator.ToIntPtr(rect);
		eraseRect(globals, &state);
		if (data[4] != 0xfc || data[8] != 0xc3 ||
				std::memcmp(pixels, screenBefore.data(), screenBefore.size()))
			return 221;
		auto* copied = a.Allocate("offscreen copy pixels", 16);
		std::memset(copied, 0, 16);
		auto* target = a.Allocate<InterfaceLib::BitMap>("offscreen copy bitmap");
		*target = *bits;
		target->baseAddr = allocator.ToIntPtr(copied);
		auto* copyBounds = a.Allocate<InterfaceLib::Rect>("offscreen copy bounds");
		*copyBounds = bits->bounds;
		state.r3 = allocator.ToIntPtr(&gray->gray.portBits);
		state.r4 = allocator.ToIntPtr(target);
		state.r5 = state.r6 = allocator.ToIntPtr(copyBounds);
		state.r7 = state.r8 = 0;
		copyBits(globals, &state);
		if (copied[4] != 0xfc || copied[8] != 0xc3 ||
				copied[6] != 0 || copied[10] != 0)
			return 222;
		allocator.Deallocate(copyBounds);
		allocator.Deallocate(target);
		allocator.Deallocate(copied);
		globals->grafPorts.SetCurrentPort(*gray);
		*bits = savedBits;
		state.r3 = allocator.ToIntPtr(bits);
		setPortBits(globals, &state);
		gray->gray.bkColor = savedBackground;
		globals->grafPorts.DestroyGrafPort(*alias);
		allocator.Deallocate(alias);
		allocator.Deallocate(data);
		allocator.Deallocate(bits);
		rect->left = 10; rect->top = 10; rect->right = 11; rect->bottom = 11;
	}
	auto textAdvance = [](CGContextRef ctx) {
		const CGPoint previous = CGContextGetTextPosition(ctx);
		CGContextSaveGState(ctx);
		CGContextSetTextDrawingMode(ctx, kCGTextInvisible);
		CGContextSetTextPosition(ctx, 0, 0);
		const char sample[] = "Mixed widths";
		CGContextShowText(ctx, sample, sizeof(sample) - 1);
		const CGFloat advance = CGContextGetTextPosition(ctx).x;
		CGContextRestoreGState(ctx);
		CGContextSetTextPosition(ctx, previous.x, previous.y);
		return advance;
	};
	CGColorSpaceRef fontSpace = CGColorSpaceCreateDeviceRGB();
	CGContextRef fontReference = CGBitmapContextCreate(
		nullptr, 256, 32, 8, 1024, fontSpace, kCGImageAlphaNoneSkipFirst);
	CGColorSpaceRelease(fontSpace);
	if (!fontReference) return 57;
	CGFontRef chicago = CGFontCreateWithFontName(CFSTR("Chicago"));
	CGContextSelectFont(fontReference, chicago ? "Chicago" : "Geneva", 12,
		kCGEncodingMacRoman);
	if (chicago) CGFontRelease(chicago);
	if (std::abs(textAdvance(globals->grafPorts.ContextOfGrafPort(*gray)) -
			textAdvance(fontReference)) > 0.01) {
		std::fprintf(stderr, "gray port did not select its default font\n");
		return 57;
	}
	InterfaceLib::Rect fontBounds{};
	fontBounds.right = 256;
	fontBounds.bottom = 32;
	auto& fontPort = globals->grafPorts.AllocateColorGrafPort(fontBounds);
	globals->grafPorts.SetCurrentPort(fontPort);
	if (fontPort.color.txFont.Get() != 0 || fontPort.color.txSize.Get() != 12 ||
			std::abs(textAdvance(globals->grafPorts.ContextOfGrafPort(fontPort)) -
				textAdvance(fontReference)) > 0.01) {
		std::fprintf(stderr, "color port did not select its default font\n");
		return 58;
	}
	state.r3 = 20;
	textFont(globals, &state);
	state.r3 = 19;
	textSize(globals, &state);
	const CGFloat beforeResize = textAdvance(globals->grafPorts.ContextOfGrafPort(fontPort));
	globals->grafPorts.ResizeColorGrafPort(fontPort, fontBounds);
	if (std::abs(textAdvance(globals->grafPorts.ContextOfGrafPort(fontPort)) -
			beforeResize) > 0.01) {
		std::fprintf(stderr, "resizing a port changed its selected font\n");
		return 59;
	}
	globals->grafPorts.SetCurrentPort(*gray);
	globals->grafPorts.DestroyGrafPort(fontPort);
	allocator.Deallocate(&fontPort);
	CGContextRelease(fontReference);
	auto checkTextEditFont = [&](InterfaceLib::UGrafPort& port) {
		const bool isColor = port.IsColor();
		const int16_t oldFont = isColor ? port.color.txFont : port.gray.txFont;
		const int16_t oldSize = isColor ? port.color.txSize : port.gray.txSize;
		const int16_t oldMode = isColor ? port.color.txMode : port.gray.txMode;
		const auto oldFace = isColor ? port.color.style : port.gray.txFace;
		if (isColor) {
			port.color.txSize = 10;
			port.color.txMode = 1;
			port.color.style = InterfaceLib::Style::Bold;
		} else {
			port.gray.txSize = 10;
			port.gray.txMode = 1;
			port.gray.txFace = InterfaceLib::Style::Bold;
		}
		state.r3 = 2;
		textFont(globals, &state);
		if ((isColor ? port.color.txFont.Get() : port.gray.txFont.Get()) != 2)
			return false;
		CGFontRef originalFont = CGFontCreateWithFontName(CFSTR("New York"));
		if (const char* root = std::getenv("COCAINE_SYSROOT")) {
			const std::string path = std::string(root) +
				"/.cocaine/classix/fonts/New York.ttf";
			if (access(path.c_str(), F_OK) == 0 && !originalFont) {
				std::fprintf(stderr, "imported Classic font was not registered\n");
				return false;
			}
		}
		{
			CGContextRef selected = globals->grafPorts.ContextOfGrafPort(port);
			CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
			CGContextRef reference = CGBitmapContextCreate(
				nullptr, 256, 32, 8, 1024, space, kCGImageAlphaNoneSkipFirst);
			CGColorSpaceRelease(space);
			if (!selected || !reference)
				return false;
			const char sample[] = "Mixed widths";
			const CGPoint previous = CGContextGetTextPosition(selected);
			CGContextSaveGState(selected);
			CGContextSetTextDrawingMode(selected, kCGTextInvisible);
			CGContextSetTextPosition(selected, 0, 0);
			CGContextShowText(selected, sample, sizeof(sample) - 1);
			const CGFloat actual = CGContextGetTextPosition(selected).x;
			CGContextRestoreGState(selected);
			CGContextSetTextPosition(selected, previous.x, previous.y);
			CGContextSelectFont(reference, originalFont ? "New York" : "Times",
				10, kCGEncodingMacRoman);
			CGContextSetTextPosition(reference, 0, 0);
			CGContextShowText(reference, sample, sizeof(sample) - 1);
			const CGFloat expected = CGContextGetTextPosition(reference).x;
			CGContextRelease(reference);
			if (std::abs(actual - expected) > 0.01)
				return false;
		}
		if (originalFont)
			CGFontRelease(originalFont);
		state.r3 = allocator.ToIntPtr(rect);
		state.r4 = state.r3;
		teNew(globals, &state);
		const uint32_t handle = state.r3;
		const uint32_t record = memory.r32(handle);
		const bool matches = memory.r16(record + 74) == 2 &&
			memory.r16(record + 76) == 0x0100 &&
			memory.r16(record + 78) == 1 &&
			memory.r16(record + 80) == 10 &&
			memory.r16(record + 26) > 0 &&
			memory.r16(record + 24) >= memory.r16(record + 26) &&
			memory.r32(record + 82) == allocator.ToIntPtr(&port);
		state.r3 = handle;
		teDispose(globals, &state);
		if (isColor) {
			port.color.txSize = oldSize;
			port.color.txMode = oldMode;
			port.color.style = oldFace;
		} else {
			port.gray.txSize = oldSize;
			port.gray.txMode = oldMode;
			port.gray.txFace = oldFace;
		}
		state.r3 = static_cast<uint32_t>(oldFont);
		textFont(globals, &state);
		return matches;
	};
	if (!checkTextEditFont(*gray)) {
		std::fprintf(stderr, "TextEdit did not inherit gray port text settings\n");
		return 54;
	}
	state.r3 = 30;
	foreColor(globals, &state);
	state.r3 = colorAddress;
	getForeColor(globals, &state);
	if (color->red.Get() != 0xffff || color->green.Get() != 0xffff ||
			color->blue.Get() != 0xffff)
		return 14;
	state.r3 = 205;
	foreColor(globals, &state);
	state.r3 = colorAddress;
	getForeColor(globals, &state);
	if (color->red.Get() != 0xdddd || color->green.Get() != 0x0808 ||
			color->blue.Get() != 0x0606)
		return 16;
	state.r3 = 205;
	backColor(globals, &state);
	state.r3 = colorAddress;
	getBackColor(globals, &state);
	if (color->red.Get() != 0xdddd || color->green.Get() != 0x0808 ||
			color->blue.Get() != 0x0606)
		return 23;
	CGContextRef grayContext = globals->grafPorts.ContextOfGrafPort(*gray);
	globals->grafPorts.BeginUpdate(*gray, {CGRectMake(0, 0,
		CGBitmapContextGetWidth(grayContext), CGBitmapContextGetHeight(grayContext))});
	state.r3 = allocator.ToIntPtr(rect);
	eraseRect(globals, &state);
	globals->grafPorts.EndUpdate(*gray);
	if (erased[1] != 0xdd || erased[2] != 0x08 || erased[3] != 0x06)
		return 24;
	state.r3 = 33;
	foreColor(globals, &state);
	state.r3 = colorAddress;
	getForeColor(globals, &state);
	if (color->red.Get() || color->green.Get() || color->blue.Get())
		return 15;
	globals->grafPorts.SetCurrentPort(screen);
	state.r3 = colorAddress;
	getForeColor(globals, &state);
	if (color->red.Get() != 0x1234 || color->green.Get() != 0x5678 ||
			color->blue.Get() != 0x9abc)
		return 17;
	state.r3 = colorAddress;
	getBackColor(globals, &state);
	if (color->red.Get() != 0x3456 || color->green.Get() != 0x789a ||
			color->blue.Get() != 0xbcde)
		return 25;

	auto* visible = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::MacRegion>("SetOrigin test visible region");
	auto* visibleHandle = static_cast<Common::Allocator&>(allocator)
		.Allocate<Common::UInt32>("SetOrigin test region handle");
	visible->rgnSize = sizeof(*visible);
	visible->rgnBBox.top = 0;
	visible->rgnBBox.left = 0;
	visible->rgnBBox.bottom = 3;
	visible->rgnBBox.right = 4;
	visibleHandle->Set(allocator.ToIntPtr(visible));
	screen.color.visRgn.Set(allocator.ToIntPtr(visibleHandle));
	screen.color.pnLoc.h = 4;
	screen.color.pnLoc.v = 7;
	const auto originalBounds = screen.color.portRect;
	const uint32_t pixMapAddress =
		allocator.ToPointer<Common::UInt32>(screen.color.portPixMap.Get())->Get();
	auto* pixMap = allocator.ToPointer<InterfaceLib::PixMap>(pixMapAddress);
	const auto originalPixels = pixMap->bounds;
	globals->grafPorts.SetClipRect(screen, CGRectMake(10, height - 22, 2, 2));
	state.r3 = 10;
	state.r4 = 20;
	setOrigin(globals, &state);
	if (screen.color.portRect.left.Get() != 10 ||
			screen.color.portRect.top.Get() != 20 ||
			screen.color.portRect.right.Get() != originalBounds.right.Get() + 10 ||
			screen.color.portRect.bottom.Get() != originalBounds.bottom.Get() + 20 ||
			pixMap->bounds.left.Get() != originalPixels.left.Get() + 10 ||
			pixMap->bounds.top.Get() != originalPixels.top.Get() + 20 ||
			visible->rgnBBox.left.Get() != 10 || visible->rgnBBox.top.Get() != 20 ||
			visible->rgnBBox.right.Get() != 14 || visible->rgnBBox.bottom.Get() != 23 ||
			screen.color.pnLoc.h.Get() != 4 || screen.color.pnLoc.v.Get() != 7)
		return 28;
	rect->left = 11;
	rect->top = 21;
	rect->right = 12;
	rect->bottom = 22;
	globals->grafPorts.BeginUpdate(screen, {CGRectMake(10, height - 22, 2, 2)});
	state.r3 = allocator.ToIntPtr(rect);
	eraseRect(globals, &state);
	const CGRect dirty = globals->grafPorts.EndUpdate(screen);
	const uint8_t* shiftedPixel = pixels + stride + 4;
	if (shiftedPixel[1] < 51 || shiftedPixel[1] > 53 ||
			shiftedPixel[2] < 120 || shiftedPixel[2] > 121 ||
			shiftedPixel[3] < 188 || shiftedPixel[3] > 189 ||
			dirty.origin.x != 1 || dirty.origin.y != height - 2 ||
			dirty.size.width != 1 || dirty.size.height != 1) {
		std::fprintf(stderr, "SetOrigin pixel=(%u,%u,%u) dirty=(%.0f,%.0f,%.0f,%.0f) height=%zu\n",
			shiftedPixel[1], shiftedPixel[2], shiftedPixel[3], dirty.origin.x,
			dirty.origin.y, dirty.size.width, dirty.size.height, height);
		return 29;
	}
	state.r3 = 15;
	state.r4 = static_cast<uint32_t>(-3);
	setOrigin(globals, &state);
	if (screen.color.portRect.left.Get() != 15 || screen.color.portRect.top.Get() != -3 ||
			visible->rgnBBox.left.Get() != 15 || visible->rgnBBox.top.Get() != -3)
		return 30;
	color->red = 0;
	color->green = 0xffff;
	color->blue = 0;
	state.r3 = colorAddress;
	rgbBackColor(globals, &state);
	globals->grafPorts.SetClipRect(screen, CGRectMake(15, height, 3, 3));
	globals->grafPorts.BeginUpdate(screen, {CGRectMake(15, height, 3, 3)});
	state.r3 = 16;
	state.r4 = static_cast<uint32_t>(-2);
	setOrigin(globals, &state);
	rect->left = 17;
	rect->top = -1;
	rect->right = 18;
	rect->bottom = 0;
	state.r3 = allocator.ToIntPtr(rect);
	eraseRect(globals, &state);
	const uint8_t* clippedPixel = pixels + stride + 2 * 4;
	const uint8_t clippedBefore[] = {clippedPixel[1], clippedPixel[2], clippedPixel[3]};
	rect->left = 18;
	rect->right = 19;
	eraseRect(globals, &state);
	const CGRect activeDirty = globals->grafPorts.EndUpdate(screen);
	if (activeDirty.origin.x != 1 || activeDirty.origin.y != height - 2 ||
			activeDirty.size.width != 2 || activeDirty.size.height != 1 ||
			shiftedPixel[1] != 0 || shiftedPixel[2] != 255 || shiftedPixel[3] != 0 ||
			clippedPixel[1] != clippedBefore[0] || clippedPixel[2] != clippedBefore[1] ||
			clippedPixel[3] != clippedBefore[2])
		return 33;
	state.r3 = 32767;
	state.r4 = 0;
	rejected = false;
	try {
		setOrigin(globals, &state);
	} catch (const std::overflow_error&) {
		rejected = true;
	}
	if (!rejected || screen.color.portRect.left.Get() != 16 ||
			visible->rgnBBox.left.Get() != 16)
		return 31;
	visible->rgnSize = 9;
	state.r3 = 17;
	state.r4 = 0;
	rejected = false;
	try {
		setOrigin(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected || screen.color.portRect.left.Get() != 16)
		return 34;
	globals->grafPorts.SetCurrentPort(*gray);
	state.r3 = static_cast<uint32_t>(-11);
	state.r4 = 2;
	setOrigin(globals, &state);
	if (gray->gray.portRect.left.Get() != -11 || gray->gray.portRect.top.Get() != 2 ||
			gray->gray.portBits.bounds.left.Get() != -11 ||
			gray->gray.portBits.bounds.top.Get() != 2)
		return 32;
	globals->grafPorts.SetClipRect(*gray, CGRectMake(-11, height - 4, 2, 2));
	globals->grafPorts.BeginUpdate(*gray, {CGRectMake(-11, height - 4, 2, 2)});
	rect->left = -10;
	rect->right = -9;
	rect->top = 3;
	rect->bottom = 4;
	state.r3 = allocator.ToIntPtr(rect);
	eraseRect(globals, &state);
	globals->grafPorts.EndUpdate(*gray);
	if (shiftedPixel[1] != 0xdd || shiftedPixel[2] != 0x08 || shiftedPixel[3] != 0x06)
		return 39;

	InterfaceLib::Rect worldBounds{};
	worldBounds.left = 5;
	worldBounds.top = 7;
	worldBounds.right = 25;
	worldBounds.bottom = 27;
	auto& world = globals->grafPorts.AllocateColorGrafPort(worldBounds);
	CGContextRef worldContext = globals->grafPorts.ContextOfGrafPort(world);
	CGContextSetRGBFillColor(worldContext, 1, 0, 0, 1);
	CGContextFillRect(worldContext, CGRectMake(5, 12, 1, 1));
	CGContextFlush(worldContext);
	const auto* worldPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(worldContext));
	if (worldPixels[1] != 255 || worldPixels[2] != 0 || worldPixels[3] != 0)
		return 37;
	InterfaceLib::Rect copyBounds{};
	copyBounds.right = 8;
	copyBounds.bottom = 8;
	auto& copyDestination = globals->grafPorts.AllocateColorGrafPort(copyBounds);
	globals->grafPorts.SetCurrentPort(copyDestination);
	CGContextRef copyContext = globals->grafPorts.ContextOfGrafPort(copyDestination);
	auto* copyRects = static_cast<Common::Allocator&>(allocator)
		.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>("CopyBits rectangles", 1);
	copyRects[0].left = 5; copyRects[0].top = 7;
	copyRects[0].right = 6; copyRects[0].bottom = 8;
	copyRects[1].left = 2; copyRects[1].top = 1;
	copyRects[1].right = 4; copyRects[1].bottom = 3;
	globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
	state.r3 = allocator.ToIntPtr(&world.gray.portBits);
	state.r4 = allocator.ToIntPtr(&copyDestination.gray.portBits);
	state.r5 = allocator.ToIntPtr(&copyRects[0]);
	state.r6 = allocator.ToIntPtr(&copyRects[1]);
	state.r7 = 0;
	state.r8 = 0;
	copyBits(globals, &state);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	const auto* copiedPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(copyContext));
	const size_t copiedStride = CGBitmapContextGetBytesPerRow(copyContext);
	const uint8_t* copied = copiedPixels + copiedStride + 2 * 4;
	const uint8_t* outsideCopy = copiedPixels + copiedStride + 4 * 4;
	if (copied[1] != 255 || copied[2] != 0 || copied[3] != 0 ||
			outsideCopy[1] != 255 || outsideCopy[2] != 255 || outsideCopy[3] != 255) {
		std::fprintf(stderr, "CopyBits did not scale registered port pixels correctly\n");
		return 118;
	}
	PPCVM::MachineState eraseState{};
	eraseState.r3 = allocator.ToIntPtr(&copyRects[1]);
	globals->grafPorts.SetClipRect(copyDestination, CGRectZero);
	globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
	eraseRect(globals, &eraseState);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	if (copied[1] != 255 || copied[2] != 0 || copied[3] != 0) {
		std::fprintf(stderr, "An empty guest clip allowed drawing\n");
		return 190;
	}
	globals->grafPorts.SetClipRect(copyDestination, CGRectMake(0, 0, 8, 8));
	globals->grafPorts.BeginUpdate(copyDestination, {});
	eraseRect(globals, &eraseState);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	if (copied[1] != 255 || copied[2] != 0 || copied[3] != 0) {
		std::fprintf(stderr, "An empty update clip allowed drawing\n");
		return 190;
	}
	globals->grafPorts.SetClipRects(copyDestination, {CGRectMake(0, 0, 8, 8)}, {}, true);
	globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
	eraseRect(globals, &eraseState);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	if (copied[1] != 255 || copied[2] != 0 || copied[3] != 0) {
		std::fprintf(stderr, "An empty visible clip allowed drawing\n");
		return 190;
	}
	globals->grafPorts.SetCurrentPort(world);
	globals->grafPorts.SetClipRect(world, CGRectZero);
	globals->grafPorts.SetClipRect(copyDestination, CGRectZero);
	const bool emptyClipBefore = CGRectIsEmpty(CGContextGetClipBoundingBox(copyContext));
	const auto noncurrentTransform = CGContextGetCTM(copyContext);
	copyRects[1].left = 0; copyRects[1].top = 0;
	copyRects[1].right = 2; copyRects[1].bottom = 2;
	globals->grafPorts.BeginUpdate(copyDestination, {});
	copyBits(globals, &state);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	if (copiedPixels[1] != 255 || copiedPixels[2] != 0 || copiedPixels[3] != 0 ||
			&globals->grafPorts.GetCurrentPort() != &world ||
			qd->thePort.Get() != allocator.ToIntPtr(&world) ||
			!CGAffineTransformEqualToTransform(noncurrentTransform, CGContextGetCTM(copyContext)) ||
			!CGRectIsEmpty(CGContextGetClipBoundingBox(copyContext))) {
		std::fprintf(stderr,
			"CopyBits non-current destination: pixel=%u,%u,%u current=%d qdPort=%d transform=%d emptyClip=%d before=%d\n",
			copiedPixels[1], copiedPixels[2], copiedPixels[3],
			&globals->grafPorts.GetCurrentPort() == &world,
			qd->thePort.Get() == allocator.ToIntPtr(&world),
			CGAffineTransformEqualToTransform(noncurrentTransform, CGContextGetCTM(copyContext)),
			CGRectIsEmpty(CGContextGetClipBoundingBox(copyContext)), emptyClipBefore);
		return 190;
	}
	globals->grafPorts.SetClipRect(world, CGRectMake(5, -7, 20, 20));
	globals->grafPorts.SetClipRect(copyDestination, CGRectMake(0, 0, 8, 8));
	globals->grafPorts.SetCurrentPort(copyDestination);
	const uint32_t copyMask = regionCall("NewRgn");
	const uint32_t copyMaskPart = regionCall("NewRgn");
	regionCall("SetRectRgn", copyMask, 0, 5, 1, 7);
	regionCall("SetRectRgn", copyMaskPart, 3, 5, 4, 7);
	regionCall("UnionRgn", copyMask, copyMaskPart, copyMask);
	copyRects[1].left = 0; copyRects[1].top = 5;
	copyRects[1].right = 4; copyRects[1].bottom = 7;
	state.r8 = copyMask;
	globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 1, 4, 2)});
	copyBits(globals, &state);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	const uint8_t* maskRow = copiedPixels + copiedStride * 5;
	if (maskRow[1] != 255 || maskRow[2] != 0 || maskRow[3] != 0 ||
			maskRow[5] != 255 || maskRow[6] != 255 || maskRow[7] != 255 ||
			maskRow[13] != 255 || maskRow[14] != 0 || maskRow[15] != 0) {
		std::fprintf(stderr, "CopyBits did not preserve holes in its region mask\n");
		return 191;
	}
	regionCall("DisposeRgn", copyMask);
	regionCall("DisposeRgn", copyMaskPart);
	state.r8 = 0;
	copyRects[1].top = 1; copyRects[1].bottom = 3;
	auto* copyPixMap = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::BitMap>("CopyBits GWorld PixMap");
	const uint32_t copyPixMapAddress = allocator.ToIntPtr(copyPixMap);
	globals->gworldPixMapPorts[copyPixMapAddress] = allocator.ToIntPtr(&world);
	copyRects[1].left = 5; copyRects[1].right = 7;
	globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
	state.r3 = copyPixMapAddress;
	copyBits(globals, &state);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	const uint8_t* copiedGWorld = copiedPixels + copiedStride + 5 * 4;
	if (copiedGWorld[1] != 255 || copiedGWorld[2] != 0 || copiedGWorld[3] != 0)
		return 120;
	globals->gworldPixMapPorts.erase(copyPixMapAddress);
	allocator.Deallocate(copyPixMap);
	{
		auto& a = static_cast<Common::Allocator&>(allocator);
		auto* worldOut = a.Allocate<Common::UInt32>("direct GWorld output");
		auto* bounds = a.Allocate<InterfaceLib::Rect>("direct GWorld bounds");
		*bounds = copyBounds;
		auto* colors = a.AllocateVariableSize<InterfaceLib::ColorTable, InterfaceLib::ColorSpec>(
			"direct GWorld colors", 256);
		auto* colorsHandle = a.Allocate<Common::UInt32>("direct GWorld color handle");
		colors->count = 255;
		colors->flags = 0;
		for (int i = 0; i < 256; ++i) {
			colors->table[i].value = i;
			colors->table[i].rgb.red = i == 1 ? 0xffff : 0;
			colors->table[i].rgb.green = 0;
			colors->table[i].rgb.blue = i == 2 ? 0xffff : 0;
		}
		colorsHandle->Set(allocator.ToIntPtr(colors));
		state.r3 = allocator.ToIntPtr(worldOut); state.r4 = 8;
		state.r5 = allocator.ToIntPtr(bounds); state.r6 = allocator.ToIntPtr(colorsHandle);
		state.r7 = 0; state.r8 = 0;
		newGWorld(globals, &state);
		if (state.r3 != 0 || !worldOut->Get()) return 192;
		const uint32_t directWorld = worldOut->Get();
		state.r3 = directWorld;
		getGWorldPixMap(globals, &state);
		const uint32_t mapHandle = state.r3;
		const uint32_t mapAddress = allocator.ToPointer<Common::UInt32>(mapHandle)->Get();
		state.r3 = mapHandle;
		getPixBaseAddr(globals, &state);
		auto* directPixels = allocator.ToPointer<uint8_t>(state.r3);
		directPixels[0] = 1;
		globals->grafPorts.SetCurrentPort(copyDestination);
		copyRects[0].left = 0; copyRects[0].top = 0;
		copyRects[0].right = 2; copyRects[0].bottom = 1;
		copyRects[1] = copyRects[0];
		state.r3 = mapAddress;
		state.r4 = allocator.ToIntPtr(&copyDestination.gray.portBits);
		state.r5 = allocator.ToIntPtr(&copyRects[0]);
		state.r6 = allocator.ToIntPtr(&copyRects[1]);
		state.r7 = 0; state.r8 = 0;
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyBits(globals, &state);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		if (copiedPixels[1] != 255 || copiedPixels[2] != 0 || copiedPixels[3] != 0) {
			std::fprintf(stderr, "CopyBits ignored direct GWorld pixel writes\n");
			return 192;
		}
		globals->grafPorts.SetCurrentPort(*allocator.ToPointer<InterfaceLib::UGrafPort>(directWorld));
		auto* bg = a.Allocate<InterfaceLib::RGBColor>("direct GWorld background");
		bg->red = 0; bg->green = 0; bg->blue = 0xffff;
		state.r3 = allocator.ToIntPtr(bg);
		rgbBackColor(globals, &state);
		state.r3 = allocator.ToIntPtr(&copyRects[0]);
		auto& directPort = *allocator.ToPointer<InterfaceLib::UGrafPort>(directWorld);
		globals->grafPorts.BeginUpdate(directPort, {CGRectMake(0, 0, 8, 8)});
		eraseRect(globals, &state);
		globals->grafPorts.EndUpdate(directPort);
		if (directPixels[0] != 2 || directPixels[1] != 2) {
			std::fprintf(stderr, "QuickDraw did not update GWorld pixel memory\n");
			return 193;
		}
		directPixels[0] = 1;
		globals->grafPorts.SetCurrentPort(copyDestination);
		state.r3 = mapAddress;
		state.r4 = allocator.ToIntPtr(&copyDestination.gray.portBits);
		state.r5 = allocator.ToIntPtr(&copyRects[0]);
		state.r6 = allocator.ToIntPtr(&copyRects[1]);
		state.r7 = 0; state.r8 = 0;
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyBits(globals, &state);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		if (copiedPixels[1] != 255 || copiedPixels[2] != 0 || copiedPixels[3] != 0 ||
		    copiedPixels[5] != 0 || copiedPixels[6] != 0 || copiedPixels[7] != 255) {
			std::fprintf(stderr, "GWorld direct and QuickDraw pixels did not compose\n");
			return 194;
		}
		copyRects[1].left = 2; copyRects[1].right = 4;
		copyRects[1].top = 1; copyRects[1].bottom = 2;
		state.r3 = allocator.ToIntPtr(&copyDestination.gray.portBits);
		state.r4 = mapAddress;
		copyBits(globals, &state);
		if (directPixels[10] != 1 || directPixels[11] != 2) {
			std::fprintf(stderr, "CopyBits did not write the GWorld pixel memory\n");
			return 195;
		}
		globals->grafPorts.SetCurrentPort(directPort);
		state.r3 = 2; state.r4 = 1; state.r5 = allocator.ToIntPtr(bg);
		getCPixel(globals, &state);
		if (bg->red.Get() != 0xffff || bg->green.Get() != 0 || bg->blue.Get() != 0) {
			std::fprintf(stderr, "GetCPixel ignored the GWorld pixel memory\n");
			return 196;
		}
		globals->grafPorts.SetCurrentPort(copyDestination);
		state.r3 = directWorld;
		disposeGWorld(globals, &state);
		for (int i = 0; i < 256; ++i) {
			const uint16_t component = (255 - i) * 257;
			colors->table[i].rgb.red = component;
			colors->table[i].rgb.green = component;
			colors->table[i].rgb.blue = component;
		}
		colors->table[235].rgb.red = 0;
		colors->table[235].rgb.green = 0;
		colors->table[235].rgb.blue = 0;
		colors->table[50].rgb.red = 0;
		bounds->bottom = 312;
		state.r3 = allocator.ToIntPtr(worldOut); state.r4 = 8;
		state.r5 = allocator.ToIntPtr(bounds); state.r6 = allocator.ToIntPtr(colorsHandle);
		state.r7 = 0; state.r8 = 0;
		newGWorld(globals, &state);
		if (state.r3 != 0 || !worldOut->Get()) return 197;
		const uint32_t xorWorld = worldOut->Get();
		state.r3 = xorWorld;
		getGWorldPixMap(globals, &state);
		getPixBaseAddr(globals, &state);
		auto* xorPixels = allocator.ToPointer<uint8_t>(state.r3);
		xorPixels += 174 * 8;
		std::fill(xorPixels, xorPixels + 8, 0x35);
		auto& xorPort = *allocator.ToPointer<InterfaceLib::UGrafPort>(xorWorld);
		globals->grafPorts.SetCurrentPort(xorPort);
		bg->red = 0; bg->green = 0; bg->blue = 0;
		state.r3 = allocator.ToIntPtr(bg); rgbForeColor(globals, &state);
		state.r3 = allocator.ToIntPtr(bg); color2Index(globals, &state);
		if (state.r3 != 255) {
			std::fprintf(stderr, "Color2Index selected unexpected duplicate black: %u\n", state.r3);
			return 202;
		}
		bg->red = 0xffff; bg->green = 0xffff; bg->blue = 0xffff;
		state.r3 = allocator.ToIntPtr(bg); rgbBackColor(globals, &state);
		auto* xorPattern = a.Allocate<InterfaceLib::Pattern>("pattern XOR");
		std::fill(xorPattern->pat, xorPattern->pat + 8, 0xaa);
		state.r3 = allocator.ToIntPtr(xorPattern); penPat(globals, &state);
		state.r3 = 10; penMode(globals, &state);
		copyRects[0].left = 0; copyRects[0].top = 174;
		copyRects[0].right = 4; copyRects[0].bottom = 175;
		globals->grafPorts.SetClipRect(xorPort, CGRectMake(0, 137, 3, 1));
		state.r3 = allocator.ToIntPtr(&copyRects[0]);
		paintRect(globals, &state);
		if (xorPixels[0] != 0xca || xorPixels[1] != 0x35 ||
		    xorPixels[2] != 0xca || xorPixels[3] != 0x35) {
			std::fprintf(stderr, "pattern XOR did not preserve the image or clip: %02x %02x %02x %02x\n",
				xorPixels[0], xorPixels[1], xorPixels[2], xorPixels[3]);
			return 198;
		}
		paintRect(globals, &state);
		if (xorPixels[0] != 0x35 || xorPixels[1] != 0x35 ||
		    xorPixels[2] != 0x35 || xorPixels[3] != 0x35) {
			std::fprintf(stderr, "repeated pattern XOR did not restore the image\n");
			return 199;
		}
		penNormal(globals, &state);
		state.r3 = allocator.ToIntPtr(&copyRects[0]);
		paintRect(globals, &state);
		const auto& normalColor = colors->table[xorPixels[0]].rgb;
		if (normalColor.red.Get() != 0 || normalColor.green.Get() != 0 ||
		    normalColor.blue.Get() != 0 || xorPixels[1] != xorPixels[0] ||
		    xorPixels[2] != xorPixels[0] || xorPixels[3] != 0x35) {
			std::fprintf(stderr, "PenNormal did not restore the solid pen pattern\n");
			return 200;
		}
		globals->grafPorts.SetCurrentPort(copyDestination);
		state.r3 = xorWorld;
		disposeGWorld(globals, &state);
		colors->count = 2;
		for (int i = 0; i < 3; ++i) {
			colors->table[i].value = i;
			const uint16_t component = i == 0 ? 0xffff : i == 1 ? 0 : 0x8080;
			colors->table[i].rgb.red = component;
			colors->table[i].rgb.green = component;
			colors->table[i].rgb.blue = component;
		}
		{
			state.r3 = allocator.ToIntPtr(worldOut); state.r4 = 8;
			state.r5 = allocator.ToIntPtr(bounds); state.r6 = allocator.ToIntPtr(colorsHandle);
			state.r7 = 0; state.r8 = 0;
			newGWorld(globals, &state);
			if (state.r3 != 0 || !worldOut->Get()) return 203;
			const uint32_t sparseWorld = worldOut->Get();
			state.r3 = sparseWorld;
			getGWorldPixMap(globals, &state);
			getPixBaseAddr(globals, &state);
			auto* sparsePixels = allocator.ToPointer<uint8_t>(state.r3);
			sparsePixels[0] = 1;
			auto& sparsePort = *allocator.ToPointer<InterfaceLib::UGrafPort>(sparseWorld);
			globals->grafPorts.SetCurrentPort(sparsePort);
			bg->red = 0x8080; bg->green = 0x8080; bg->blue = 0x8080;
			state.r3 = allocator.ToIntPtr(bg); rgbForeColor(globals, &state);
			std::fill(xorPattern->pat, xorPattern->pat + 8, 0xff);
			state.r3 = allocator.ToIntPtr(xorPattern); penPat(globals, &state);
			state.r3 = 10; penMode(globals, &state);
			copyRects[0].left = 0; copyRects[0].top = 0;
			copyRects[0].right = 1; copyRects[0].bottom = 1;
			state.r3 = allocator.ToIntPtr(&copyRects[0]);
			paintRect(globals, &state);
			if (sparsePixels[0] != 3) {
				std::fprintf(stderr, "pattern XOR did not retain an unassigned palette index\n");
				return 204;
			}
			paintRect(globals, &state);
			if (sparsePixels[0] != 1) {
				std::fprintf(stderr, "pattern XOR did not restore an unassigned palette index\n");
				return 205;
			}
			globals->grafPorts.SetCurrentPort(copyDestination);
			state.r3 = sparseWorld;
			disposeGWorld(globals, &state);
		}
		std::fill(xorPattern->pat, xorPattern->pat + 8, 0xaa);
		auto& xorSurface = globals->grafPorts.AllocateColorGrafPort(copyBounds);
		globals->grafPorts.SetCurrentPort(xorSurface);
		CGContextRef xorContext = globals->grafPorts.ContextOfGrafPort(xorSurface);
		CGContextSetRGBFillColor(xorContext, 0.2, 0.4, 0.6, 1);
		CGContextFillRect(xorContext, CGRectMake(0, 0, 8, 8));
		CGContextFlush(xorContext);
		auto* surfacePixels = static_cast<uint8_t*>(CGBitmapContextGetData(xorContext));
		uint8_t original[12];
		std::memcpy(original, surfacePixels, sizeof(original));
		bg->red = 0; bg->green = 0; bg->blue = 0;
		state.r3 = allocator.ToIntPtr(bg); rgbForeColor(globals, &state);
		bg->red = 0xffff; bg->green = 0xffff; bg->blue = 0xffff;
		state.r3 = allocator.ToIntPtr(bg); rgbBackColor(globals, &state);
		state.r3 = allocator.ToIntPtr(xorPattern); penPat(globals, &state);
		state.r3 = 10; penMode(globals, &state);
		copyRects[0].top = 0; copyRects[0].right = 4; copyRects[0].bottom = 1;
		globals->grafPorts.SetClipRect(xorSurface, CGRectMake(0, 7, 2, 1));
		globals->grafPorts.BeginUpdate(xorSurface, {CGRectMake(0, 0, 8, 8)});
		state.r3 = allocator.ToIntPtr(&copyRects[0]);
		paintRect(globals, &state);
		globals->grafPorts.EndUpdate(xorSurface);
		if (surfacePixels[1] != (original[1] ^ 0xff) ||
		    surfacePixels[2] != (original[2] ^ 0xff) ||
		    surfacePixels[3] != (original[3] ^ 0xff) ||
		    std::memcmp(surfacePixels + 4, original + 4, 8) != 0) {
			std::fprintf(stderr, "pattern XOR did not preserve the clipped surface\n");
			return 201;
		}
		globals->grafPorts.SetCurrentPort(copyDestination);
		allocator.Deallocate(xorPattern);
		allocator.Deallocate(bg);
		allocator.Deallocate(colorsHandle);
		allocator.Deallocate(colors);
		allocator.Deallocate(bounds);
		allocator.Deallocate(worldOut);
	}
	state.r4 = allocator.ToIntPtr(&copyDestination.gray.portBits);
	state.r5 = allocator.ToIntPtr(&copyRects[0]);
	state.r6 = allocator.ToIntPtr(&copyRects[1]);
	state.r7 = 0; state.r8 = 0;
	auto& graySource = globals->grafPorts.AllocateGrayGrafPort(copyBounds);
	if (graySource.gray.pnSize.h.Get() != 1 || graySource.gray.pnSize.v.Get() != 1 ||
			graySource.gray.pnMode.Get() != 8 || graySource.gray.pnLoc.h.Get() != 0 ||
			graySource.gray.pnLoc.v.Get() != 0)
		return 189;
	graySource.gray.portBits.rowBytes = 1;
	CGContextRef graySourceContext = globals->grafPorts.ContextOfGrafPort(graySource);
	CGContextSetRGBFillColor(graySourceContext, 0, 0, 1, 1);
	CGContextFillRect(graySourceContext, CGRectMake(0, 7, 1, 1));
	CGContextFlush(graySourceContext);
	copyRects[0].left = 0; copyRects[0].top = 0;
	copyRects[0].right = 1; copyRects[0].bottom = 1;
	copyRects[1].left = 0; copyRects[1].top = 4;
	copyRects[1].right = 1; copyRects[1].bottom = 5;
	globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
	state.r3 = allocator.ToIntPtr(&graySource.gray.portBits);
	copyBits(globals, &state);
	globals->grafPorts.EndUpdate(copyDestination);
	CGContextFlush(copyContext);
	const uint8_t* copiedGray = copiedPixels + copiedStride * 4;
	if (copiedGray[1] != 0 || copiedGray[2] != 0 || copiedGray[3] != 255)
		return 121;
	{
		auto& a = static_cast<Common::Allocator&>(allocator);
		auto* map = a.Allocate<InterfaceLib::PixMap>("CopyBits sub-bitmap");
		auto* image = a.Allocate("CopyBits parent bitmap", 192 * 192);
		auto* table = a.AllocateVariableSize<InterfaceLib::ColorTable, InterfaceLib::ColorSpec>(
			"CopyBits sub-bitmap colors", 2);
		auto* handle = a.Allocate<Common::UInt32>("CopyBits sub-bitmap color handle");
		std::memset(image, 0, 192 * 192);
		for (size_t y = 160; y < 192; ++y) std::memset(image + y * 192 + 160, 1, 32);
		*table = {};
		table->count = 1;
		table->table[0] = {};
		table->table[1] = {};
		table->table[1].value = 1;
		table->table[1].rgb.red = 65535;
		handle->Set(allocator.ToIntPtr(table));
		*map = {};
		map->baseAddr.Set(allocator.ToIntPtr(image + 160 * 192 + 160));
		map->rowBytes = static_cast<int16_t>(0x8000 | 192);
		map->bounds.right = 32; map->bounds.bottom = 32;
		map->pixelSize = 8; map->cmpCount = 1; map->cmpSize = 8;
		map->pmTable.Set(allocator.ToIntPtr(handle));
		copyRects[0] = map->bounds;
		copyRects[1] = copyBounds;
		state = {};
		state.r3 = allocator.ToIntPtr(map);
		state.r4 = allocator.ToIntPtr(&copyDestination.gray.portBits);
		state.r5 = allocator.ToIntPtr(&copyRects[0]);
		state.r6 = allocator.ToIntPtr(&copyRects[1]);
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyBits(globals, &state);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		if (copiedPixels[1] != 255 || copiedPixels[2] != 0 || copiedPixels[3] != 0) {
			std::fprintf(stderr, "CopyBits failed to copy a bitmap view ending at its allocation boundary\n");
			return 202;
		}
		auto* fullTable = a.AllocateVariableSize<InterfaceLib::ColorTable, InterfaceLib::ColorSpec>(
			"CopyBits full palette", 256);
		*fullTable = {};
		fullTable->count = 255;
		fullTable->flags = static_cast<int16_t>(0x8000);
		for (int i = 0; i < 256; ++i) fullTable->table[i] = {};
		fullTable->table[255].rgb.blue = 65535;
		handle->Set(allocator.ToIntPtr(fullTable));
		for (size_t y = 160; y < 192; ++y) std::memset(image + y * 192 + 160, 255, 32);
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyBits(globals, &state);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		if (copiedPixels[1] != 0 || copiedPixels[2] != 0 || copiedPixels[3] != 255) {
			std::fprintf(stderr, "CopyBits failed to read a complete 256-color palette\n");
			return 204;
		}
		handle->Set(allocator.ToIntPtr(table));
		image[160 * 192 + 160] = 2;
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyBits(globals, &state);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		if (copiedPixels[1] != 0 || copiedPixels[2] != 0 || copiedPixels[3] != 0) {
			std::fprintf(stderr, "CopyBits did not display an unassigned palette index as black\n");
			return 206;
		}
		map->pixelSize = 4;
		map->cmpSize = 4;
		image[160 * 192 + 160] = 0x20;
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyBits(globals, &state);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		if (copiedPixels[1] != 0 || copiedPixels[2] != 0 || copiedPixels[3] != 0) {
			std::fprintf(stderr, "CopyBits did not decode an unassigned packed palette index\n");
			return 207;
		}
		map->pixelSize = 8;
		map->cmpSize = 8;
		image[160 * 192 + 160] = 1;
		table->count = 2;
		bool rejectedPalette = false;
		try { copyBits(globals, &state); }
		catch (const std::invalid_argument&) { rejectedPalette = true; }
		if (!rejectedPalette) return 205;
		table->count = 1;
		map->baseAddr.Set(allocator.ToIntPtr(image + 160 * 192 + 161));
		bool rejected = false;
		try { copyBits(globals, &state); }
		catch (const std::invalid_argument&) { rejected = true; }
		if (!rejected) return 203;
		allocator.Deallocate(fullTable);
		allocator.Deallocate(handle); allocator.Deallocate(table);
		allocator.Deallocate(image); allocator.Deallocate(map);
	}
	{
		auto& a = static_cast<Common::Allocator&>(allocator);
		auto* rectangles = a.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>(
			"CopyMask rectangles", 2);
		auto* maskBits = a.Allocate<InterfaceLib::BitMap>("CopyMask packed bitmap");
		auto* maskPixels = a.Allocate("CopyMask padded pixels", 16);
		std::memset(maskPixels, 0, 16);
		maskPixels[4] = 0x01;
		maskPixels[9] = 0x80;
		*maskBits = {};
		maskBits->baseAddr.Set(allocator.ToIntPtr(maskPixels));
		maskBits->rowBytes = 4;
		maskBits->bounds.left = -4; maskBits->bounds.right = 6;
		maskBits->bounds.top = 10; maskBits->bounds.bottom = 14;
		rectangles[0].left = 5; rectangles[0].top = 7;
		rectangles[0].right = 7; rectangles[0].bottom = 9;
		rectangles[1].left = 3; rectangles[1].top = 11;
		rectangles[1].right = 5; rectangles[1].bottom = 13;
		rectangles[2].left = 0; rectangles[2].top = 0;
		rectangles[2].right = 4; rectangles[2].bottom = 4;
		auto* sourcePixels = static_cast<uint8_t*>(CGBitmapContextGetData(worldContext));
		auto* destinationPixels = static_cast<uint8_t*>(CGBitmapContextGetData(copyContext));
		const size_t sourceStride = CGBitmapContextGetBytesPerRow(worldContext);
		auto put = [](uint8_t* pixels, size_t stride, size_t x, size_t y, uint32_t color) {
			auto* pixel = pixels + y * stride + x * 4;
			pixel[0] = 255; pixel[1] = color >> 16; pixel[2] = color >> 8; pixel[3] = color;
		};
		auto colorAt = [&](size_t x, size_t y) {
			const auto* pixel = destinationPixels + y * copiedStride + x * 4;
			return (uint32_t(pixel[1]) << 16) | (uint32_t(pixel[2]) << 8) | pixel[3];
		};
		put(sourcePixels, sourceStride, 0, 0, 0xff0000);
		put(sourcePixels, sourceStride, 1, 0, 0x00ff00);
		put(sourcePixels, sourceStride, 0, 1, 0x0000ff);
		put(sourcePixels, sourceStride, 1, 1, 0xffff00);
		std::memset(destinationPixels, 255, copiedStride * 8);
		PPCVM::MachineState masked{};
		masked.r3 = allocator.ToIntPtr(&world.gray.portBits);
		masked.r4 = allocator.ToIntPtr(maskBits);
		masked.r5 = allocator.ToIntPtr(&copyDestination.gray.portBits);
		masked.r6 = allocator.ToIntPtr(&rectangles[0]);
		masked.r7 = allocator.ToIntPtr(&rectangles[1]);
		masked.r8 = allocator.ToIntPtr(&rectangles[2]);
		const auto savedMasked = masked;
		globals->grafPorts.SetCurrentPort(world);
		globals->grafPorts.SetClipRect(copyDestination, CGRectZero);
		globals->grafPorts.BeginUpdate(copyDestination, {});
		copyMaskBits(globals, &masked);
		globals->grafPorts.EndUpdate(copyDestination);
		CGContextFlush(copyContext);
		for (size_t y = 0; y < 8; ++y)
			for (size_t x = 0; x < 8; ++x) {
				const uint32_t expected = x < 2 && y < 2 ? 0xff0000 :
					x >= 2 && x < 4 && y >= 2 && y < 4 ? 0xffff00 : 0xffffff;
				if (colorAt(x, y) != expected) {
					std::fprintf(stderr, "CopyMask did not crop/scale a padded 1-bit mask correctly\n");
					return 210;
				}
			}
		if (std::memcmp(&savedMasked, &masked, sizeof masked) ||
				&globals->grafPorts.GetCurrentPort() != &world ||
				!CGRectIsEmpty(CGContextGetClipBoundingBox(copyContext)) ||
				maskPixels[4] != 1 || maskPixels[9] != 0x80)
			return 211;
		rectangles[2].left = rectangles[2].top = 4;
		rectangles[2].right = rectangles[2].bottom = 5;
		globals->grafPorts.BeginUpdate(copyDestination, {});
		copyMaskBits(globals, &masked);
		globals->grafPorts.EndUpdate(copyDestination);
		if (colorAt(4, 4) != 0xffff00) {
			std::fprintf(stderr, "CopyMask source and mask sampling disagreed while shrinking\n");
			return 216;
		}
		rectangles[2].left = rectangles[2].top = 0;
		rectangles[2].right = rectangles[2].bottom = 4;

		std::memset(destinationPixels, 255, copiedStride * 8);
		ClassixDecodedPICT indexed;
		indexed.width = indexed.height = 2;
		indexed.indices = {10, 11, 12, 13};
		indexed.colors[10] = 0xff0000; indexed.colors[11] = 0x00ff00;
		indexed.colors[12] = 0x0000ff; indexed.colors[13] = 0xffff00;
		indexed.colors[20] = 0xffffff;
		ClassixTrackPictPalettePixels(worldContext, allocator.ToIntPtr(&world),
			CGRectMake(5, 11, 2, 2), indexed);
		ClassixDecodedPICT background = indexed;
		background.width = background.height = 8;
		background.indices.assign(64, 20);
		ClassixTrackPictPalettePixels(copyContext, allocator.ToIntPtr(&copyDestination),
			CGRectMake(0, 0, 8, 8), background);
		globals->grafPorts.SetCurrentPort(copyDestination);
		globals->grafPorts.SetClipRect(copyDestination, CGRectMake(1, 4, 3, 4));
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 4, 4, 4)});
		classix_copy_mask(globals, &masked);
		globals->grafPorts.EndUpdate(copyDestination);
		const uint32_t replacement = 0xabcdef;
		if (ClassixApplyPictPalettePixels(10, &replacement, 1) != 3 ||
				colorAt(0, 0) != 0xffffff || colorAt(1, 0) != replacement ||
				colorAt(2, 0) != 0xffffff || colorAt(3, 3) != 0xffff00) {
			std::fprintf(stderr, "CopyMask lost clipping, mask holes or copied palette indices\n");
			return 212;
		}
		ClassixForgetPictPalettePixels(worldContext);
		ClassixForgetPictPalettePixels(copyContext);
		put(sourcePixels, sourceStride, 0, 0, 0xff0000);
		globals->grafPorts.SetClipRect(copyDestination, CGRectMake(0, 0, 8, 8));
		InterfaceLib::Rect hostMaskBounds{};
		hostMaskBounds.right = hostMaskBounds.bottom = 4;
		auto& hostMask = globals->grafPorts.AllocateColorGrafPort(hostMaskBounds);
		auto hostMaskContext = globals->grafPorts.ContextOfGrafPort(hostMask);
		auto* hostMaskPixels = static_cast<uint8_t*>(CGBitmapContextGetData(hostMaskContext));
		const size_t hostMaskStride = CGBitmapContextGetBytesPerRow(hostMaskContext);
		std::memset(hostMaskPixels, 255, hostMaskStride * 4);
		put(hostMaskPixels, hostMaskStride, 1, 1, 0);
		hostMask.color.portRect.left = hostMask.color.portRect.top = 1;
		hostMask.color.portRect.right = hostMask.color.portRect.bottom = 3;
		rectangles[1] = {};
		rectangles[1].right = rectangles[1].bottom = 2;
		masked.r4 = allocator.ToIntPtr(&hostMask.gray.portBits);
		std::memset(destinationPixels, 255, copiedStride * 8);
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		copyMaskBits(globals, &masked);
		globals->grafPorts.EndUpdate(copyDestination);
		for (size_t y = 0; y < 8; ++y)
			for (size_t x = 0; x < 8; ++x)
				if (colorAt(x, y) != (x >= 2 && x < 4 && y >= 2 && y < 4 ?
						0xffff00 : 0xffffff)) {
					std::fprintf(stderr, "CopyMask treated the port viewport as its bitmap origin\n");
					return 222;
				}
		globals->grafPorts.DestroyGrafPort(hostMask);
		allocator.Deallocate(&hostMask);
		std::memset(destinationPixels, 255, copiedStride * 8);
		ClassixTrackPictPalettePixels(worldContext, allocator.ToIntPtr(&world),
			CGRectMake(5, 11, 2, 2), indexed);
		background.colors = indexed.colors;
		background.colors[10] = 0x0000ff;
		background.colors[30] = 0xff0000;
		background.indices.assign(64, 20);
		ClassixTrackPictPalettePixels(copyContext, allocator.ToIntPtr(&copyDestination),
			CGRectMake(0, 0, 8, 8), background);
		masked.r4 = allocator.ToIntPtr(maskBits);
		rectangles[1].left = 3; rectangles[1].top = 11;
		rectangles[1].right = 5; rectangles[1].bottom = 13;
		globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
		classix_copy_mask(globals, &masked);
		globals->grafPorts.EndUpdate(copyDestination);
		const uint32_t backgroundReplacement = 0x123456;
		const uint32_t spriteReplacement = 0xfedcba;
		ClassixApplyPictPalettePixels(20, &backgroundReplacement, 1);
		ClassixApplyPictPalettePixels(30, &spriteReplacement, 1);
		if (colorAt(0, 0) != spriteReplacement || colorAt(2, 0) != backgroundReplacement ||
				colorAt(3, 3) != 0xffff00) {
			std::fprintf(stderr, "CopyMask replaced background palette identities with source palette indices\n");
			return 226;
		}
		ClassixForgetPictPalettePixels(worldContext);
		ClassixForgetPictPalettePixels(copyContext);
		auto* colorMask = a.Allocate<InterfaceLib::PixMap>("CopyMask color mask");
		auto* colorPixels = a.Allocate("CopyMask color pixels", 4);
		auto* colors = a.AllocateVariableSize<InterfaceLib::ColorTable, InterfaceLib::ColorSpec>(
			"CopyMask mask colors", 4);
		auto* colorsHandle = a.Allocate<Common::UInt32>("CopyMask mask colors handle");
		*colors = {};
		colors->count = 3;
		const uint32_t maskColors[] = {0xffffff, 0, 0x808080, 0xff0000};
		for (unsigned i = 0; i < 4; ++i) {
			colorPixels[i] = i;
			colors->table[i] = {};
			colors->table[i].value = i;
			colors->table[i].rgb.red = ((maskColors[i] >> 16) & 255) * 257;
			colors->table[i].rgb.green = ((maskColors[i] >> 8) & 255) * 257;
			colors->table[i].rgb.blue = (maskColors[i] & 255) * 257;
		}
		colorsHandle->Set(allocator.ToIntPtr(colors));
		*colorMask = {};
		colorMask->baseAddr.Set(allocator.ToIntPtr(colorPixels));
		colorMask->rowBytes = static_cast<int16_t>(0x8004);
		colorMask->bounds.left = 20; colorMask->bounds.right = 24;
		colorMask->bounds.top = 30; colorMask->bounds.bottom = 31;
		colorMask->pixelSize = colorMask->cmpSize = 8;
		colorMask->cmpCount = 1;
		colorMask->pmTable.Set(allocator.ToIntPtr(colorsHandle));
		rectangles[0].right = 6; rectangles[0].bottom = 8;
		const uint32_t weightedColors[] = {0x0000ff, 0xff0000, 0x7f0080, 0};
		masked.r4 = allocator.ToIntPtr(colorMask);
		indexed.colors[21] = 0x0000ff;
		for (size_t y = 0; y < 8; ++y)
			for (size_t x = 0; x < 8; ++x)
				put(destinationPixels, copiedStride, x, y, 0x0000ff);
		ClassixTrackPictPalettePixels(worldContext, allocator.ToIntPtr(&world),
			CGRectMake(5, 11, 2, 2), indexed);
		background.colors = indexed.colors;
		background.indices.assign(64, 21);
		ClassixTrackPictPalettePixels(copyContext, allocator.ToIntPtr(&copyDestination),
			CGRectMake(0, 0, 8, 8), background);
		for (int i = 0; i < 4; ++i) {
			put(destinationPixels, copiedStride, i, 0, 0x0000ff);
			rectangles[1].left = 20 + i; rectangles[1].right = 21 + i;
			rectangles[1].top = 30; rectangles[1].bottom = 31;
			rectangles[2].left = i; rectangles[2].right = i + 1;
			rectangles[2].top = 0; rectangles[2].bottom = 1;
			globals->grafPorts.BeginUpdate(copyDestination, {CGRectMake(0, 0, 8, 8)});
			classix_copy_mask(globals, &masked);
			globals->grafPorts.EndUpdate(copyDestination);
			if (colorAt(i, 0) != weightedColors[i]) {
				std::fprintf(stderr, "CopyMask did not apply indexed color mask weights\n");
				return 213;
			}
		}
		std::array<uint32_t, 256> retainedColors{};
		std::vector<uint16_t> retainedIndices;
		if (!ClassixGetPictPalettePixels(copyContext, retainedColors, retainedIndices) ||
				retainedIndices[0] != 21 || retainedIndices[1] != 10 ||
				retainedIndices[2] != 0xffff || retainedIndices[3] != 0xffff ||
				retainedIndices[8] != 21) {
			std::fprintf(stderr, "CopyMask did not preserve or invalidate palette indices by coverage\n");
			return 215;
		}
		const std::vector<uint8_t> before(destinationPixels, destinationPixels + copiedStride * 8);
		rectangles[1].right = 25;
		bool rejectedMask = false;
		try { classix_copy_mask(globals, &masked); }
		catch (const std::invalid_argument&) { rejectedMask = true; }
		if (!rejectedMask || std::memcmp(before.data(), destinationPixels, before.size()))
			return 214;
		ClassixForgetPictPalettePixels(worldContext);
		ClassixForgetPictPalettePixels(copyContext);
		allocator.Deallocate(rectangles);
		allocator.Deallocate(maskBits);
		allocator.Deallocate(maskPixels);
		allocator.Deallocate(colorMask);
		allocator.Deallocate(colorPixels);
		allocator.Deallocate(colors);
		allocator.Deallocate(colorsHandle);
	}
	const uint32_t grayBitsAddress = allocator.ToIntPtr(&graySource.gray.portBits);
	globals->grafPorts.DestroyGrafPort(graySource);
	if (globals->grafPorts.PortForBits(grayBitsAddress)) return 122;
	allocator.Deallocate(&graySource);
	state.r3 = allocator.ToIntPtr(copyRects);
	bool rejectedBitmap = false;
	try {
		copyBits(globals, &state);
	} catch (const std::invalid_argument&) {
		rejectedBitmap = true;
	}
	if (!rejectedBitmap) return 119;
	globals->grafPorts.SetCurrentPort(screen);
	globals->grafPorts.DestroyGrafPort(copyDestination);
	allocator.Deallocate(&copyDestination);
	allocator.Deallocate(copyRects);
	const uint32_t originalHandle = world.color.portPixMap.Get();
	auto* worldBits = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::BitMap>("GWorld PixMap and pixels");
	auto* worldHandle = static_cast<Common::Allocator&>(allocator)
		.Allocate<Common::UInt32>("SetOrigin test pixmap handle");
	auto* point = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::Point>("SetOrigin test point");
	worldBits->bounds = worldBounds;
	worldHandle->Set(allocator.ToIntPtr(worldBits));
	world.color.portPixMap.Set(allocator.ToIntPtr(worldHandle));
	globals->grafPorts.SetCurrentPort(world);
	state.r3 = 10;
	state.r4 = 20;
	setOrigin(globals, &state);
	point->h = 10;
	point->v = 20;
	state.r3 = allocator.ToIntPtr(point);
	localToGlobal(globals, &state);
	if (point->h.Get() != 5 || point->v.Get() != 7 ||
			worldBits->bounds.left.Get() != 10 || worldBits->bounds.top.Get() != 20)
		return 35;
	globalToLocal(globals, &state);
	if (point->h.Get() != 10 || point->v.Get() != 20)
		return 36;
	CGContextSetRGBFillColor(worldContext, 0, 1, 0, 1);
	CGContextFillRect(worldContext, CGRectMake(10, -1, 1, 1));
	CGContextFlush(worldContext);
	if (worldPixels[1] != 0 || worldPixels[2] != 255 || worldPixels[3] != 0)
		return 38;
	classic_region::Region complexRegion;
	const classic_region::Band band{20, 22, {{10, 11}, {12, 13}}};
	std::vector<uint8_t> regionBytes;
	if (!classic_region::make_region({&band, 1}, complexRegion) ||
			!classic_region::encode(complexRegion, regionBytes))
		return 40;
	auto* complexBytes = static_cast<Common::Allocator&>(allocator)
		.Allocate("SetOrigin complex visible region", regionBytes.size());
	std::memcpy(complexBytes, regionBytes.data(), regionBytes.size());
	visibleHandle->Set(allocator.ToIntPtr(complexBytes));
	world.color.visRgn.Set(allocator.ToIntPtr(visibleHandle));
	state.r3 = 15;
	state.r4 = 25;
	setOrigin(globals, &state);
	classic_region::Region shiftedRegion;
	if (!classic_region::decode({complexBytes, regionBytes.size()}, shiftedRegion) ||
			shiftedRegion.bands().size() != 1 ||
			shiftedRegion.bands()[0].top != 25 || shiftedRegion.bands()[0].bottom != 27 ||
			shiftedRegion.bands()[0].spans !=
				std::vector<classic_region::Span>{{15, 16}, {17, 18}})
		return 41;
	world.color.visRgn.Set(0);
	allocator.Deallocate(complexBytes);
	world.color.portPixMap.Set(originalHandle);
	globals->grafPorts.SetCurrentPort(screen);
	globals->grafPorts.DestroyGrafPort(world);
	allocator.Deallocate(&world);
	allocator.Deallocate(point);
	allocator.Deallocate(worldHandle);
	allocator.Deallocate(worldBits);
	screen.color.visRgn.Set(0);
	allocator.Deallocate(visibleHandle);
	allocator.Deallocate(visible);
	globals->grafPorts.DestroyGrafPort(*gray);
	allocator.Deallocate(gray);
	auto* colorStorage = static_cast<Common::Allocator&>(allocator)
		.Allocate("OpenCPort test port", sizeof(InterfaceLib::UGrafPort) + 4);
	auto* colorPort = new (colorStorage) InterfaceLib::UGrafPort();
	const uint32_t colorPortAddress = allocator.ToIntPtr(colorPort);
	auto* shortPort = static_cast<Common::Allocator&>(allocator)
		.Allocate("OpenCPort truncated port", 2);
	for (uint32_t invalid : {uint32_t(0), allocator.ToIntPtr(shortPort)}) {
		state.r3 = invalid;
		rejected = false;
		try {
			openCPort(globals, &state);
		} catch (const std::invalid_argument&) {
			rejected = true;
		}
		if (!rejected)
			return 42;
	}
	allocator.Deallocate(shortPort);
	classix_open_cport(globals, colorPortAddress);
	const auto screenPenBeforeRegions = screen.IsColor() ? screen.color.pnLoc : screen.gray.pnLoc;
	const auto colorPenBeforeRegions = colorPort->color.pnLoc;
	const uint32_t firstPortRegion = regionCall("NewRgn");
	const uint32_t secondPortRegion = regionCall("NewRgn");
	regionCall("OpenRgn");
	regionCall("MoveTo", 1, 1);
	regionCall("LineTo", 9, 1);
	regionCall("LineTo", 9, 9);
	regionCall("LineTo", 1, 9);
	regionCall("LineTo", 1, 1);
	globals->grafPorts.SetCurrentPort(*colorPort);
	regionCall("OpenRgn");
	regionCall("MoveTo", 20, 20);
	regionCall("LineTo", 25, 20);
	regionCall("LineTo", 25, 25);
	regionCall("LineTo", 20, 25);
	regionCall("LineTo", 20, 20);
	regionCall("CloseRgn", secondPortRegion);
	globals->grafPorts.SetCurrentPort(screen);
	regionCall("CloseRgn", firstPortRegion);
	if (!regionCall("PtInRgn", (uint32_t(2) << 16) | 2, firstPortRegion) ||
			regionCall("PtInRgn", (uint32_t(22) << 16) | 22, firstPortRegion) ||
			!regionCall("PtInRgn", (uint32_t(22) << 16) | 22, secondPortRegion) ||
			regionCall("PtInRgn", (uint32_t(2) << 16) | 2, secondPortRegion))
		return 176;
	regionCall("DisposeRgn", firstPortRegion);
	regionCall("DisposeRgn", secondPortRegion);
	if (screen.IsColor()) screen.color.pnLoc = screenPenBeforeRegions;
	else screen.gray.pnLoc = screenPenBeforeRegions;
	colorPort->color.pnLoc = colorPenBeforeRegions;
	globals->grafPorts.SetCurrentPort(*colorPort);
	auto* directColor = colorAllocator.Allocate<InterfaceLib::RGBColor>("direct color conversion");
	directColor->red = 0x1234;
	directColor->green = 0x5678;
	directColor->blue = 0x9abc;
	state.r3 = allocator.ToIntPtr(directColor);
	color2Index(globals, &state);
	if (state.r3 != 0x12569a)
		return 90;
	state.r3 = 0x123456;
	state.r4 = allocator.ToIntPtr(directColor);
	index2Color(globals, &state);
	if (directColor->red.Get() != 0x1212 || directColor->green.Get() != 0x3434 ||
			directColor->blue.Get() != 0x5656)
		return 91;
	allocator.Deallocate(directColor);
	globals->grafPorts.SetCurrentPort(screen);
	const auto owned = globals->colorPortAllocations.at(colorPortAddress);
	auto* colorBits = allocator.ToPointer<InterfaceLib::BitMap>(
		allocator.ToPointer<Common::UInt32>(colorPort->color.portPixMap.Get())->Get());
	auto* colorVisible = allocator.ToPointer<InterfaceLib::MacRegion>(
		allocator.ToPointer<Common::UInt32>(colorPort->color.visRgn.Get())->Get());
	auto* colorClip = allocator.ToPointer<InterfaceLib::MacRegion>(
		allocator.ToPointer<Common::UInt32>(colorPort->color.clipRgn.Get())->Get());
	if (!colorPort->IsColor() || owned.size() != 14 ||
			globals->grafPorts.SurfaceOfGrafPort(*colorPort) != globals->grafPorts.SurfaceOfGrafPort(screen) ||
			globals->grafPorts.ContextOfGrafPort(*colorPort) == context ||
			colorBits->bounds.right.Get() != qd->screenBits.bounds.right.Get() ||
			colorVisible->rgnBBox.right.Get() != qd->screenBits.bounds.right.Get() ||
			colorClip->rgnBBox.left.Get() != INT16_MIN ||
			colorPort->color.pnSize.h.Get() != 1 || colorPort->color.pnMode.Get() != 8 ||
			!colorPort->color.grafVars.Get() || !colorPort->color.bkPixPat.Get() ||
			!colorPort->color.pnPixPat.Get() || !colorPort->color.fillPixPat.Get())
		return 43;
	{
		auto& a = static_cast<Common::Allocator&>(allocator);
		auto* rawMap = reinterpret_cast<InterfaceLib::PixMap*>(colorBits);
		const InterfaceLib::PixMap savedMap = *rawMap;
		const auto savedBounds = colorPort->color.portRect;
		auto* rawPixels = a.Allocate("CopyBits padded destination", 32);
		auto* table = a.AllocateVariableSize<InterfaceLib::ColorTable, InterfaceLib::ColorSpec>(
			"CopyBits destination colors", 2);
		auto* tableHandle = a.Allocate<Common::UInt32>("CopyBits destination colors handle");
		auto* rectangles = a.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>(
			"CopyBits raw rectangles", 1);
		std::memset(rawPixels, 0xcc, 32);
		for (size_t y = 0; y < 3; ++y) std::memset(rawPixels + 4 + y * 8, 0, 4);
		*table = {};
		table->count = 1;
		table->table[0] = {};
		table->table[0].rgb.red = 65535;
		table->table[0].rgb.green = 65535;
		table->table[0].rgb.blue = 65535;
		table->table[1] = {};
		table->table[1].value = 1;
		table->table[1].rgb.red = 65535;
		tableHandle->Set(allocator.ToIntPtr(table));
		*rawMap = {};
		rawMap->baseAddr.Set(allocator.ToIntPtr(rawPixels + 4));
		rawMap->rowBytes = static_cast<int16_t>(0x8008);
		rawMap->bounds.left = -2; rawMap->bounds.top = 3;
		rawMap->bounds.right = 2; rawMap->bounds.bottom = 6;
		rawMap->pixelSize = 8; rawMap->cmpCount = 1; rawMap->cmpSize = 8;
		rawMap->pmTable.Set(allocator.ToIntPtr(tableHandle));
		colorPort->color.portRect = rawMap->bounds;
		InterfaceLib::Rect sourceBounds{};
		sourceBounds.right = 1; sourceBounds.bottom = 1;
		auto& rawSource = globals->grafPorts.AllocateColorGrafPort(sourceBounds);
		auto sourceContext = globals->grafPorts.ContextOfGrafPort(rawSource);
		CGContextSetRGBFillColor(sourceContext, 1, 0, 0, 1);
		CGContextFillRect(sourceContext, CGRectMake(0, 0, 1, 1));
		rectangles[0] = sourceBounds;
		rectangles[1] = rawMap->bounds;
		rectangles[1].left = -3; rectangles[1].right = 3;
		const auto screenPixelBefore = std::array<uint8_t, 4>{pixels[0], pixels[1], pixels[2], pixels[3]};
		const auto portTransform = CGContextGetCTM(globals->grafPorts.ContextOfGrafPort(*colorPort));
		auto invokeRawCopy = [&] {
			PPCVM::MachineState s{};
			s.r3 = allocator.ToIntPtr(&rawSource.gray.portBits);
			s.r4 = allocator.ToIntPtr(&colorPort->gray.portBits);
			s.r5 = allocator.ToIntPtr(&rectangles[0]);
			s.r6 = allocator.ToIntPtr(&rectangles[1]);
			copyBits(globals, &s);
		};
		invokeRawCopy();
		for (size_t i = 0; i < 32; ++i) {
			const bool imagePixel = i >= 4 && i < 28 && (i - 4) % 8 < 4;
			if (rawPixels[i] != (imagePixel ? 1 : 0xcc)) {
				std::fprintf(stderr, "CopyBits did not update the guest PixMap or preserve its padding\n");
				return 192;
			}
		}
		for (size_t y = 0; y < 3; ++y) std::memset(rawPixels + 4 + y * 8, 0, 4);
		rectangles[1].left = -1; rectangles[1].right = 0;
		rectangles[1].top = 4; rectangles[1].bottom = 5;
		invokeRawCopy();
		for (size_t i = 0; i < 32; ++i) {
			const bool imagePixel = i >= 4 && i < 28 && (i - 4) % 8 < 4;
			const uint8_t expected = i == 13 ? 1 : imagePixel ? 0 : 0xcc;
			if (rawPixels[i] != expected) {
				std::fprintf(stderr, "CopyBits changed pixels outside its small destination\n");
				return 225;
			}
		}
		rectangles[1] = rawMap->bounds;
		rectangles[1].left = -3; rectangles[1].right = 3;
		invokeRawCopy();
		{
			const auto saved = *rawMap;
			constexpr size_t rowBytes = 672, imageWidth = 640, imageHeight = 480;
			auto* large = a.Allocate("CopyBits large padded destination", rowBytes * imageHeight);
			std::memset(large, 0xcc, rowBytes * imageHeight);
			for (size_t y = 0; y < imageHeight; ++y)
				std::memset(large + y * rowBytes, 0, imageWidth);
			rawMap->baseAddr.Set(allocator.ToIntPtr(large));
			rawMap->rowBytes = static_cast<int16_t>(0x8000 | rowBytes);
			rawMap->bounds = {};
			rawMap->bounds.right = imageWidth; rawMap->bounds.bottom = imageHeight;
			rectangles[1].left = 32; rectangles[1].top = 32;
			rectangles[1].right = 64; rectangles[1].bottom = 64;
			invokeRawCopy();
			rectangles[1].left = -5; rectangles[1].top = 477;
			rectangles[1].right = 3; rectangles[1].bottom = 485;
			invokeRawCopy();
			for (size_t y = 0; y < imageHeight; ++y)
				for (size_t x = 0; x < rowBytes; ++x) {
					const bool copied = (x >= 32 && x < 64 && y >= 32 && y < 64) ||
						(x < 3 && y >= 477);
					const uint8_t expected = x >= imageWidth ? 0xcc : copied ? 1 : 0;
					if (large[y * rowBytes + x] != expected) {
						std::fprintf(stderr, "CopyBits changed pixels outside a clipped large destination\n");
						return 228;
					}
				}
			*rawMap = saved;
			a.Deallocate(large);
			rectangles[1] = rawMap->bounds;
			rectangles[1].left = -3; rectangles[1].right = 3;
		}
		{
			InterfaceLib::Rect sourceRect{};
			sourceRect.right = sourceRect.bottom = 3;
			auto& source = globals->grafPorts.AllocateColorGrafPort(sourceRect);
			auto sourceContext = globals->grafPorts.ContextOfGrafPort(source);
			CGContextSetRGBFillColor(sourceContext, 1, 0, 0, 1);
			CGContextFillRect(sourceContext, CGRectMake(0, 0, 3, 3));
			auto* rects = a.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>(
				"Cropped destination rectangles", 2);
			rects[0] = rects[1] = sourceRect;
			rects[2].left = 13; rects[2].top = 22;
			rects[2].right = 16; rects[2].bottom = 25;
			auto* destination = a.Allocate<InterfaceLib::PixMap>("Cropped destination PixMap");
			auto* mask = a.Allocate<InterfaceLib::BitMap>("Cropped destination mask");
			auto* maskPixels = a.Allocate("Cropped destination mask pixels", 3);
			maskPixels[0] = 0xa0; maskPixels[1] = 0x40; maskPixels[2] = 0xe0;
			*mask = {};
			mask->baseAddr.Set(allocator.ToIntPtr(maskPixels));
			mask->rowBytes = 1;
			mask->bounds = sourceRect;
			for (unsigned depth : {1u, 2u, 4u, 8u, 16u, 32u}) {
				constexpr size_t width = 19, height = 6;
				const size_t rowBytes = (width * depth + 7) / 8 + 3;
				auto* data = a.Allocate("Cropped destination pixels", rowBytes * height);
				std::vector<uint8_t> initial(rowBytes * height, 0);
				for (size_t y = 0; y < height; ++y) {
					std::fill(initial.begin() + y * rowBytes + (width * depth + 7) / 8,
						initial.begin() + (y + 1) * rowBytes, 0xcc);
					if (depth == 16)
						for (size_t x = 0; x < width; ++x) initial[y * rowBytes + x * 2] = 0x80;
					if (depth == 32)
						for (size_t x = 0; x < width; ++x) initial[y * rowBytes + x * 4] = 0x3c;
				}
				auto setRed = [&](std::vector<uint8_t>& pixels, size_t x, size_t y) {
					auto* row = pixels.data() + y * rowBytes;
					if (depth <= 8) {
						const size_t bit = x * depth;
						row[bit / 8] |= 1u << (8 - depth - bit % 8);
					} else if (depth == 16) {
						row[x * 2] |= 0x7c;
					} else {
						row[x * 4 + 1] = 0xff;
					}
				};
				setRed(initial, 2, 2);
				setRed(initial, 7, 3);
				*destination = {};
				destination->baseAddr.Set(allocator.ToIntPtr(data));
				destination->rowBytes = static_cast<int16_t>(0x8000 | rowBytes);
				destination->bounds.left = 10; destination->bounds.top = 20;
				destination->bounds.right = 29; destination->bounds.bottom = 26;
				destination->pixelSize = depth;
				destination->pixelType = depth <= 8 ? 0 : 16;
				destination->cmpCount = depth <= 8 ? 1 : 3;
				destination->cmpSize = depth <= 8 ? depth : depth == 16 ? 5 : 8;
				destination->pmTable.Set(allocator.ToIntPtr(tableHandle));
				for (bool masked : {false, true}) {
					std::memcpy(data, initial.data(), initial.size());
					PPCVM::MachineState copy{};
					copy.r3 = allocator.ToIntPtr(&source.gray.portBits);
					copy.r4 = allocator.ToIntPtr(masked ? static_cast<void*>(mask) :
						static_cast<void*>(destination));
					copy.r5 = allocator.ToIntPtr(masked ? static_cast<void*>(destination) :
						static_cast<void*>(&rects[0]));
					copy.r6 = allocator.ToIntPtr(masked ? &rects[0] : &rects[2]);
					if (masked) {
						copy.r7 = allocator.ToIntPtr(&rects[1]);
						copy.r8 = allocator.ToIntPtr(&rects[2]);
						copyMaskBits(globals, &copy);
					} else {
						copyBits(globals, &copy);
					}
					auto expected = initial;
					for (size_t y = 0; y < 3; ++y)
						for (size_t x = 0; x < 3; ++x)
							if (!masked || (maskPixels[y] & (0x80 >> x)))
								setRed(expected, x + 3, y + 2);
					if (std::memcmp(data, expected.data(), expected.size())) {
						std::fprintf(stderr, "Cropped %s changed %u-bit destination pixels or padding\n",
							masked ? "CopyMask" : "CopyBits", depth);
						return 230;
					}
				}
				if (depth == 32) {
					auto* maskMap = a.Allocate<InterfaceLib::PixMap>("Weighted mask PixMap");
					auto* maskData = a.Allocate("Weighted mask pixels", 9);
					auto* maskTable = a.AllocateVariableSize<InterfaceLib::ColorTable,
						InterfaceLib::ColorSpec>("Weighted mask colors", 3);
					auto* maskTableHandle = a.Allocate<Common::UInt32>("Weighted mask color handle");
					*maskTable = {};
					maskTable->count = 2;
					for (int i = 0; i < 3; ++i) {
						maskTable->table[i] = {};
						maskTable->table[i].value = i;
						maskTable->table[i].rgb.red = maskTable->table[i].rgb.green =
							maskTable->table[i].rgb.blue = i == 0 ? 65535 : i == 1 ? 0 : 0x8080;
					}
					maskTableHandle->Set(allocator.ToIntPtr(maskTable));
					const uint8_t values[] = {0, 1, 2, 2, 0, 1, 1, 2, 0};
					std::memcpy(maskData, values, sizeof(values));
					*maskMap = {};
					maskMap->baseAddr.Set(allocator.ToIntPtr(maskData));
					maskMap->rowBytes = static_cast<int16_t>(0x8003);
					maskMap->bounds = sourceRect;
					maskMap->pixelSize = maskMap->cmpSize = 8;
					maskMap->cmpCount = 1;
					maskMap->pmTable.Set(allocator.ToIntPtr(maskTableHandle));
					std::memcpy(data, initial.data(), initial.size());
					PPCVM::MachineState copy{};
					copy.r3 = allocator.ToIntPtr(&source.gray.portBits);
					copy.r4 = allocator.ToIntPtr(maskMap);
					copy.r5 = allocator.ToIntPtr(destination);
					copy.r6 = allocator.ToIntPtr(&rects[0]);
					copy.r7 = allocator.ToIntPtr(&rects[1]);
					copy.r8 = allocator.ToIntPtr(&rects[2]);
					copyMaskBits(globals, &copy);
					auto expected = initial;
					for (size_t y = 0; y < 3; ++y)
						for (size_t x = 0; x < 3; ++x) {
							const uint8_t value = values[y * 3 + x];
							if (value) expected[(y + 2) * rowBytes + (x + 3) * 4 + 1] =
								value == 1 ? 255 : 127;
						}
					if (std::memcmp(data, expected.data(), expected.size())) {
						std::fprintf(stderr, "Cropped CopyMask misaligned weighted destination pixels\n");
						return 231;
					}
					a.Deallocate(maskTableHandle);
					a.Deallocate(maskTable);
					a.Deallocate(maskData);
					a.Deallocate(maskMap);
				}
				a.Deallocate(data);
			}
			a.Deallocate(maskPixels);
			a.Deallocate(mask);
			a.Deallocate(destination);
			a.Deallocate(rects);
			globals->grafPorts.DestroyGrafPort(source);
			a.Deallocate(&source);
		}
		if (&globals->grafPorts.GetCurrentPort() != &screen ||
				qd->thePort.Get() != allocator.ToIntPtr(&screen) ||
				std::memcmp(pixels, screenPixelBefore.data(), 4) ||
				!CGAffineTransformEqualToTransform(portTransform,
					CGContextGetCTM(globals->grafPorts.ContextOfGrafPort(*colorPort))))
			return 193;
		const auto expectRejected = [&] {
			bool failed = false;
			try { invokeRawCopy(); }
			catch (const std::exception&) { failed = true; }
			return failed && rawPixels[4] == 1 &&
				&globals->grafPorts.GetCurrentPort() == &screen;
		};
		rawMap->rowBytes = static_cast<int16_t>(0x8001);
		if (!expectRejected()) return 194;
		rawMap->rowBytes = static_cast<int16_t>(0x8008);
		rawMap->baseAddr.Set(allocator.ToIntPtr(rawPixels + 16));
		if (!expectRejected()) return 195;
		rawMap->baseAddr.Set(allocator.ToIntPtr(rawPixels + 4));
		rawMap->pixelSize = 24;
		if (!expectRejected()) return 196;
		rawMap->pixelSize = 8;
		const uint32_t rawAddress = allocator.ToIntPtr(rawPixels);
		if (!memory.protect(rawAddress, GuestMemory::kPageSize, GuestMemory::kRead))
			return 197;
		const bool rejectedReadOnlyPixels = expectRejected();
		if (!memory.protect(rawAddress, GuestMemory::kPageSize,
				GuestMemory::kRead | GuestMemory::kWrite) || !rejectedReadOnlyPixels)
			return 198;
		{
			const auto visibleBounds = colorVisible->rgnBBox;
			colorVisible->rgnBBox = rawMap->bounds;
			globals->grafPorts.SetCurrentPort(*colorPort);
			const auto drawingContext = globals->grafPorts.ContextOfGrafPort(*colorPort);
			const auto drawingClip = globals->grafPorts.CopyBitsClipRects(*colorPort, false).at(0);
			globals->grafPorts.SetClipRect(*colorPort, CGRectMake(-2,
				CGFloat(CGBitmapContextGetHeight(drawingContext)) - 6, 4, 3));
			for (size_t y = 0; y < 3; ++y) std::memset(rawPixels + 4 + y * 8, 0, 4);
			rectangles[1].left = -1; rectangles[1].top = 4;
			rectangles[1].right = 1; rectangles[1].bottom = 5;
			invokeRawCopy();
			for (size_t y = 0; y < 3; ++y)
				for (size_t x = 0; x < 4; ++x)
					if (rawPixels[4 + y * 8 + x] !=
							(y == 1 && (x == 1 || x == 2) ? 1 : 0)) {
						std::fprintf(stderr, "CopyBits misaligned a clipped current guest PixMap\n");
						return 229;
					}
			CGContextFlush(drawingContext);
			const auto* screenData = static_cast<const uint8_t*>(CGBitmapContextGetData(drawingContext));
			const size_t screenBytes = CGBitmapContextGetBytesPerRow(drawingContext) *
				CGBitmapContextGetHeight(drawingContext);
			const std::vector<uint8_t> screenBefore(screenData, screenData + screenBytes);
			PPCVM::MachineState draw{};
			draw.r3 = 30;
			backColor(globals, &draw);
			rectangles[1] = rawMap->bounds;
			draw.r3 = allocator.ToIntPtr(&rectangles[1]);
			globals->grafPorts.BeginUpdate(*colorPort, {CGRectMake(-2,
				CGFloat(CGBitmapContextGetHeight(drawingContext)) - 6, 4, 3)});
			eraseRect(globals, &draw);
			globals->grafPorts.EndUpdate(*colorPort);
			for (size_t y = 0; y < 3; ++y)
				for (size_t x = 0; x < 4; ++x)
					if (rawPixels[4 + y * 8 + x] != 0) {
						std::fprintf(stderr, "Guest PixMap drawing did not update its own nonzero-origin pixels\n");
						return 217;
					}
			const auto paintOval = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PaintOval"));
			if (!paintOval) return 219;
			table->table[1].rgb.red = 0;
			draw.r3 = 33;
			foreColor(globals, &draw);
			rectangles[1].left = -1; rectangles[1].right = 1;
			rectangles[1].top = 4;
			draw.r3 = allocator.ToIntPtr(&rectangles[1]);
			globals->grafPorts.BeginUpdate(*colorPort, {CGRectMake(-2,
				CGFloat(CGBitmapContextGetHeight(drawingContext)) - 6, 4, 3)});
			paintOval(globals, &draw);
			globals->grafPorts.EndUpdate(*colorPort);
			if (rawPixels[4] != 0 || rawPixels[4 + 8 + 1] != 1 ||
					rawPixels[4 + 8 + 2] != 1) {
				std::fprintf(stderr, "Guest PixMap oval mask was not painted at its bitmap origin\n");
				return 220;
			}
			const auto drawPicture = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawPicture"));
			if (!drawPicture) return 223;
			std::vector<uint8_t> picture;
			auto word = [&](uint16_t value) {
				picture.push_back(value >> 8); picture.push_back(value);
			};
			auto pictureRect = [&] { word(0); word(0); word(3); word(4); };
			word(0); pictureRect();
			word(0x0011); word(0x02ff); word(0x0090); word(1);
			pictureRect(); pictureRect(); pictureRect(); word(0);
			picture.insert(picture.end(), {0xa0, 0x50, 0x00, 0x00});
			word(0x00ff);
			auto* pictureData = a.Allocate("Guest bitmap PICT", picture.size());
			std::memcpy(pictureData, picture.data(), picture.size());
			auto* pictureHandle = a.Allocate<Common::UInt32>("Guest bitmap PICT handle");
			pictureHandle->Set(allocator.ToIntPtr(pictureData));
			draw.r3 = allocator.ToIntPtr(pictureHandle);
			rectangles[1] = rawMap->bounds;
			draw.r4 = allocator.ToIntPtr(&rectangles[1]);
			globals->grafPorts.BeginUpdate(*colorPort, {CGRectMake(-2,
				CGFloat(CGBitmapContextGetHeight(drawingContext)) - 6, 4, 3)});
			drawPicture(globals, &draw);
			globals->grafPorts.EndUpdate(*colorPort);
			for (size_t y = 0; y < 3; ++y)
				for (size_t x = 0; x < 8; ++x) {
					const uint8_t expected = x >= 4 ? 0xcc :
						((picture[picture.size() - 6 + y] >> (7 - x)) & 1);
					if (rawPixels[4 + y * 8 + x] != expected) {
						std::fprintf(stderr, "DrawPicture did not commit palette-mapped guest pixels or preserve row padding\n");
						return 224;
					}
				}
			const std::vector<uint8_t> beforeFailure(rawPixels, rawPixels + 32);
			pictureHandle->Set(allocator.ToIntPtr(rawPixels + 31));
			bool failedPicture = false;
			try { drawPicture(globals, &draw); }
			catch (const std::runtime_error&) { failedPicture = true; }
			if (!failedPicture || std::memcmp(beforeFailure.data(), rawPixels, 32) ||
					globals->grafPorts.ContextOfGrafPort(*colorPort) != drawingContext)
				return 225;
			const auto scrollRect = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ScrollRect"));
			if (!scrollRect) return 227;
			PPCVM::MachineState scroll{};
			scroll.r3 = allocator.ToIntPtr(&rectangles[1]);
			scroll.r4 = 1;
			globals->grafPorts.BeginUpdate(*colorPort, {CGRectMake(-2,
				CGFloat(CGBitmapContextGetHeight(drawingContext)) - 6, 4, 3)});
			scrollRect(globals, &scroll);
			globals->grafPorts.EndUpdate(*colorPort);
			for (size_t y = 0; y < 3; ++y)
				for (size_t x = 0; x < 4; ++x)
					if (rawPixels[4 + y * 8 + x] != beforeFailure[4 + y * 8 + (x ? x - 1 : 0)]) {
						std::fprintf(stderr, "Guest PixMap scrolling used the screen's surface origin\n");
						return 228;
					}
			{
				// Drawing converts only the call's own area: a far pixel whose
				// index has no color table entry must be neither read nor written.
				const auto savedMap = *rawMap;
				const auto savedPortRect = colorPort->color.portRect;
				auto* wide = static_cast<uint8_t*>(a.Allocate("Wide guest PixMap", 64 * 16));
				std::memset(wide, 0, 64 * 16);
				wide[15 * 64 + 63] = 7;
				rawMap->baseAddr.Set(allocator.ToIntPtr(wide));
				rawMap->rowBytes = static_cast<int16_t>(0x8000 | 64);
				rawMap->bounds = {};
				rawMap->bounds.right = 64; rawMap->bounds.bottom = 16;
				colorPort->color.portRect = rawMap->bounds;
				colorVisible->rgnBBox = rawMap->bounds;
				const CGRect wideClip = CGRectMake(0,
					CGFloat(CGBitmapContextGetHeight(drawingContext)) - 16, 64, 16);
				globals->grafPorts.SetClipRect(*colorPort, wideClip);
				rectangles[1] = {};
				rectangles[1].right = 4; rectangles[1].bottom = 4;
				draw.r3 = allocator.ToIntPtr(&rectangles[1]);
				globals->grafPorts.BeginUpdate(*colorPort, {wideClip});
				bool drew = true;
				try { paintOval(globals, &draw); } catch (const std::exception&) { drew = false; }
				globals->grafPorts.EndUpdate(*colorPort);
				if (!drew || wide[15 * 64 + 63] != 7 || wide[64 + 1] != 1) {
					std::fprintf(stderr, "Guest PixMap oval converted pixels outside its area\n");
					return 340;
				}
				const auto drawString = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawString"));
				if (!drawString) return 341;
				auto* text = static_cast<uint8_t*>(a.Allocate("Wide PixMap text", 2));
				text[0] = 1; text[1] = 'I';
				colorPort->color.txSize = 2;
				colorPort->color.pnLoc.h = 4; colorPort->color.pnLoc.v = 2;
				draw.r3 = allocator.ToIntPtr(text);
				globals->grafPorts.BeginUpdate(*colorPort, {wideClip});
				drew = true;
				try { drawString(globals, &draw); } catch (const std::exception&) { drew = false; }
				globals->grafPorts.EndUpdate(*colorPort);
				if (!drew || wide[15 * 64 + 63] != 7) {
					std::fprintf(stderr, "Guest PixMap text converted rows outside its line\n");
					return 342;
				}
				allocator.Deallocate(text);
				*rawMap = savedMap;
				colorPort->color.portRect = savedPortRect;
				colorVisible->rgnBBox = rawMap->bounds;
				allocator.Deallocate(wide);
			}
			allocator.Deallocate(pictureData);
			allocator.Deallocate(pictureHandle);
			InterfaceLib::Rect spriteBounds{};
			spriteBounds.right = 4; spriteBounds.bottom = 3;
			auto& sprite = globals->grafPorts.AllocateColorGrafPort(spriteBounds);
			auto spriteContext = globals->grafPorts.ContextOfGrafPort(sprite);
			CGContextSetRGBFillColor(spriteContext, 1, 0, 0, 1);
			CGContextFillRect(spriteContext, CGRectMake(0, 0, 4, 3));
			InterfaceLib::Rect targetBounds{};
			targetBounds.left = 7; targetBounds.top = 9;
			targetBounds.right = 13; targetBounds.bottom = 14;
			auto& target = globals->grafPorts.AllocateColorGrafPort(targetBounds);
			auto targetContext = globals->grafPorts.ContextOfGrafPort(target);
			CGContextSetRGBFillColor(targetContext, 0, 0, 1, 1);
			CGContextFillRect(targetContext, CGRectMake(7, -9, 6, 5));
			auto* maskRects = a.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>(
				"Painted CopyMask rectangles", 2);
			maskRects[0] = spriteBounds;
			maskRects[1] = rawMap->bounds;
			maskRects[2] = targetBounds;
			maskRects[2].left = 8; maskRects[2].top = 10;
			maskRects[2].right = 12; maskRects[2].bottom = 13;
			PPCVM::MachineState masked{};
			masked.r3 = allocator.ToIntPtr(&sprite.gray.portBits);
			masked.r4 = allocator.ToIntPtr(&colorPort->gray.portBits);
			masked.r5 = allocator.ToIntPtr(&target.gray.portBits);
			masked.r6 = allocator.ToIntPtr(&maskRects[0]);
			masked.r7 = allocator.ToIntPtr(&maskRects[1]);
			masked.r8 = allocator.ToIntPtr(&maskRects[2]);
			for (bool weighted : {false, true}) {
				table->table[1].rgb.red = table->table[1].rgb.green =
					table->table[1].rgb.blue = weighted ? 0x8080 : 0;
				CGContextFillRect(targetContext, CGRectMake(7, -9, 6, 5));
				globals->grafPorts.BeginUpdate(target, {});
				copyMaskBits(globals, &masked);
				globals->grafPorts.EndUpdate(target);
				CGContextFlush(targetContext);
				const auto* targetPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(targetContext));
				const size_t targetStride = CGBitmapContextGetBytesPerRow(targetContext);
				for (size_t y = 0; y < 5; ++y)
					for (size_t x = 0; x < 6; ++x) {
						const bool selected = x >= 1 && x < 5 && y >= 1 && y < 4 &&
							rawPixels[4 + (y - 1) * 8 + x - 1] == 1;
						const auto* pixel = targetPixels + y * targetStride + x * 4;
						if (pixel[1] != (selected ? (weighted ? 127 : 255) : 0) ||
								pixel[2] || pixel[3] != (selected ? (weighted ? 128 : 0) : 255)) {
							std::fprintf(stderr, "Painted CopyMask moved pixels or changed the background outside mask coverage\n");
							return 221;
						}
					}
			}
			allocator.Deallocate(maskRects);
			globals->grafPorts.DestroyGrafPort(target);
			globals->grafPorts.DestroyGrafPort(sprite);
			allocator.Deallocate(&target);
			allocator.Deallocate(&sprite);
			if (std::memcmp(screenBefore.data(), screenData, screenBytes) ||
					globals->grafPorts.ContextOfGrafPort(*colorPort) != drawingContext ||
					!CGAffineTransformEqualToTransform(portTransform, CGContextGetCTM(drawingContext))) {
				std::fprintf(stderr, "Offscreen drawing changed the shared screen background or port transform\n");
				return 218;
			}
			colorVisible->rgnBBox = visibleBounds;
			globals->grafPorts.SetClipRect(*colorPort, drawingClip);
			globals->grafPorts.SetCurrentPort(screen);
		}
		{
			const auto savedMapForLines = *rawMap;
			const auto savedPortBounds = colorPort->color.portRect;
			const auto savedVisible = colorVisible->rgnBBox;
			const auto savedPenSize = colorPort->color.pnSize;
			const auto drawingContext = globals->grafPorts.ContextOfGrafPort(*colorPort);
			const auto savedClip = globals->grafPorts.CopyBitsClipRects(*colorPort, false).at(0);
			constexpr size_t width = 64, height = 64, indexedStride = 80, rgbStride = 272;
			auto* indexedPixels = a.Allocate("Line indexed pixels", indexedStride * height);
			auto* rgbPixels = a.Allocate("Line direct pixels", rgbStride * height);
			std::memset(indexedPixels, 0xcc, indexedStride * height);
			std::memset(rgbPixels, 0xcc, rgbStride * height);
			for (size_t y = 0; y < height; ++y) {
				std::memset(indexedPixels + y * indexedStride, 0, width);
				std::memset(rgbPixels + y * rgbStride, 0xff, width * 4);
			}
			table->table[1].rgb.red = table->table[1].rgb.green =
				table->table[1].rgb.blue = 0;
			InterfaceLib::Rect lineBounds{};
			lineBounds.left = 10; lineBounds.top = 20;
			lineBounds.right = 74; lineBounds.bottom = 84;
			colorPort->color.portRect = lineBounds;
			colorVisible->rgnBBox = lineBounds;
			colorPort->color.pnSize.h = colorPort->color.pnSize.v = 3;
			globals->grafPorts.SetCurrentPort(*colorPort);
			globals->grafPorts.SetClipRect(*colorPort, CGRectMake(13,
				CGFloat(CGBitmapContextGetHeight(drawingContext)) - 80, 57, 55));
			const auto moveTo = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_MoveTo"));
			const auto lineTo = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_LineTo"));
			const auto line = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Line"));
			if (!moveTo || !lineTo || !line) return 230;
			for (bool indexed : {true, false}) {
				*rawMap = savedMapForLines;
				rawMap->bounds = lineBounds;
				rawMap->baseAddr.Set(allocator.ToIntPtr(indexed ? indexedPixels : rgbPixels));
				rawMap->rowBytes = static_cast<int16_t>(0x8000 | (indexed ? indexedStride : rgbStride));
				rawMap->pixelSize = indexed ? 8 : 32;
				rawMap->pixelType = indexed ? 0 : 16;
				rawMap->cmpCount = indexed ? 1 : 3;
				rawMap->cmpSize = 8;
				PPCVM::MachineState draw{};
				draw.r3 = 33;
				foreColor(globals, &draw);
				globals->grafPorts.BeginUpdate(*colorPort, {CGRectMake(10,
					CGFloat(CGBitmapContextGetHeight(drawingContext)) - 84, width, height)});
				draw.r3 = 15; draw.r4 = 25; moveTo(globals, &draw);
				draw.r3 = 37; draw.r4 = 34; lineTo(globals, &draw);
				draw.r3 = 5; draw.r4 = static_cast<uint16_t>(-7); line(globals, &draw);
				draw.r3 = 8; draw.r4 = 70; moveTo(globals, &draw);
				draw.r3 = 76; draw.r4 = 70; lineTo(globals, &draw);
				globals->grafPorts.EndUpdate(*colorPort);
			}
			size_t changed = 0;
			for (size_t y = 0; y < height; ++y) {
				for (size_t x = 0; x < width; ++x) {
					const uint8_t index = indexedPixels[y * indexedStride + x];
					const auto* pixel = rgbPixels + y * rgbStride + x * 4;
					if (index > 1 || pixel[1] != (index ? 0 : 255) ||
							pixel[2] != pixel[1] || pixel[3] != pixel[1]) {
						std::fprintf(stderr, "Cropped indexed line differs from full bitmap drawing at %zu,%zu\n", x, y);
						return 231;
					}
					changed += index;
				}
				for (size_t x = width; x < indexedStride; ++x)
					if (indexedPixels[y * indexedStride + x] != 0xcc) return 232;
			}
			if (!changed) return 233;
			*rawMap = savedMapForLines;
			colorPort->color.portRect = savedPortBounds;
			colorPort->color.pnSize = savedPenSize;
			colorVisible->rgnBBox = savedVisible;
			globals->grafPorts.SetClipRect(*colorPort, savedClip);
			globals->grafPorts.SetCurrentPort(screen);
			a.Deallocate(indexedPixels);
			a.Deallocate(rgbPixels);
		}
		*rawMap = savedMap;
		colorPort->color.portRect = savedBounds;
		globals->grafPorts.DestroyGrafPort(rawSource);
		allocator.Deallocate(&rawSource);
		allocator.Deallocate(rawPixels);
		allocator.Deallocate(table);
		allocator.Deallocate(tableHandle);
		allocator.Deallocate(rectangles);
	}
	state.r3 = colorPortAddress;
	rejected = false;
	try {
		openCPort(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected)
		return 44;
	state.r3 = colorPortAddress + 2;
	rejected = false;
	try {
		openCPort(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected || !colorPort->IsColor())
		return 54;
	state.r3 = colorPortAddress;
	rejected = false;
	try {
		closePort(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected || !globals->colorPortAllocations.count(colorPortAddress))
		return 52;
	globals->grafPorts.SetCurrentPort(*colorPort);
	if (qd->thePort.Get() != colorPortAddress)
		return 45;
	if (!checkTextEditFont(*colorPort)) {
		std::fprintf(stderr, "TextEdit did not inherit color port text settings\n");
		return 55;
	}
	state.r3 = 3;
	state.r4 = 4;
	setOrigin(globals, &state);
	if (colorBits->bounds.left.Get() != 3 || colorBits->bounds.top.Get() != 4 ||
			colorVisible->rgnBBox.left.Get() != 3 || colorVisible->rgnBBox.top.Get() != 4 ||
			colorClip->rgnBBox.left.Get() != INT16_MIN)
		return 46;
	CGContextRef colorContext = globals->grafPorts.ContextOfGrafPort(*colorPort);
	globals->grafPorts.BeginUpdate(*colorPort, {CGRectMake(3, height - 5, 1, 1)});
	state.r3 = 205;
	backColor(globals, &state);
	rect->left = 3;
	rect->right = 4;
	rect->top = 4;
	rect->bottom = 5;
	state.r3 = allocator.ToIntPtr(rect);
	eraseRect(globals, &state);
	const CGRect colorDirty = globals->grafPorts.EndUpdate(*colorPort);
	const auto* colorPixels = static_cast<const uint8_t*>(CGBitmapContextGetData(colorContext));
	if (colorPixels[1] < 220 || colorPixels[1] > 222 ||
			colorDirty.origin.x != 0 || colorDirty.origin.y != height - 1)
		return 47;
	const int screenWidth = qd->screenBits.bounds.right.Get();
	globals->grafPorts.BeginUpdate(*colorPort,
		{CGRectMake(screenWidth + 2, height - 5, 1, 1)});
	rect->left = screenWidth + 2;
	rect->right = screenWidth + 3;
	eraseRect(globals, &state);
	globals->grafPorts.EndUpdate(*colorPort);
	const auto* rightPixel = colorPixels + (screenWidth - 1) * 4;
	if (rightPixel[1] < 220 || rightPixel[1] > 222)
		return 51;
	rect->left = 5;
	rect->right = 10;
	rect->top = 6;
	rect->bottom = 9;
	state.r3 = allocator.ToIntPtr(rect);
	clipRect(globals, &state);
	colorClip = allocator.ToPointer<InterfaceLib::MacRegion>(
		allocator.ToPointer<Common::UInt32>(colorPort->color.clipRgn.Get())->Get());
	if (colorClip->rgnBBox.left.Get() != 5 || colorClip->rgnBBox.top.Get() != 6 ||
			colorClip->rgnBBox.right.Get() != 10 || colorClip->rgnBBox.bottom.Get() != 9)
		return 53;
	classix_close_cport(globals, colorPortAddress);
	if (&globals->grafPorts.GetCurrentPort() != &screen ||
			qd->thePort.Get() != allocator.ToIntPtr(&screen))
		return 48;
	for (uint32_t address : owned)
		if (allocator.GetDetails(address))
			return 49;
	state.r3 = colorPortAddress;
	rejected = false;
	try {
		closeCPort(globals, &state);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected || !allocator.GetDetails(colorPortAddress))
		return 50;
	allocator.Deallocate(colorPort);
	allocator.Deallocate(rect);
	allocator.Deallocate(color);
	{
		const auto drawPicture = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DrawPicture"));
		if (!drawPicture) return 229;
		auto& a = static_cast<Common::Allocator&>(allocator);
		std::vector<uint8_t> picture;
		auto word = [&](uint16_t value) {
			picture.push_back(value >> 8); picture.push_back(value);
		};
		auto dword = [&](uint32_t value) { word(value >> 16); word(value); };
		auto bounds = [&] { word(0); word(0); word(1); word(1); };
		word(0); bounds(); word(0x0098); word(0x8001); bounds();
		word(0); word(0); dword(0); dword(72u << 16); dword(72u << 16);
		word(0); word(8); word(1); word(8);
		dword(0); dword(0); dword(0); dword(0); word(0); word(1);
		word(0); word(0); word(0); word(0);
		word(1); word(65535); word(0); word(0);
		bounds(); bounds(); word(0); picture.insert(picture.end(), {2, 0, 1});
		auto* data = a.Allocate("Destination palette PICT", picture.size());
		std::memcpy(data, picture.data(), picture.size());
		auto* handle = a.Allocate<Common::UInt32>("Destination palette PICT handle");
		handle->Set(allocator.ToIntPtr(data));
		auto* destination = a.Allocate<InterfaceLib::Rect>("Destination palette rectangle");
		*destination = {};
		destination->right = destination->bottom = 1;
		auto* green = a.Allocate<InterfaceLib::ColorSpec>("Destination palette animation");
		*green = {};
		green->rgb.green = 65535;
		auto& window = globals->grafPorts.AllocateColorGrafPort(*destination);
		const uint32_t key = allocator.ToIntPtr(&window);
		globals->windowRegionAllocations.emplace(key, std::vector<uint32_t>{});
		globals->grafPorts.SetCurrentPort(window);
		CGContextRef context = globals->grafPorts.ContextOfGrafPort(window);
		const size_t tableSize = sizeof(InterfaceLib::ColorTable) + 256 * sizeof(InterfaceLib::ColorSpec);
		std::vector<uint8_t> savedTable(tableSize);
		std::memcpy(savedTable.data(), mutableTable, tableSize);
		for (uint32_t index : {5u, 9u}) {
			mutableTable->count = 255;
			for (size_t i = 0; i < 256; ++i) {
				mutableTable->table[i] = {};
				mutableTable->table[i].rgb.blue = 65535;
			}
			mutableTable->table[index].rgb.red = 65535;
			mutableTable->table[index].rgb.blue = 0;
			PPCVM::MachineState draw{};
			draw.r3 = allocator.ToIntPtr(handle);
			draw.r4 = allocator.ToIntPtr(destination);
			globals->grafPorts.BeginUpdate(window, {CGRectMake(0, 0, 1, 1)});
			drawPicture(globals, &draw);
			globals->grafPorts.EndUpdate(window);
			const auto* pixels = static_cast<const uint8_t*>(CGBitmapContextGetData(context));
			if (pixels[1] != 255 || pixels[2] || pixels[3]) return 230;
			PPCVM::MachineState animate{};
			animate.r3 = index; animate.r4 = 0; animate.r5 = allocator.ToIntPtr(green);
			try {
				setEntries(globals, &animate);
			} catch (const std::runtime_error&) {
				// This headless fixture has no channel for publishing the recolored surface.
				if (globals->uiChannel) throw;
			}
			if (pixels[1] || pixels[2] != 255 || pixels[3]) {
				std::fprintf(stderr, "Window PICT animation did not follow the live device palette\n");
				return 231;
			}
		}
		std::memcpy(mutableTable, savedTable.data(), tableSize);
		globals->windowRegionAllocations.erase(key);
		globals->grafPorts.SetCurrentPort(screen);
		globals->grafPorts.DestroyGrafPort(window);
		allocator.Deallocate(&window);
		for (void* allocation : {static_cast<void*>(data), static_cast<void*>(handle),
				static_cast<void*>(destination), static_cast<void*>(green)})
			allocator.Deallocate(allocation);
	}
	if (const char* benchmark = std::getenv("COCAINE_TEST_COPYMASK_BENCH")) {
		const int iterations = std::max(1, std::min(1000, std::atoi(benchmark)));
		auto& a = static_cast<Common::Allocator&>(allocator);
		std::vector<void*> allocations;
		auto bitmap = [&](int width, int height, uint8_t index) {
			auto* map = a.Allocate<InterfaceLib::PixMap>("CopyMask benchmark bitmap");
			auto* data = a.Allocate("CopyMask benchmark pixels", width * height);
			auto* table = a.AllocateVariableSize<InterfaceLib::ColorTable, InterfaceLib::ColorSpec>(
				"CopyMask benchmark palette", 256);
			auto* handle = a.Allocate<Common::UInt32>("CopyMask benchmark palette handle");
			allocations.insert(allocations.end(), {map, data, table, handle});
			std::memset(data, index, width * height);
			*table = {};
			table->count = 255;
			for (int i = 0; i < 256; ++i) {
				table->table[i] = {};
				table->table[i].value = i;
				table->table[i].rgb.red = table->table[i].rgb.green =
					table->table[i].rgb.blue = i * 257;
			}
			handle->Set(allocator.ToIntPtr(table));
			*map = {};
			map->baseAddr.Set(allocator.ToIntPtr(data));
			map->rowBytes = static_cast<int16_t>(0x8000 | width);
			map->bounds.right = width; map->bounds.bottom = height;
			map->pixelSize = map->cmpSize = 8; map->cmpCount = 1;
			map->pmTable.Set(allocator.ToIntPtr(handle));
			return map;
		};
		auto* small = bitmap(64, 64, 64);
		auto* large = bitmap(1726, 1030, 64);
		auto* mask = bitmap(100, 25, 255);
		auto* maskData = allocator.ToPointer<uint8_t>(mask->baseAddr.Get());
		auto* rectangles = a.AllocateVariableSize<InterfaceLib::Rect, InterfaceLib::Rect>(
			"CopyMask benchmark rectangles", 2);
		allocations.push_back(rectangles);
		rectangles[0] = {};
		rectangles[0].right = rectangles[0].bottom = 25;
		rectangles[1] = rectangles[0];
		rectangles[2] = {};
		rectangles[2].left = 100; rectangles[2].top = 100;
		rectangles[2].right = 125; rectangles[2].bottom = 125;
		InterfaceLib::Rect outputBounds{};
		outputBounds.right = 1726; outputBounds.bottom = 1030;
		auto& output = globals->grafPorts.AllocateColorGrafPort(outputBounds);
		globals->grafPorts.SetCurrentPort(output);
		PPCVM::MachineState masked{};
		masked.r4 = allocator.ToIntPtr(mask);
		masked.r5 = allocator.ToIntPtr(&output.gray.portBits);
		masked.r6 = allocator.ToIntPtr(&rectangles[0]);
		masked.r7 = allocator.ToIntPtr(&rectangles[1]);
		masked.r8 = allocator.ToIntPtr(&rectangles[2]);
		for (bool weighted : {false, true}) {
			for (int y = 0; y < 25; ++y)
				for (int x = 0; x < 25; ++x)
					maskData[y * 100 + x] = (x - 12) * (x - 12) + (y - 12) * (y - 12) <= 144 ?
						(weighted ? 128 : 0) : 255;
			for (auto* source : {small, large}) {
				masked.r3 = allocator.ToIntPtr(source);
				globals->grafPorts.BeginUpdate(output, {CGRectMake(0, 0, 1726, 1030)});
				classix_copy_mask(globals, &masked);
				const auto start = std::chrono::steady_clock::now();
				for (int i = 0; i < iterations; ++i) classix_copy_mask(globals, &masked);
				const double milliseconds = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - start).count() / iterations;
				std::fprintf(stderr, "COPYMASK_BENCH source=%dx%d destination=1726x1030 mask=%s iterations=%d ms/call=%.3f\n",
					source->bounds.right.Get(), source->bounds.bottom.Get(),
					weighted ? "weighted" : "opaque", iterations, milliseconds);
				globals->grafPorts.EndUpdate(output);
			}
		}
		masked.r3 = allocator.ToIntPtr(small);
		masked.r5 = allocator.ToIntPtr(large);
		for (int y = 0; y < 25; ++y)
			for (int x = 0; x < 25; ++x)
				maskData[y * 100 + x] = (x - 12) * (x - 12) + (y - 12) * (y - 12) <= 144 ? 0 : 255;
		classix_copy_mask(globals, &masked);
		const auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < iterations; ++i) classix_copy_mask(globals, &masked);
		const double milliseconds = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - start).count() / iterations;
		std::fprintf(stderr, "COPYMASK_BENCH raw destination=1726x1030 iterations=%d ms/call=%.3f\n",
			iterations, milliseconds);
		globals->grafPorts.SetCurrentPort(screen);
		globals->grafPorts.DestroyGrafPort(output);
		allocator.Deallocate(&output);
		for (auto* allocation : allocations) allocator.Deallocate(allocation);
	}
	unload(globals);
	allocator.Deallocate(portOutput);
	allocator.Deallocate(qd);
	dlclose(library);
	return 0;
}
