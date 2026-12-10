# ClassixInterfaceQDOffscreen patches; included in Classix execution order.
  set(classix_qdoffscreen_cpp "${classix_compat_dir}/InterfaceLib/QDOffscreen.cpp")
  file(READ ${classix_qdoffscreen_cpp} classix_qdoffscreen_text)
  classix_replace(
    "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\""
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "#include \"NotImplementedException.h\""
    [=[#include "NotImplementedException.h"
#include <cstring>
#include <iostream>
#include <limits>
#include <algorithm>
#include <stdexcept>
#include <vector>

namespace
{
	struct __attribute__((packed)) ClassixGWorldPixMap
	{
		Common::UInt32 baseAddr;
		Common::SInt16 rowBytes;
		InterfaceLib::Rect bounds;
		Common::SInt16 pmVersion;
		Common::SInt16 packType;
		Common::SInt32 packSize;
		Common::SInt32 hRes;
		Common::SInt32 vRes;
		Common::SInt16 pixelType;
		Common::SInt16 pixelSize;
		Common::SInt16 cmpCount;
		Common::SInt16 cmpSize;
		Common::UInt32 pixelFormat;
		Common::UInt32 pmTable;
		Common::UInt32 pmExt;
	};
	static_assert(sizeof(ClassixGWorldPixMap) == 50);
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_GetGWorld(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetGWorld(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0 || state->r4 == 0)
		throw std::invalid_argument("GetGWorld requires port and device output pointers");

	const uint32_t portOutput = state->r3;
	const uint32_t deviceOutput = state->r4;
	state->r3 = 0;
	InterfaceLib_GetMainDevice(globals, state);
	const uint32_t deviceHandle = state->r3;
	state->r3 = portOutput;
	state->r4 = deviceOutput;

	auto* port = globals->allocator.ToPointer<Common::UInt32>(portOutput);
	port->Set(globals->allocator.ToIntPtr(&globals->grafPorts.GetCurrentPort().color));
	auto* device = globals->allocator.ToPointer<Common::UInt32>(deviceOutput);
	device->Set(deviceHandle);
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  if(NOT classix_qdoffscreen_text MATCHES "tracedPorts")
  classix_replace(
    "void InterfaceLib_SetGWorld(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetGWorld(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
    		// Null ports can be restored by callers before a real port exists.
    		return;
	auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);
	if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			traceDrawing != nullptr && *traceDrawing != '\0' && *traceDrawing != '0') {
		const auto details = globals->allocator.GetDetails(state->r3);
		const std::string name = details ? details->GetAllocationName() : "";
		if (name.find("Window:") != std::string::npos ||
				name.find("GWorld") != std::string::npos)
			std::cerr << "SETGWORLD port=0x" << std::hex << state->r3
				<< " caller=0x" << state->lr << std::dec << " name="
				<< (name.empty() ? "<unknown>" : name) << std::endl;
	}
	globals->grafPorts.SetCurrentPort(*port);
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  endif()
  classix_replace(
    "#include <stdexcept>\n#include <vector>"
    "#include <stdexcept>\n#include <unordered_set>\n#include <vector>"
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    [=[	auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);
	if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			traceDrawing != nullptr && *traceDrawing != '\0' && *traceDrawing != '0') {]=]
    [=[	auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);
	static thread_local std::unordered_set<uint64_t> tracedPorts;
	if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			traceDrawing != nullptr && *traceDrawing != '\0' && *traceDrawing != '0' &&
			tracedPorts.insert((uint64_t{state->lr} << 32) | state->r3).second) {]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_DisposeGWorld(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DisposeGWorld(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("DisposeGWorld requires a GWorldPtr");
	auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);
	if (!port->IsColor())
		throw std::invalid_argument("DisposeGWorld requires a color port");

	const uint32_t pixMapHandleAddress = port->color.portPixMap.Get();
	if (pixMapHandleAddress == 0)
		throw std::runtime_error("DisposeGWorld found no PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(pixMapHandleAddress)->Get();
	const auto pixMapDetails = globals->allocator.GetDetails(pixMapAddress);
	if (pixMapAddress == 0 || !pixMapDetails ||
			globals->allocator.GetAllocationOffset(pixMapAddress) != 0)
		throw std::runtime_error("DisposeGWorld found an invalid PixMap allocation");

	globals->gworldPixMapPorts.erase(pixMapAddress);
	globals->pixPatPens.erase(state->r3);
	globals->pixPatBackgrounds.erase(state->r3);
	globals->penPatterns.erase(state->r3);
	globals->grafPorts.DestroyGrafPort(*port);
	globals->allocator.Deallocate(
			globals->allocator.ToPointer<void>(pixMapAddress));
	globals->allocator.Deallocate(port);
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_GetGWorldDevice(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetGWorldDevice(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetGWorldDevice requires a GWorldPtr");
	state->r3 = 0;
	InterfaceLib_GetMainDevice(globals, state);
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_GetGWorldPixMap(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetGWorldPixMap(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetGWorldPixMap requires a GWorldPtr");
	auto* port = globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);
	state->r3 = port->IsColor() ? port->color.portPixMap.Get() : 0;
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_GetPixBaseAddr(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetPixBaseAddr(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetPixBaseAddr requires a PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (pixMapAddress == 0) {
		state->r3 = 0;
		return;
	}
	const auto details = globals->allocator.GetDetails(pixMapAddress);
	if (!details)
		throw std::runtime_error("GetPixBaseAddr received an invalid PixMapHandle");
	const uint32_t offset = globals->allocator.GetAllocationOffset(pixMapAddress);
	if (offset > details->Size() ||
			details->Size() - offset < sizeof(ClassixGWorldPixMap))
		throw std::runtime_error("GetPixBaseAddr received an incomplete PixMap");
	const auto* pixMap =
		globals->allocator.ToPointer<ClassixGWorldPixMap>(pixMapAddress);
	const uint32_t baseAddress = pixMap->baseAddr.Get();
	state->r3 = baseAddress;
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_GetPixelsState(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetPixelsState(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetPixelsState requires a PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto details = globals->allocator.GetDetails(pixMapAddress);
	if (pixMapAddress == 0 || !details)
		throw std::runtime_error("GetPixelsState received an invalid PixMapHandle");
	const uint32_t offset = globals->allocator.GetAllocationOffset(pixMapAddress);
	if (offset > details->Size() ||
			details->Size() - offset < sizeof(ClassixGWorldPixMap))
		throw std::runtime_error("GetPixelsState received an incomplete PixMap");

	constexpr uint32_t pixelsLocked = 1u << 7;
	state->r3 = pixelsLocked;
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_SetPixelsState(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetPixelsState(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("SetPixelsState requires a PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto details = globals->allocator.GetDetails(pixMapAddress);
	if (pixMapAddress == 0 || !details)
		throw std::runtime_error("SetPixelsState received an invalid PixMapHandle");
	const uint32_t offset = globals->allocator.GetAllocationOffset(pixMapAddress);
	if (offset > details->Size() ||
			details->Size() - offset < sizeof(ClassixGWorldPixMap))
		throw std::runtime_error("SetPixelsState received an incomplete PixMap");

	// Guest pixel storage is fixed in memory, so it cannot be unlocked or purged.
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_GetPixRowBytes(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetPixRowBytes(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetPixRowBytes requires a PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (pixMapAddress == 0) {
		state->r3 = 0;
		return;
	}
	const auto* pixMap =
		globals->allocator.ToPointer<ClassixGWorldPixMap>(pixMapAddress);
	state->r3 = static_cast<uint16_t>(pixMap->rowBytes) & 0x3fff;
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_LockPixels(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LockPixels(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("LockPixels requires a PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	state->r3 = pixMapAddress != 0;
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_UnlockPixels(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_UnlockPixels(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("UnlockPixels requires a PixMapHandle");
	const uint32_t pixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (pixMapAddress == 0 || !globals->allocator.GetDetails(pixMapAddress))
		throw std::runtime_error("UnlockPixels received an invalid PixMapHandle");
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  classix_replace(
    "void InterfaceLib_NewGWorld(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NewGWorld(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0 || state->r5 == 0)
		throw std::invalid_argument("NewGWorld requires output and bounds pointers");
	const uint32_t worldOutput = state->r3;
	int16_t pixelDepth = static_cast<int16_t>(state->r4);
	if (pixelDepth == 0)
		pixelDepth = 8;
	if (pixelDepth != 8)
		throw std::invalid_argument("NewGWorld currently supports 8-bit worlds");

	const InterfaceLib::Rect bounds =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r5);
	const int32_t width = bounds.right - bounds.left;
	const int32_t height = bounds.bottom - bounds.top;
	if (width <= 0 || width > 0x3fff ||
			height <= 0 || height > std::numeric_limits<int16_t>::max())
		throw std::invalid_argument("NewGWorld received invalid bounds");

	std::vector<uint8_t> paletteStorage;
	const InterfaceLib::Palette* palette = nullptr;
	if (state->r6 != 0) {
		const uint32_t tableAddress =
			globals->allocator.ToPointer<Common::UInt32>(state->r6)->Get();
		const auto tableDetails = globals->allocator.GetDetails(tableAddress);
		if (tableAddress == 0 || !tableDetails)
			throw std::runtime_error("NewGWorld received an invalid CTabHandle");
		const uint32_t tableOffset =
			globals->allocator.GetAllocationOffset(tableAddress);
		if (tableOffset > tableDetails->Size() ||
				tableDetails->Size() - tableOffset < sizeof(InterfaceLib::ColorTable))
			throw std::runtime_error("NewGWorld received an incomplete color table");
		const auto* colorTable =
			globals->allocator.ToPointer<InterfaceLib::ColorTable>(tableAddress);
		const int32_t entries = static_cast<int16_t>(colorTable->count) + 1;
		if (entries <= 0 || entries > std::numeric_limits<int16_t>::max())
			throw std::runtime_error("NewGWorld received an empty color table");
		const size_t tableSize = sizeof(InterfaceLib::ColorTable) +
			static_cast<size_t>(entries) * sizeof(InterfaceLib::ColorSpec);
		if (tableSize > tableDetails->Size() - tableOffset)
			throw std::runtime_error("NewGWorld received a truncated color table");

		const size_t paletteSize = sizeof(InterfaceLib::Palette) +
			static_cast<size_t>(entries) * sizeof(InterfaceLib::ColorInfo);
		paletteStorage.assign(paletteSize, 0);
		auto* copiedPalette =
			reinterpret_cast<InterfaceLib::Palette*>(paletteStorage.data());
		copiedPalette->pmEntries = entries;
		for (int16_t i = 0; i < entries; ++i)
			copiedPalette->pmInfo[i].ciRGB = colorTable->table[i].rgb;
		palette = copiedPalette;
	}

	InterfaceLib::UGrafPort& port =
		globals->grafPorts.AllocateColorGrafPort(bounds, palette, "GWorld");
	const uint32_t supportPixMapHandleAddress = port.color.portPixMap.Get();
	const uint32_t supportPixMapAddress =
		globals->allocator.ToPointer<Common::UInt32>(supportPixMapHandleAddress)->Get();
	const auto* supportPixMap =
		globals->allocator.ToPointer<InterfaceLib::PixMap>(supportPixMapAddress);

	const size_t pixelBytes = static_cast<size_t>(width) * height;
	const size_t handleOffset =
		(sizeof(ClassixGWorldPixMap) + pixelBytes + 3) & ~size_t{3};
	const size_t allocationSize = handleOffset + sizeof(Common::UInt32);
	uint8_t* storage =
		globals->allocator.Allocate("GWorld PixMap and pixels", allocationSize);
	const uint32_t pixelAddress = globals->allocator.ToIntPtr(
			storage + sizeof(ClassixGWorldPixMap));
	std::memset(storage, 0, allocationSize);
	auto* pixMap = reinterpret_cast<ClassixGWorldPixMap*>(storage);
	pixMap->baseAddr.Set(globals->allocator.ToIntPtr(
			storage + sizeof(ClassixGWorldPixMap)));
	pixMap->rowBytes = static_cast<int16_t>(width | 0x8000);
	pixMap->bounds = bounds;
	pixMap->hRes = 72 << 16;
	pixMap->vRes = 72 << 16;
	pixMap->pixelSize = pixelDepth;
	pixMap->cmpCount = 1;
	pixMap->cmpSize = pixelDepth;
	pixMap->pixelFormat = 0x08;
	pixMap->pmTable = state->r6 == 0 ? supportPixMap->pmTable : state->r6;

	auto* pixMapHandle =
		reinterpret_cast<Common::UInt32*>(storage + handleOffset);
	pixMapHandle->Set(globals->allocator.ToIntPtr(pixMap));
	port.color.portPixMap.Set(globals->allocator.ToIntPtr(pixMapHandle));
	globals->gworldPixMapPorts[globals->allocator.ToIntPtr(pixMap)] =
		globals->allocator.ToIntPtr(&port);
	globals->allocator.ToPointer<Common::UInt32>(worldOutput)->Set(
			globals->allocator.ToIntPtr(&port));
	state->r3 = 0;
}]=]
    classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  if(NOT classix_qdoffscreen_text MATCHES "classix_discard_color_cache")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_color.h\""
      classix_qdoffscreen_text "${classix_qdoffscreen_text}")
    classix_replace( "globals->gworldPixMapPorts.erase(pixMapAddress);"
      "classix_discard_color_cache(globals, globals->allocator.ToPointer<ClassixGWorldPixMap>(pixMapAddress)->pmTable.Get());\n\tglobals->gworldPixMapPorts.erase(pixMapAddress);"
      classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  endif()
  if(NOT classix_qdoffscreen_text MATCHES "classix_discard_color_cache")
    message(FATAL_ERROR "Could not patch Classix GWorld color cache cleanup")
  endif()
  if(NOT classix_qdoffscreen_text MATCHES "classix_prepare_window_pixels\\(globals")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_screen_pixels.h\""
      classix_qdoffscreen_text "${classix_qdoffscreen_text}")
    classix_replace(
      "\tconst uint32_t baseAddress = pixMap->baseAddr.Get();\n\tstate->r3 = baseAddress;"
      "\tuint32_t baseAddress = pixMap->baseAddr.Get();\n\tclassix_prepare_window_pixels(globals, pixMapAddress, baseAddress);\n\tstate->r3 = baseAddress;"
      classix_qdoffscreen_text "${classix_qdoffscreen_text}")
    classix_replace(
      "\t\tthrow std::runtime_error(\"UnlockPixels received an invalid PixMapHandle\");"
      "\t\tthrow std::runtime_error(\"UnlockPixels received an invalid PixMapHandle\");\n\tclassix_publish_window_pixels(globals);"
      classix_qdoffscreen_text "${classix_qdoffscreen_text}")
  endif()
  if(NOT classix_qdoffscreen_text MATCHES "classix_prepare_window_pixels\\(globals" OR
     NOT classix_qdoffscreen_text MATCHES "classix_publish_window_pixels\\(globals\\)")
    message(FATAL_ERROR "Could not connect Classix direct screen pixels")
  endif()
  file(WRITE ${classix_qdoffscreen_cpp} "${classix_qdoffscreen_text}")
