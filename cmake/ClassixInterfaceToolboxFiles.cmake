# ClassixInterfaceToolboxFiles patches; included in Classix execution order.
# ClassixInterfaceFilesWindows patches; included in Classix execution order.
  set(classix_unknown_cpp "${classix_compat_dir}/InterfaceLib/Unknown.cpp")
  file(READ ${classix_unknown_cpp} classix_unknown_text)
  classix_replace( "#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"kernel/classix_pixpat.h\"\n#include \"kernel/classix_window_manager.h\""
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_LoadResource(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "" classix_unknown_text "${classix_unknown_text}")
  if(classix_unknown_text MATCHES "void InterfaceLib_LoadResource\\(")
    message(FATAL_ERROR "Could not relocate Classix LoadResource")
  endif()
  classix_replace(
    "void InterfaceLib_DrawText(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DrawText(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t firstByte = static_cast<int16_t>(state->r4);
	const int16_t byteCount = static_cast<int16_t>(state->r5);
	if (firstByte < 0 || byteCount < 0)
		throw std::invalid_argument("DrawText received a negative text range");
	if (byteCount == 0)
		return;
	if (state->r3 == 0)
		throw std::invalid_argument("DrawText requires a text buffer");
	const auto textDetails = globals->allocator.GetDetails(state->r3);
	if (!textDetails)
		throw std::invalid_argument("DrawText received an invalid text buffer");
	const size_t textOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (textOffset > textDetails->Size() ||
			static_cast<size_t>(firstByte) >
				textDetails->Size() - textOffset ||
			static_cast<size_t>(byteCount) >
				textDetails->Size() - textOffset - firstByte)
		throw std::invalid_argument("DrawText range exceeds its allocation");

	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (context == nullptr)
		throw std::runtime_error("DrawText requires a graphics context");
	const int16_t penH = port.IsColor()
		? static_cast<int16_t>(port.color.pnLoc.h)
		: static_cast<int16_t>(port.gray.pnLoc.h);
	const int16_t penV = port.IsColor()
		? static_cast<int16_t>(port.color.pnLoc.v)
		: static_cast<int16_t>(port.gray.pnLoc.v);
	const CGFloat textSize = std::max<int16_t>(
		1, port.IsColor() ? port.color.txSize : port.gray.txSize);
	const CGFloat contextHeight =
		static_cast<CGFloat>(CGBitmapContextGetHeight(context));
	const CGPoint start = CGPointMake(penH, contextHeight - penV);
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	if (trace != nullptr && *trace != '\0') {
		static unsigned int drawTextTraceCount = 0;
		if (drawTextTraceCount++ < 128)
			std::fprintf(stderr,
				"CLASSIX_DRAWTEXT_TRACE count=%u first=%d bytes=%d "
				"pen=(%d,%d)\n",
				drawTextTraceCount, firstByte, byteCount, penH, penV);
	}
	const char* text = globals->allocator.ToPointer<const char>(state->r3) +
		firstByte;
	CGContextSetTextPosition(context, start.x, start.y);
	CGContextShowText(context, text, static_cast<size_t>(byteCount));
	const CGPoint end = CGContextGetTextPosition(context);
	if (port.IsColor())
		port.color.pnLoc.h = static_cast<int16_t>(std::lround(end.x));
	else
		port.gray.pnLoc.h = static_cast<int16_t>(std::lround(end.x));

	const CGFloat left = std::min(start.x, end.x);
	const CGFloat width = std::max<CGFloat>(1, std::abs(end.x - start.x));
	const CGRect dirty = CGRectMake(left, start.y, width, textSize);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (!globals->grafPorts.UpdateRegion(port, dirty))
		globals->ipc().PerformAction<void>(
			InterfaceLib::IPCMessage::SetDirtyRect, key, dirty);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  if(NOT classix_unknown_text MATCHES "DrawText range exceeds its allocation")
    message(FATAL_ERROR "Could not implement Classix DrawText")
  endif()
  classix_replace(
    [=[void InterfaceLib_AnimatePalette(InterfaceLib::Globals* globals, MachineState* state)
{
	uint32_t portAddress = state->r3;
	uint32_t colorTablePointer = *globals->allocator.ToPointer<Common::UInt32>(state->r4);
	
	InterfaceLib::ColorTable& newTable = *globals->allocator.ToPointer<ColorTable>(colorTablePointer);
	InterfaceLib::UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(portAddress);
	int16_t sourceIndex = static_cast<int16_t>(state->r5);
	int16_t destinationIndex = static_cast<int16_t>(state->r6);
	int16_t length = static_cast<int16_t>(state->r7);
	
	if (InterfaceLib::ColorTable* table = globals->grafPorts.ColorTableOfGrafPort(port))
	if (InterfaceLib::Palette* palette = globals->grafPorts.PaletteOfGrafPort(port))
	{
		const int16_t limit = std::min<int16_t>({
			length,
			newTable.count - sourceIndex,
			table->count - destinationIndex,
			palette->pmEntries - destinationIndex});
		
		for (int16_t i = 0; i < limit; i++)
		{
			const RGBColor& color = newTable.table[sourceIndex + i].rgb;
			table->table[destinationIndex + i].rgb = color;
			palette->pmInfo[destinationIndex + i].ciRGB = color;
		}
	}
	
	globals->ipc().PerformAction<void>(IPCMessage::RequestUpdate, portAddress);
}]=]
    [=[void InterfaceLib_AnimatePalette(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t portAddress = state->r3;
	if (portAddress == 0 || state->r4 == 0)
		throw std::invalid_argument("AnimatePalette requires a port and color table");
	const uint32_t colorTablePointer =
		*globals->allocator.ToPointer<Common::UInt32>(state->r4);
	if (colorTablePointer == 0)
		throw std::invalid_argument("AnimatePalette received a null color table");

	InterfaceLib::ColorTable& newTable =
		*globals->allocator.ToPointer<ColorTable>(colorTablePointer);
	InterfaceLib::UGrafPort& port =
		*globals->allocator.ToPointer<UGrafPort>(portAddress);
	const int16_t sourceIndex = static_cast<int16_t>(state->r5);
	const int16_t destinationIndex = static_cast<int16_t>(state->r6);
	const int16_t length = static_cast<int16_t>(state->r7);
	if (sourceIndex < 0 || destinationIndex < 0 || length < 0)
		throw std::invalid_argument("AnimatePalette received a negative range");

	size_t recoloredPixels = 0;
	std::vector<ClassixPaletteSurfaceUpdate> paletteUpdates;
	int16_t appliedCount = 0;
	InterfaceLib::ColorTable* table =
		globals->grafPorts.ColorTableOfGrafPort(port);
	InterfaceLib::Palette* palette =
		globals->grafPorts.PaletteOfGrafPort(port);
	if (table != nullptr && palette != nullptr) {
		const int16_t limit = static_cast<int16_t>(std::max<int32_t>(0, std::min<int32_t>({
			length,
			static_cast<int32_t>(newTable.count) + 1 - sourceIndex,
			static_cast<int32_t>(table->count) + 1 - destinationIndex,
			static_cast<int32_t>(palette->pmEntries) - destinationIndex})));
		appliedCount = limit;

		std::vector<RGBColor> colors;
		std::vector<uint32_t> paletteColors;
		colors.reserve(static_cast<size_t>(limit));
		paletteColors.reserve(static_cast<size_t>(limit));
		for (int16_t i = 0; i < limit; ++i) {
			const RGBColor newColor = newTable.table[sourceIndex + i].rgb;
			colors.push_back(newColor);
			paletteColors.push_back(
				(static_cast<uint32_t>(static_cast<uint16_t>(newColor.red) >> 8) << 16) |
				(static_cast<uint32_t>(static_cast<uint16_t>(newColor.green) >> 8) << 8) |
				(static_cast<uint16_t>(newColor.blue) >> 8));
		}

		recoloredPixels = ClassixApplyPictPalettePixels(
			destinationIndex, paletteColors.data(), paletteColors.size(),
			&paletteUpdates);

		for (int16_t i = 0; i < limit; ++i) {
			table->table[destinationIndex + i].rgb = colors[i];
			palette->pmInfo[destinationIndex + i].ciRGB = colors[i];
		}
	}

	for (const ClassixPaletteSurfaceUpdate& update : paletteUpdates) {
		UGrafPort* updatedPort =
			globals->allocator.ToPointer<UGrafPort>(update.portAddress);
		if (updatedPort == nullptr)
			throw std::runtime_error(
				"AnimatePalette tracked an invalid graf-port address");
		if (!globals->grafPorts.UpdateRegion(*updatedPort, update.dirtyRect))
			globals->ipc().PerformAction<void>(
				IPCMessage::SetDirtyRect, update.portAddress, update.dirtyRect);
	}

	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	static unsigned int traceCount = 0;
	if (trace != nullptr && *trace != '\0' && traceCount < 64) {
		std::fprintf(stderr,
			"CLASSIX_ANIMATE_PALETTE port=0x%08x source=%d destination=%d "
			"count=%d rate=%u recolored=%zu\n",
			static_cast<unsigned int>(portAddress), sourceIndex,
			destinationIndex, appliedCount,
			static_cast<unsigned int>(state->r8), recoloredPixels);
		++traceCount;
	}
	globals->ipc().PerformAction<void>(IPCMessage::RequestUpdate, portAddress);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  if(NOT classix_unknown_text MATCHES "CLASSIX_ANIMATE_PALETTE")
    message(FATAL_ERROR "Could not patch Classix AnimatePalette")
  endif()
  classix_replace(
    "\tglobals->ipc().PerformAction<void>(IPCMessage::RequestUpdate, portAddress);"
    "\tif (globals->windowRegionAllocations.count(portAddress))\n\t\tglobals->ipc().PerformAction<void>(IPCMessage::RequestUpdate, portAddress);"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_DisposeRoutineDescriptor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DisposeRoutineDescriptor(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_DisposePtr(globals, state);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace( "#include <algorithm>"
    [=[#include <algorithm>
#include <cmath>
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include "PEF/Structures.h"
#include "PPCVM/Interpreter/Interpreter.h"
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <mutex>
#include <unordered_map>
#include <vector>
#include "kernel/classic68k.h"
#include "kernel/classix_sound.h"
#include "kernel/classix_pict.h"

namespace
{
	void DrawClassicPatternTile(void* info, CGContextRef context)
	{
		CGContextDrawImage(context, CGRectMake(0, 0, 8, 8), static_cast<CGImageRef>(info));
	}

	void ReleaseClassicPatternTile(void* info)
	{
		CGImageRelease(static_cast<CGImageRef>(info));
	}
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "using namespace InterfaceLib;"
    [=[using namespace InterfaceLib;

namespace {
	struct ClassixAppendedMenuItem {
		std::string title;
		uint8_t mark = 0;
		bool enabled = true;
	};
	std::unordered_map<const Resources::MENU*,
		std::vector<ClassixAppendedMenuItem>> classixAppendedMenuItems;
}

bool ClassixSetAppendedMenuMark(const Resources::MENU* menu, uint16_t itemIndex,
		uint8_t mark)
{
	auto appended = classixAppendedMenuItems.find(menu);
	if (appended == classixAppendedMenuItems.end() || itemIndex == 0 ||
			itemIndex > appended->second.size())
		return false;
	appended->second[itemIndex - 1].mark = mark;
	return true;
}

bool ClassixSetAppendedMenuEnabled(const Resources::MENU* menu,
		uint16_t itemIndex, bool enabled)
{
	auto appended = classixAppendedMenuItems.find(menu);
	if (appended == classixAppendedMenuItems.end() || itemIndex == 0 ||
			itemIndex > appended->second.size())
		return false;
	appended->second[itemIndex - 1].enabled = enabled;
	return true;
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_UnionRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_UnionRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0 || state->r4 == 0 || state->r5 == 0)
		throw std::invalid_argument("UnionRect requires two source rectangles and a destination");

	const InterfaceLib::Rect first =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const InterfaceLib::Rect second =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r4);
	auto* destination =
		globals->allocator.ToPointer<InterfaceLib::Rect>(state->r5);
	const bool firstEmpty =
		first.bottom <= first.top || first.right <= first.left;
	const bool secondEmpty =
		second.bottom <= second.top || second.right <= second.left;

	InterfaceLib::Rect result;
	if (firstEmpty && secondEmpty)
	{
		result.top = 0;
		result.left = 0;
		result.bottom = 0;
		result.right = 0;
	}
	else if (firstEmpty)
		result = second;
	else if (secondEmpty)
		result = first;
	else
	{
		result.top = std::min<int16_t>(first.top, second.top);
		result.left = std::min<int16_t>(first.left, second.left);
		result.bottom = std::max<int16_t>(first.bottom, second.bottom);
		result.right = std::max<int16_t>(first.right, second.right);
	}
	*destination = result;
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_GetCursor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetCursor(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* resource = globals->resources().GetRawResource(
		Common::FourCharCode("CURS"), static_cast<uint16_t>(state->r3));
	state->r3 = resource == nullptr
		? 0 : globals->allocator.ToIntPtr(&resource->handle());
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_SetCursor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetCursor(InterfaceLib::Globals*, MachineState*)
{
	// Guest cursor shapes are not forwarded to the native window yet.
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_AppendMenu(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_AppendMenu(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0 || state->r4 == 0)
		throw std::invalid_argument("AppendMenu requires a menu and item string");
	const uint32_t menuAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto menuDetails = globals->allocator.GetDetails(menuAddress);
	if (menuAddress == 0 || !menuDetails)
		throw std::runtime_error("AppendMenu received an invalid menu handle");
	const uint32_t menuOffset = globals->allocator.GetAllocationOffset(menuAddress);
	if (menuOffset > menuDetails->Size() ||
			menuDetails->Size() - menuOffset < sizeof(Resources::MENU))
		throw std::runtime_error("AppendMenu received an incomplete menu");
	const auto* menu = globals->allocator.ToPointer<Resources::MENU>(menuAddress);

	const auto stringDetails = globals->allocator.GetDetails(state->r4);
	if (!stringDetails)
		throw std::runtime_error("AppendMenu received an invalid item string");
	const uint32_t stringOffset = globals->allocator.GetAllocationOffset(state->r4);
	if (stringOffset >= stringDetails->Size())
		throw std::runtime_error("AppendMenu received an incomplete item string");
	const uint8_t length = *globals->allocator.ToPointer<uint8_t>(state->r4);
	if (length > stringDetails->Size() - stringOffset - 1)
		throw std::runtime_error("AppendMenu item string exceeds its allocation");
	const uint8_t* characters =
		globals->allocator.ToPointer<uint8_t>(state->r4 + 1);
	std::vector<ClassixAppendedMenuItem>& items = classixAppendedMenuItems[menu];
	std::string title;
	for (uint32_t index = 0; index < length; ++index) {
		if (characters[index] == ';') {
			items.push_back({title.empty() ? "-" : title, 0});
			title.clear();
		} else {
			title.push_back(static_cast<char>(characters[index]));
		}
	}
	if (!title.empty())
		items.push_back({title, 0});

	if (std::find(globals->menus.begin(), globals->menus.end(), menu) !=
			globals->menus.end())
		InterfaceLib_DrawMenuBar(globals, state);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "\t\t\tglobals->ipc().PerformAction<void>(IPCMessage::InsertMenuItem, menuId, title, keyEquivalent, enabled);\n\t\t\ti++;\n\t\t}\n\t}\n}"
    [=[			globals->ipc().PerformAction<void>(IPCMessage::InsertMenuItem, menuId, title, keyEquivalent, enabled);
			if (menuItem->GetCharacterMark() != 0)
				globals->ipc().PerformAction<void>(
					IPCMessage::CheckItem, menuId,
					static_cast<uint16_t>(i - 1), true);
			i++;
		}
		auto appendedItems = classixAppendedMenuItems.find(menu);
		if (appendedItems != classixAppendedMenuItems.end()) {
			for (const ClassixAppendedMenuItem& item : appendedItems->second) {
				globals->ipc().PerformAction<void>(
					IPCMessage::InsertMenuItem, menuId, item.title, '\0', item.enabled);
				if (item.mark != 0)
					globals->ipc().PerformAction<void>(
						IPCMessage::CheckItem, menuId,
						static_cast<uint16_t>(i - 1), true);
				i++;
			}
		}
	}
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "globals->ipc().PerformAction<void>(IPCMessage::InsertMenu, menuId, menu->GetTitle());"
    "globals->ipc().PerformAction<void>(IPCMessage::InsertMenu, menuId, menu->GetTitle(), (menu->enableFlags & 1) != 0);"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_DeleteMenu(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DeleteMenu(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint16_t menuId = static_cast<uint16_t>(state->r3);
	auto appended = classixAppendedMenuItems.begin();
	while (appended != classixAppendedMenuItems.end()) {
		if (static_cast<uint16_t>(appended->first->menuId) == menuId)
			appended = classixAppendedMenuItems.erase(appended);
		else
			++appended;
	}
	globals->menus.erase(
		std::remove_if(globals->menus.begin(), globals->menus.end(),
			[menuId](const Resources::MENU* menu) {
				return static_cast<uint16_t>(menu->menuId) == menuId;
			}),
		globals->menus.end());
	InterfaceLib_DrawMenuBar(globals, state);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_CallUniversalProc(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CallUniversalProc(InterfaceLib::Globals* globals, MachineState* state)
{
    	uint32_t procedureAddress = state->r3;
	uint32_t routineProcInfo = state->r4;
	uint8_t routineISA = 1;
    	if (procedureAddress == 0)
		throw std::invalid_argument("CallUniversalProc requires a procedure");
    	const auto procedureDetails = globals->allocator.GetDetails(procedureAddress);
    	if (!procedureDetails)
		throw std::runtime_error("CallUniversalProc received an invalid procedure pointer");
    	const uint32_t procedureOffset = globals->allocator.GetAllocationOffset(procedureAddress);
    	if (procedureDetails->Size() - procedureOffset < sizeof(Common::UInt32))
    		throw std::runtime_error("CallUniversalProc received a truncated procedure descriptor");
    	if (globals->allocator.ToPointer<Common::UInt16>(procedureAddress)->Get() == 0xaafe) {
    		if (procedureDetails->Size() - procedureOffset < 12)
    			throw std::runtime_error("CallUniversalProc received a truncated Routine Descriptor");
    		const uint32_t routineCount =
    			static_cast<uint32_t>(
    				globals->allocator.ToPointer<Common::UInt16>(procedureAddress + 10)->Get()) + 1;
    		const uint32_t available = procedureDetails->Size() - procedureOffset - 12;
    		if (routineCount > available / sizeof(RoutineRecord))
    			throw std::runtime_error("CallUniversalProc received a truncated Routine Descriptor");
    		bool foundRoutine = false;
    		for (uint32_t index = 0; index < routineCount; ++index) {
    			const uint32_t record =
    				procedureAddress + 12 + index * sizeof(RoutineRecord);
    			const uint8_t isa =
    				*globals->allocator.ToPointer<uint8_t>(record + offsetof(RoutineRecord, ISA));
    			if (isa != 1 && routineCount != 1)
    				continue;
    			if (isa > 1)
    				throw std::runtime_error("CallUniversalProc found an unsupported routine ISA");
    			const uint32_t routineFlags =
    				globals->allocator.ToPointer<Common::UInt32>(
    					record + offsetof(RoutineRecord, routineFlags))->Get();
    			if (routineFlags & 1)
    				throw std::runtime_error("CallUniversalProc does not support relative routine descriptors");
    			routineProcInfo =
    				globals->allocator.ToPointer<Common::UInt32>(
    					record + offsetof(RoutineRecord, procInfo))->Get();
    			routineISA = isa;
    			procedureAddress =
    				globals->allocator.ToPointer<Common::UInt32>(
    					record + offsetof(RoutineRecord, procDescriptor))->Get();
    			foundRoutine = true;
    			break;
    		}
    		if (!foundRoutine)
    			throw std::runtime_error("CallUniversalProc found no PowerPC routine in the descriptor");
    	}
	else if ((routineProcInfo == 0x3f1 || routineProcInfo == 0x3c0) &&
			procedureDetails->GetAllocationName().find("Handle") != std::string::npos) {
		routineISA = 0;
	}

    	uint32_t entryPoint = procedureAddress;
    	uint32_t tableOfContents = state->r2;
	if (routineISA == 0) {
		if (routineProcInfo != 0x3f1 && routineProcInfo != 0x3c0)
			throw std::runtime_error("CallUniversalProc does not support this 68k procInfo");
		const char* traceSound = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
		static unsigned int callbackTraceCount = 0;
		const bool traceCallback = (!traceSound || std::strcmp(traceSound, "0") != 0) &&
			callbackTraceCount++ < 128;
		if (traceCallback)
			std::fprintf(stderr,
					"Classix Sound: MixedMode 68k callback entry=0x%08x procInfo=0x%08x "
					"args=0x%08x,0x%08x\n",
					entryPoint, routineProcInfo, state->r5, state->r6);
		constexpr uint32_t stackSize = 1024 * 1024;
		void* callbackStack =
			globals->allocator.Allocate("Mixed Mode 68k callback stack", stackSize);
		struct StackGuard {
			Common::Allocator& allocator;
			void* address;
			~StackGuard() { allocator.Deallocate(address); }
		} stackGuard{globals->allocator, callbackStack};
		const uint32_t stackTop =
			globals->allocator.ToIntPtr(callbackStack) + stackSize;
		const auto callbackAllocation = globals->allocator.GetDetails(entryPoint);
		if (!callbackAllocation)
			throw std::runtime_error("CallUniversalProc received an invalid 68k routine");
		const uint32_t callbackAllocationBase =
			entryPoint - globals->allocator.GetAllocationOffset(entryPoint);
		const uint32_t callbackAllocationSize = callbackAllocation->Size();
		const uint32_t stackBase = globals->allocator.ToIntPtr(callbackStack);
		Classix68kMemoryBridge memoryBridge(globals, state);
		memoryBridge.add_alias(callbackAllocationBase, callbackAllocationSize);
		memoryBridge.add_alias(stackBase, stackSize);
		const std::vector<uint32_t> arguments = routineProcInfo == 0x3c0
			? std::vector<uint32_t>{state->r6, state->r5}
			: std::vector<uint32_t>{state->r5, state->r6};
		uint32_t result = 0;
		std::string callbackError;
		if (!run_classic68k_callback(entryPoint, stackTop, arguments, memoryBridge.memory(),
				result, callbackError)) {
			std::fprintf(stderr, "Classix Sound: MixedMode 68k callback failed: %s\n",
					callbackError.c_str());
			throw std::runtime_error("CallUniversalProc 68k callback failed: " +
					callbackError);
		}
		if (traceCallback)
			std::fprintf(stderr,
					"Classix Sound: MixedMode 68k callback result=0x%08x ppcLR=0x%08x\n",
					result, state->lr);
		state->r3 = result;
		return;
	}
	if (routineISA != 1)
		throw std::runtime_error("CallUniversalProc found an unsupported routine ISA");
    	const auto targetDetails = globals->allocator.GetDetails(procedureAddress);
    	if (!targetDetails)
    		throw std::runtime_error("CallUniversalProc received an invalid routine target");
    	if (targetDetails->GetAllocationName().find("Transition Vector [") == 0) {
    		const uint32_t targetOffset = globals->allocator.GetAllocationOffset(procedureAddress);
    		if (targetDetails->Size() - targetOffset < sizeof(PEF::TransitionVector))
    			throw std::runtime_error("CallUniversalProc received an incomplete transition vector");
    		const auto* transition =
    			globals->allocator.ToPointer<const PEF::TransitionVector>(procedureAddress);
    		entryPoint = transition->EntryPoint.Get();
    		tableOfContents = transition->TableOfContents.Get();
    	} else if (targetDetails->GetAllocationName().find("Instantiable section") == 0) {
    		const uint32_t targetOffset = globals->allocator.GetAllocationOffset(procedureAddress);
    		if (targetOffset > targetDetails->Size())
    			throw std::runtime_error("CallUniversalProc received an invalid routine offset");
    		const uint32_t available = targetDetails->Size() - targetOffset;
    		bool foundTransitionVector = false;
    		if (available >= sizeof(PEF::TransitionVector)) {
    			const auto* transition =
    				globals->allocator.ToPointer<const PEF::TransitionVector>(procedureAddress);
    			const uint32_t candidateEntryPoint = transition->EntryPoint.Get();
    			const uint32_t candidateTableOfContents = transition->TableOfContents.Get();
    			const auto entryDetails = globals->allocator.GetDetails(candidateEntryPoint);
    			const auto tocDetails = globals->allocator.GetDetails(candidateTableOfContents);
    			if (candidateEntryPoint != procedureAddress &&
    					(candidateEntryPoint & 3) == 0 &&
    					(candidateTableOfContents & 3) == 0 &&
    					entryDetails && tocDetails) {
    				entryPoint = candidateEntryPoint;
    				tableOfContents = candidateTableOfContents;
    				foundTransitionVector = true;
    			}
    		}
    		if (!foundTransitionVector)
    			entryPoint = procedureAddress;
    	} else if (targetDetails->GetAllocationName().find("InterfaceLib Handle [") == 0) {
    		const uint32_t targetOffset = globals->allocator.GetAllocationOffset(procedureAddress);
    		if (targetDetails->Size() - targetOffset < sizeof(Common::UInt32))
    			throw std::runtime_error("CallUniversalProc received an empty routine resource");
    		const uint32_t target = globals->allocator.ToPointer<Common::UInt32>(procedureAddress)->Get();
    		const auto targetAllocation = globals->allocator.GetDetails(target);
    		if (!targetAllocation) {
    			entryPoint = procedureAddress;
    		} else if (targetAllocation->GetAllocationName().find("Transition Vector [") == 0) {
    			const uint32_t targetVectorOffset = globals->allocator.GetAllocationOffset(target);
    			if (targetAllocation->Size() - targetVectorOffset < sizeof(PEF::TransitionVector))
    				throw std::runtime_error("CallUniversalProc routine resource contains an incomplete transition vector");
    			const auto* transition =
    				globals->allocator.ToPointer<const PEF::TransitionVector>(target);
    			entryPoint = transition->EntryPoint.Get();
    			tableOfContents = transition->TableOfContents.Get();
    		} else if (targetAllocation->GetAllocationName().find("Instantiable section") == 0) {
    			entryPoint = target;
    		} else {
    			throw std::runtime_error("CallUniversalProc routine resource points to an unsupported allocation");
    		}
    	} else if (targetDetails->GetAllocationName().find("Instantiable section") != 0) {
    		std::ostringstream message;
    		message << "CallUniversalProc received routine target 0x" << std::hex
    				<< procedureAddress << " in " << targetDetails->GetAllocationName()
    				<< "+0x" << globals->allocator.GetAllocationOffset(procedureAddress);
    		throw std::runtime_error(message.str());
	}
    	if (!globals->allocator.GetDetails(entryPoint))
    		throw std::runtime_error("CallUniversalProc received an invalid entry point");

	if (routineProcInfo == 0x9802) {
		const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
		if (traceDrawing != nullptr && *traceDrawing != '\0') {
			static bool tracedCallbackCode = false;
			if (!tracedCallbackCode) {
				tracedCallbackCode = true;
				const auto entryDetails = globals->allocator.GetDetails(entryPoint);
				const uint32_t entryOffset =
					globals->allocator.GetAllocationOffset(entryPoint);
				if (entryDetails && entryOffset <= entryDetails->Size()) {
					const uint32_t availableWords = static_cast<uint32_t>(
						(entryDetails->Size() - entryOffset) / sizeof(Common::UInt32));
					const uint32_t wordCount = availableWords < 32 ? availableWords : 32;
					std::fprintf(stderr,
						"CLASSIX_PPC_CALLBACK_TARGET proc=0x%08x entry=0x%08x "
						"toc=0x%08x procInfo=0x%08x words=%u\n",
						static_cast<unsigned int>(state->r3),
						static_cast<unsigned int>(entryPoint),
						static_cast<unsigned int>(tableOfContents),
						static_cast<unsigned int>(routineProcInfo),
						static_cast<unsigned int>(wordCount));
					for (uint32_t index = 0; index < wordCount; ++index) {
						const uint32_t address = entryPoint +
							index * sizeof(Common::UInt32);
						const uint32_t instruction =
							globals->allocator.ToPointer<Common::UInt32>(address)->Get();
						std::fprintf(stderr,
							"CLASSIX_PPC_CALLBACK_CODE address=0x%08x word=0x%08x\n",
							static_cast<unsigned int>(address),
							static_cast<unsigned int>(instruction));
					}
				}
			}
		}
	}

	MachineState callbackState = *state;
	const uint32_t callerR1 = state->r1;
	const uint32_t callerR15 = state->r15;
	callbackState.r2 = tableOfContents;
	callbackState.r3 = state->r5;
	callbackState.r4 = state->r6;
	callbackState.r5 = state->r7;
	callbackState.r6 = state->r8;
	callbackState.r7 = state->r9;
	callbackState.r8 = state->r10;
	PPCVM::Execution::Interpreter interpreter(globals->allocator, callbackState);
	callbackState.lr = globals->allocator.ToIntPtr(interpreter.GetEndAddress());
	auto executionMarker = globals->managers.ThreadManager().CreateExecutionMarker();
	try {
		interpreter.Execute(globals->allocator.ToPointer<Common::UInt32>(entryPoint));
	} catch (const PPCVM::Execution::InterpreterException& exception) {
		std::ostringstream message;
		message << "CallUniversalProc callback fault at PPC guest PC 0x" << std::hex
				<< exception.GetPC() << " (" << exception.what() << ", entry 0x"
				<< entryPoint << ", end 0x"
				<< globals->allocator.ToIntPtr(interpreter.GetEndAddress()) << ", LR 0x"
				<< callbackState.lr << ", r1 0x" << callbackState.r1 << ", r2 0x"
				<< callbackState.r2 << ", r15 0x" << callbackState.r15
				<< ", caller r1 0x" << callerR1 << ", caller r15 0x" << callerR15;
		if (const auto faultDetails = globals->allocator.GetDetails(exception.GetPC()))
			message << ", fault allocation " << faultDetails->GetAllocationName() << "+0x"
					<< globals->allocator.GetAllocationOffset(exception.GetPC());
		else
			message << ", fault address unallocated";
		if (const auto entryDetails = globals->allocator.GetDetails(entryPoint)) {
			const uint32_t entryOffset = globals->allocator.GetAllocationOffset(entryPoint);
			const uint32_t available = entryDetails->Size() - entryOffset;
			message << ", entry allocation " << entryDetails->GetAllocationName()
					<< " size " << entryDetails->Size() << ", entry words";
			for (uint32_t offset = 0;
					offset + sizeof(Common::UInt32) <= available && offset < 32;
					offset += sizeof(Common::UInt32))
				message << " 0x" << globals->allocator.ToPointer<Common::UInt32>(
						entryPoint + offset)->Get();
			if (available >= 0x401c) {
				message << ", words+0x3ffc";
				for (uint32_t offset = 0x3ffc; offset < 0x401c; offset += sizeof(Common::UInt32))
					message << " 0x" << globals->allocator.ToPointer<Common::UInt32>(
							entryPoint + offset)->Get();
			}
		}
		message << ")";
		throw std::runtime_error(message.str());
	}
	state->r3 = callbackState.r3;
}]=]
    classix_unknown_text "${classix_unknown_text}")
  if(classix_unknown_text MATCHES "classix_mdrv_callback_(argument|result)")
    message(FATAL_ERROR "Could not remove Classix 68k callback substitutions")
  endif()
  classix_replace(
    "void InterfaceLib_PtInRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PtInRect(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t h = static_cast<int16_t>(state->r3 & 0xffff);
	const int16_t v = static_cast<int16_t>(state->r3 >> 16);
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r4);
	const bool hit = h >= rect.left && h < rect.right &&
		v >= rect.top && v < rect.bottom;
	state->r3 = hit;
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_MoveWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_MoveWindow(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t windowKey = state->r3;
	const int16_t h = static_cast<int16_t>(state->r4);
	const int16_t v = static_cast<int16_t>(state->r5);
	globals->ipc().PerformAction<void>(IPCMessage::MoveWindow, windowKey, h, v, state->r6 != 0);
	classix_recompute_window_visibility(globals, true);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "\tif (!state->r3 || !globals->allocator.IsGuestMemoryAccessible(state->r3,\n\t\t\tsizeof(InterfaceLib::UGrafPort) + sizeof(Common::SInt16) + sizeof(uint8_t)))\n\t\tthrow std::invalid_argument(\"ShowWindow received an invalid window\");\n"
    ""
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_ShowWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ShowWindow(InterfaceLib::Globals* globals, MachineState* state)
{
    	uint8_t* windowRecord =
    		globals->allocator.ToPointer<uint8_t>(state->r3);
    	const size_t visibleFlagOffset =
    		sizeof(InterfaceLib::UGrafPort) + sizeof(Common::SInt16);
	const bool wasVisible = windowRecord[visibleFlagOffset] != 0;
	if (wasVisible) return;
    	windowRecord[visibleFlagOffset] = 1;
	globals->ipc().PerformAction<void>(IPCMessage::SetWindowVisibility, state->r3, true, false);
    	classix_recompute_window_visibility(globals);
	classix_invalidate_window_content(globals, state->r3);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  if(NOT classix_unknown_text MATCHES "ShowWindow received an invalid window")
    classix_replace(
      "void InterfaceLib_ShowWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
      "void InterfaceLib_ShowWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tif (!state->r3 || !globals->allocator.IsGuestMemoryAccessible(state->r3,\n\t\t\tsizeof(InterfaceLib::UGrafPort) + sizeof(Common::SInt16) + sizeof(uint8_t)))\n\t\tthrow std::invalid_argument(\"ShowWindow received an invalid window\");\n"
      classix_unknown_text "${classix_unknown_text}")
  endif()
  classix_replace(
    "void InterfaceLib_SetPort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tUGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);\n\tglobals->grafPorts.SetCurrentPort(port);\n}"
    [=[void InterfaceLib_SetPort(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);
	if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			traceDrawing != nullptr && *traceDrawing != '\0') {
		const auto details = globals->allocator.GetDetails(state->r3);
		const std::string name = details ? details->GetAllocationName() : "";
		const InterfaceLib::Rect& bounds =
			port.IsColor() ? port.color.portRect : port.gray.portRect;
		if ((name.find("Window:") != std::string::npos ||
				name.find("GWorld") != std::string::npos) &&
				static_cast<int16_t>(bounds.right) -
						static_cast<int16_t>(bounds.left) >= 1000 &&
				static_cast<int16_t>(bounds.bottom) -
						static_cast<int16_t>(bounds.top) >= 700) {
			static uint32_t lastTracePort = 0;
			static uint32_t lastTraceCaller = 0;
			if (lastTracePort != state->r3 || lastTraceCaller != state->lr) {
				lastTracePort = state->r3;
				lastTraceCaller = state->lr;
				std::cerr << "SETPORT port=0x" << std::hex << state->r3
					<< " caller=0x" << state->lr << std::dec << " name="
					<< (name.empty() ? "<unknown>" : name) << std::endl;
			}
		}
	}
	if (globals->grafPorts.IsScreenGrayGrafPort(port) &&
			!globals->ipc().PerformAction<bool>(IPCMessage::PrepareScreenPort, state->r3))
		throw std::runtime_error("SetPort could not prepare the screen surface");
	globals->grafPorts.SetCurrentPort(port);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_CloseWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CloseWindow(InterfaceLib::Globals* globals, MachineState* state)
{
	uint8_t* windowRecord = globals->allocator.ToPointer<uint8_t>(state->r3);
	windowRecord[sizeof(InterfaceLib::UGrafPort) + sizeof(Common::SInt16)] = 0;
	globals->ipc().PerformAction<void>(
		IPCMessage::SetWindowVisibility, state->r3, false, false);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_CloseWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tglobals->ipc().PerformAction<void>("
    "void InterfaceLib_CloseWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tuint8_t* windowRecord = globals->allocator.ToPointer<uint8_t>(state->r3);\n\twindowRecord[sizeof(InterfaceLib::UGrafPort) + sizeof(Common::SInt16)] = 0;\n\tglobals->ipc().PerformAction<void>("
    classix_unknown_text "${classix_unknown_text}")
  if(NOT classix_unknown_text MATCHES "classix_dispose_aux_window\\(globals, state->r3\\)")
    classix_replace(
      "void InterfaceLib_CloseWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
      "void InterfaceLib_CloseWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_dispose_aux_window(globals, state->r3);\n"
      classix_unknown_text "${classix_unknown_text}")
  endif()
  classix_replace(
    "IPCMessage::SetWindowVisibility, state->r3, false, false);"
    "IPCMessage::SetWindowVisibility, state->r3, false, false);\n\tclassix_recompute_window_visibility(globals);"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "IPCMessage::SetWindowVisibility, state->r3, false, false);\n\tclassix_recompute_window_visibility(globals);"
    "IPCMessage::SetWindowVisibility, state->r3, false, false);\n\tclassix_recompute_window_visibility(globals, true);"
    classix_unknown_text "${classix_unknown_text}")
  if(NOT classix_unknown_text MATCHES "windowRecord\\[sizeof\\(InterfaceLib::UGrafPort\\) \\+ sizeof\\(Common::SInt16\\)\\] = 0;")
    message(FATAL_ERROR "Could not synchronize Classix CloseWindow visibility")
  endif()
  classix_replace(
    "void InterfaceLib_OffsetRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_OffsetRect(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib::Rect& rect = *globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const int16_t dh = static_cast<int16_t>(state->r4);
	const int16_t dv = static_cast<int16_t>(state->r5);
	rect.left = static_cast<int16_t>(rect.left + dh);
	rect.right = static_cast<int16_t>(rect.right + dh);
	rect.top = static_cast<int16_t>(rect.top + dv);
	rect.bottom = static_cast<int16_t>(rect.bottom + dv);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_FillRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FillRect(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const InterfaceLib::Pattern& source =
		*globals->allocator.ToPointer<InterfaceLib::Pattern>(state->r4);

	CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
	CGContextRef tileContext = CGBitmapContextCreate(nullptr, 8, 8, 8, 0, colorSpace,
		kCGImageAlphaNoneSkipLast);
	if (tileContext == nullptr)
	{
		CGColorSpaceRelease(colorSpace);
		throw std::runtime_error("Could not create QuickDraw fill pattern image");
	}

	CGFloat colors[2][3];
	if (port.IsColor())
	{
		const InterfaceLib::RGBColor& foreground = port.color.rgbFgColor;
		const InterfaceLib::RGBColor& background = port.color.rgbBgColor;
		colors[0][0] = foreground.red / 65535.0;
		colors[0][1] = foreground.green / 65535.0;
		colors[0][2] = foreground.blue / 65535.0;
		colors[1][0] = background.red / 65535.0;
		colors[1][1] = background.green / 65535.0;
		colors[1][2] = background.blue / 65535.0;
	}
	else
	{
		const uint32_t foreground = static_cast<uint32_t>(port.gray.fgColor);
		const uint32_t background = static_cast<uint32_t>(port.gray.bkColor);
		for (int channel = 0; channel < 3; channel++)
		{
			colors[0][channel] = ((foreground >> (16 - channel * 8)) & 0xff) / 255.0;
			colors[1][channel] = ((background >> (16 - channel * 8)) & 0xff) / 255.0;
		}
	}

	for (int y = 0; y < 8; y++)
	{
		for (int x = 0; x < 8; x++)
		{
			const int color = (source.pat[y] & (0x80 >> x)) ? 0 : 1;
			CGContextSetRGBFillColor(tileContext, colors[color][0], colors[color][1],
				colors[color][2], 1);
			CGContextFillRect(tileContext, CGRectMake(x, 7 - y, 1, 1));
		}
	}

	CGImageRef tile = CGBitmapContextCreateImage(tileContext);
	CGContextRelease(tileContext);
	CGColorSpaceRelease(colorSpace);
	if (tile == nullptr)
		throw std::runtime_error("Could not create QuickDraw fill pattern image");

	CGPatternCallbacks callbacks = {0, DrawClassicPatternTile, ReleaseClassicPatternTile};
	CGAffineTransform transform = CGAffineTransformMake(1, 0, 0, -1, 0, 8);
	CGPatternRef pattern = CGPatternCreate(tile, CGRectMake(0, 0, 8, 8), transform,
		8, 8, kCGPatternTilingNoDistortion, true, &callbacks);
	if (pattern == nullptr)
	{
		CGImageRelease(tile);
		throw std::runtime_error("Could not create QuickDraw fill pattern");
	}

	CGColorSpaceRef patternSpace = CGColorSpaceCreatePattern(nullptr);
	if (patternSpace == nullptr)
	{
		CGPatternRelease(pattern);
		throw std::runtime_error("Could not create QuickDraw pattern color space");
	}

	const CGFloat left = static_cast<CGFloat>(rect.left);
	const CGFloat top = static_cast<CGFloat>(rect.top);
	const CGFloat right = static_cast<CGFloat>(rect.right);
	const CGFloat bottom = static_cast<CGFloat>(rect.bottom);
	const CGFloat contextHeight = static_cast<CGFloat>(CGBitmapContextGetHeight(context));
	CGRect destination = CGRectMake(left, contextHeight - bottom,
		right - left, bottom - top);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			traceDrawing != nullptr && *traceDrawing != '\0') {
		const InterfaceLib::Rect& bounds =
			port.IsColor() ? port.color.portRect : port.gray.portRect;
		if (rect.left == bounds.left && rect.top == bounds.top &&
				rect.right == bounds.right && rect.bottom == bounds.bottom) {
			const auto portDetails = globals->allocator.GetDetails(key);
			std::cerr << "FILLRECT_FULL port=0x" << std::hex << key
				<< " caller=0x" << state->lr << std::dec << " name=";
			if (portDetails)
				std::cerr << portDetails->GetAllocationName();
			else
				std::cerr << "<unknown>";
			if (const auto callerDetails = globals->allocator.GetDetails(state->lr))
				std::cerr << " callerCode=" << callerDetails->GetAllocationName()
					<< "+0x" << std::hex
					<< globals->allocator.GetAllocationOffset(state->lr) << std::dec;
			std::cerr << " bounds=(" << bounds.left << "," << bounds.top << ","
				<< bounds.right << "," << bounds.bottom << ") pattern=";
			for (size_t i = 0; i < sizeof(source.pat); ++i)
				std::cerr << std::hex << std::setw(2) << std::setfill('0')
					<< static_cast<unsigned>(source.pat[i]);
			std::cerr << std::setfill(' ') << std::dec << std::endl;
		}
	}
	CGFloat alpha = 1;
	CGContextSaveGState(context);
	CGContextSetFillColorSpace(context, patternSpace);
	CGContextSetFillPattern(context, pattern, &alpha);
	CGContextFillRect(context, destination);
	CGContextRestoreGState(context);
	CGColorSpaceRelease(patternSpace);
	CGPatternRelease(pattern);

	const bool updateBatched = globals->grafPorts.UpdateRegion(port, destination);
	if (const char* tracePath = std::getenv("COCAINE_CLASSIX_TRACE_CALLS");
			tracePath != nullptr && *tracePath != '\0') {
		static std::ofstream trace(tracePath, std::ios::app);
		if (!trace) {
			static bool reported = false;
			if (!reported) {
				std::cerr << "Cannot open Classix call trace: " << tracePath << std::endl;
				reported = true;
			}
		} else {
			const auto portDetails = globals->allocator.GetDetails(key);
			const InterfaceLib::Rect& bounds =
				port.IsColor() ? port.color.portRect : port.gray.portRect;
			trace << "GRAFPORT FillRect port=0x" << std::hex << key << std::dec
				<< " name=";
			if (portDetails)
				trace << portDetails->GetAllocationName();
			else
				trace << "<unknown>";
			trace << " bounds=(" << static_cast<int16_t>(bounds.left) << ","
				<< static_cast<int16_t>(bounds.top) << ","
				<< static_cast<int16_t>(bounds.right) << ","
				<< static_cast<int16_t>(bounds.bottom) << ")"
				<< " rect=(" << static_cast<int16_t>(rect.left) << ","
				<< static_cast<int16_t>(rect.top) << ","
				<< static_cast<int16_t>(rect.right) << ","
				<< static_cast<int16_t>(rect.bottom) << ")"
				<< " pattern=0x" << std::hex << state->r4 << " bytes=";
			for (size_t i = 0; i < sizeof(source.pat); ++i)
				trace << std::setw(2) << std::setfill('0')
					<< static_cast<unsigned>(source.pat[i]);
			trace << std::setfill(' ') << std::dec;
			if (port.IsColor()) {
				const InterfaceLib::RGBColor& foreground = port.color.rgbFgColor;
				const InterfaceLib::RGBColor& background = port.color.rgbBgColor;
				trace << " fg=(" << static_cast<uint16_t>(foreground.red) << ","
					<< static_cast<uint16_t>(foreground.green) << ","
					<< static_cast<uint16_t>(foreground.blue) << ")"
					<< " bg=(" << static_cast<uint16_t>(background.red) << ","
					<< static_cast<uint16_t>(background.green) << ","
					<< static_cast<uint16_t>(background.blue) << ")";
			} else {
				trace << " monochrome";
			}
			trace << " pixels=" << CGBitmapContextGetWidth(context) << "x"
				<< CGBitmapContextGetHeight(context)
				<< " destination=(" << destination.origin.x << ","
				<< destination.origin.y << "," << destination.size.width << ","
				<< destination.size.height << ") surface="
				<< globals->grafPorts.SurfaceOfGrafPort(port)
				<< " dirty=" << (updateBatched ? "batched" : "immediate")
				<< std::endl;
		}
	}
	if (!updateBatched)
		globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, destination);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_FrameRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FrameRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("FrameRect requires a rectangle");
	const InterfaceLib::Rect source =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const int32_t left = static_cast<int16_t>(source.left);
	const int32_t top = static_cast<int16_t>(source.top);
	const int32_t right = static_cast<int16_t>(source.right);
	const int32_t bottom = static_cast<int16_t>(source.bottom);
	const int32_t width = right - left;
	const int32_t height = bottom - top;
	if (width <= 0 || height <= 0)
		return;

	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0') {
		struct FrameRectTraceEntry {
			uint32_t caller;
			int32_t left;
			int32_t top;
			int32_t right;
			int32_t bottom;
		};
		static FrameRectTraceEntry entries[128]{};
		static unsigned int entryCount = 0;
		bool seen = false;
		for (unsigned int i = 0; i < entryCount; ++i) {
			const FrameRectTraceEntry& entry = entries[i];
			if (entry.caller == state->lr && entry.left == left &&
					entry.top == top && entry.right == right &&
					entry.bottom == bottom) {
				seen = true;
				break;
			}
		}
		if (!seen && entryCount < 128) {
			entries[entryCount++] = {state->lr, left, top, right, bottom};
			std::fprintf(stderr,
				"CLASSIX_FRAMERECT_TRACE caller=0x%08x "
				"rect=(%d,%d,%d,%d)\n",
				state->lr, left, top, right, bottom);
		}
	}

	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const int32_t penWidth = std::max(1,
		std::abs(static_cast<int16_t>(port.color.pnSize.h)));
	const int32_t penHeight = std::max(1,
		std::abs(static_cast<int16_t>(port.color.pnSize.v)));
	auto* storage = globals->allocator.Allocate("FrameRect scratch",
		sizeof(InterfaceLib::Rect) + sizeof(InterfaceLib::Pattern));
	auto* strip = reinterpret_cast<InterfaceLib::Rect*>(storage);
	auto* pattern = reinterpret_cast<InterfaceLib::Pattern*>(
		storage + sizeof(InterfaceLib::Rect));
	const uint32_t portKey = globals->allocator.ToIntPtr(&port);
	auto penPattern = globals->penPatterns.find(portKey);
	if (penPattern == globals->penPatterns.end())
		std::fill(pattern->pat, pattern->pat + 8, 0xff);
	else
		*pattern = penPattern->second;
	struct ScratchGuard {
		InterfaceLib::Globals* globals;
		uint8_t* storage;
		~ScratchGuard() { globals->allocator.Deallocate(storage); }
	} scratchGuard{globals, storage};
	const uint32_t stripAddress = globals->allocator.ToIntPtr(strip);
	const uint32_t patternAddress =
		globals->allocator.ToIntPtr(pattern);
	auto fillStrip = [&](int32_t stripLeft, int32_t stripTop,
			int32_t stripRight, int32_t stripBottom) {
		if (stripRight <= stripLeft || stripBottom <= stripTop)
			return;
		strip->left = static_cast<int16_t>(stripLeft);
		strip->top = static_cast<int16_t>(stripTop);
		strip->right = static_cast<int16_t>(stripRight);
		strip->bottom = static_cast<int16_t>(stripBottom);
		MachineState fillState{};
		fillState.r3 = stripAddress;
		fillState.r4 = patternAddress;
		InterfaceLib_FillRect(globals, &fillState);
	};

	const int32_t topHeight = std::min(penHeight, height);
	const int32_t bottomHeight = std::min(penHeight, height - topHeight);
	fillStrip(left, top, right, top + topHeight);
	if (bottomHeight > 0)
		fillStrip(left, bottom - bottomHeight, right, bottom);

	const int32_t middleTop = top + topHeight;
	const int32_t middleBottom = bottom - bottomHeight;
	if (middleBottom > middleTop) {
		const int32_t leftWidth = std::min(penWidth, width);
		fillStrip(left, middleTop, left + leftWidth, middleBottom);
		const int32_t rightWidth = std::min(penWidth, width - leftWidth);
		if (rightWidth > 0)
			fillStrip(right - rightWidth, middleTop, right, middleBottom);
	}
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
"void InterfaceLib_InvertRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
[=[void InterfaceLib_InvertRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("InvertRect requires a rectangle");
	const InterfaceLib::Rect& source =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const int32_t left = static_cast<int16_t>(source.left);
	const int32_t top = static_cast<int16_t>(source.top);
	const int32_t right = static_cast<int16_t>(source.right);
	const int32_t bottom = static_cast<int16_t>(source.bottom);
	if (right <= left || bottom <= top)
		return;

	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	const CGFloat contextHeight = CGBitmapContextGetHeight(context);
	const CGRect destination = CGRectMake(left, contextHeight - bottom,
		right - left, bottom - top);
	CGContextSaveGState(context);
	CGContextSetBlendMode(context, kCGBlendModeDifference);
	CGContextSetRGBFillColor(context, 1, 1, 1, 1);
	CGContextFillRect(context, destination);
	CGContextRestoreGState(context);

	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (!globals->grafPorts.UpdateRegion(port, destination))
		globals->ipc().PerformAction<void>(
			IPCMessage::SetDirtyRect, key, destination);
}]=]
classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "void InterfaceLib_LineTo(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[bool ClassixAppendOpenPolygonPoint(InterfaceLib::Globals* globals,
    		InterfaceLib::UGrafPort& port, int16_t h, int16_t v, uint32_t caller);

void InterfaceLib_LineTo(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	const int16_t h = static_cast<int16_t>(state->r3);
	const int16_t v = static_cast<int16_t>(state->r4);
	if (ClassixAppendOpenPolygonPoint(globals, port, h, v, state->lr)) {
		port.color.pnLoc.h = h;
		port.color.pnLoc.v = v;
		return;
	}
	const CGFloat height = CGBitmapContextGetHeight(context);
	const CGPoint from = CGPointMake(port.color.pnLoc.h, height - port.color.pnLoc.v);
	const CGPoint to = CGPointMake(h, height - v);
	CGContextBeginPath(context);
	CGContextMoveToPoint(context, from.x, from.y);
	CGContextAddLineToPoint(context, to.x, to.y);
	CGContextStrokePath(context);
	port.color.pnLoc.h = h;
	port.color.pnLoc.v = v;

	const CGFloat margin = std::max<int16_t>(1, port.color.pnSize.h) / 2.0;
	const CGRect dirty = CGRectMake(std::min(from.x, to.x) - margin,
			std::min(from.y, to.y) - margin,
			std::abs(to.x - from.x) + 2 * margin,
			std::abs(to.y - from.y) + 2 * margin);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (globals->grafPorts.UpdateRegion(port, dirty) == false)
		globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, dirty);
}]=]
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "const bool traceCallback = !traceSound || std::strcmp(traceSound, \"0\") != 0;"
    "static unsigned int callbackTraceCount = 0;\n\t\tconst bool traceCallback = (!traceSound || std::strcmp(traceSound, \"0\") != 0) &&\n\t\t\tcallbackTraceCount++ < 128;"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "if (traceCallback)\n\t\t\t\tstd::fprintf(stderr, \"Classix Sound: MixedMode 68k callback failed: %s\\n\",\n\t\t\t\t\t\tcallbackError.c_str());"
    "std::fprintf(stderr, \"Classix Sound: MixedMode 68k callback failed: %s\\n\",\n\t\t\t\t\tcallbackError.c_str());"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "std::tie(windowPart, *windowPointer) =\n\t\tglobals->ipc().PerformComplexAction<FindWindowType>(IPCMessage::FindWindowByCoordinates, point);"
    "auto [hostPart, window] = globals->ipc().PerformComplexAction<FindWindowType>(IPCMessage::FindWindowByCoordinates, point);\n\twindowPart = classix_hit_window_def(globals, window, point, hostPart);\n\t*windowPointer = window;"
    classix_unknown_text "${classix_unknown_text}")
  file(READ "${classix_interface_header}" classix_globals_text)
  if(NOT classix_globals_text MATCHES "windowDefinitions;")
    classix_replace( "std::unordered_map<uint32_t, uint32_t> windowRefCons;"
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;\n\t\tstruct WindowDefinition {\n\t\t\tuint32_t resource;\n\t\t\tuint16_t procID;\n\t\t\tbool goAway;\n\t\t};\n\t\tstd::unordered_map<uint32_t, WindowDefinition> windowDefinitions;"
      classix_globals_text "${classix_globals_text}")
    file(WRITE "${classix_interface_header}" "${classix_globals_text}")
  endif()
  classix_replace( "bool goAway;\n\t\t};\n\t\tstd::unordered_map<uint32_t, WindowDefinition>"
    "bool goAway;\n\t\t\tbool hilited = false;\n\t\t\tbool drawingFailed = false;\n\t\t\tbool hitFailed = false;\n\t\t};\n\t\tstd::unordered_map<uint32_t, WindowDefinition>"
    classix_globals_text "${classix_globals_text}")
  if(NOT classix_globals_text MATCHES "windowProcIDs;")
    classix_replace(
      "std::unordered_map<uint32_t, WindowDefinition> windowDefinitions;"
      "std::unordered_map<uint32_t, WindowDefinition> windowDefinitions;\n\t\tstd::unordered_map<uint32_t, uint16_t> windowProcIDs;"
      classix_globals_text "${classix_globals_text}")
  endif()
  if(NOT classix_globals_text MATCHES "auxWindowDefault;")
    classix_replace(
      "std::unordered_map<uint32_t, uint16_t> windowProcIDs;"
      "std::unordered_map<uint32_t, uint16_t> windowProcIDs;\n\t\tuint32_t auxWindowDefault = 0;\n\t\tuint32_t auxWindowDefaultTable = 0;\n\t\tstd::unordered_map<uint32_t, uint32_t> auxWindows;"
      classix_globals_text "${classix_globals_text}")
  endif()
  if(NOT classix_globals_text MATCHES "windowTitleHandles;")
    classix_replace(
      "std::unordered_map<uint32_t, uint32_t> auxWindows;"
      "std::unordered_map<uint32_t, uint32_t> auxWindows;\n\t\tstd::unordered_map<uint32_t, uint32_t> windowTitleHandles;"
      classix_globals_text "${classix_globals_text}")
  endif()
  file(WRITE "${classix_interface_header}" "${classix_globals_text}")
  classix_prepend_once(classix_unknown_text "${classix_unknown_text}" "#include \"kernel/classix_window_def.h\"\n")
  if(NOT classix_unknown_text MATCHES "kernel/classix_region.h")
    classix_prepend_once(classix_unknown_text "${classix_unknown_text}" "#include \"kernel/classix_region.h\"\n")
  endif()
  foreach(classix_region_op CopyRgn EqualRgn OffsetRgn SetRectRgn UnionRgn XorRgn)
    classix_replace(
      "void InterfaceLib_${classix_region_op}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_region_op}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_region_call(globals, state, \"${classix_region_op}\");\n}"
      classix_unknown_text "${classix_unknown_text}")
    string(FIND "${classix_unknown_text}" "classix_region_call(globals, state, \"${classix_region_op}\")" classix_region_patch_position)
    if(classix_region_patch_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_region_op}")
    endif()
  endforeach()
  if(NOT classix_unknown_text MATCHES "classix_region_record_rect")
    classix_replace(
      "\tUGrafPort& port = globals->grafPorts.GetCurrentPort();\n\tconst int32_t penWidth = std::max(1,"
      "\tUGrafPort& port = globals->grafPorts.GetCurrentPort();\n\tclassix_region_record_rect(globals, port, source);\n\tif (!classix_region_pen_visible(port)) return;\n\tconst int32_t penWidth = std::max(1,"
      classix_unknown_text "${classix_unknown_text}")
  endif()
  if(NOT classix_unknown_text MATCHES "classix_region_record_line")
    classix_replace(
      "\tif (ClassixAppendOpenPolygonPoint(globals, port, h, v, state->lr)) {"
      [=[	const int16_t fromH = port.IsColor() ? port.color.pnLoc.h.Get() : port.gray.pnLoc.h.Get();
	const int16_t fromV = port.IsColor() ? port.color.pnLoc.v.Get() : port.gray.pnLoc.v.Get();
	classix_region_record_line(globals, port, fromH, fromV, h, v);
	if (ClassixAppendOpenPolygonPoint(globals, port, h, v, state->lr)) {
		port.color.pnLoc.h = h;
		port.color.pnLoc.v = v;
		return;
	}
	if (!classix_region_pen_visible(port)) {]=]
      classix_unknown_text "${classix_unknown_text}")
  endif()
  classix_replace(
    [=[	classix_region_record_line(globals, port, fromH, fromV, h, v);
	if (!classix_region_pen_visible(port)) {
		port.color.pnLoc.h = h;
		port.color.pnLoc.v = v;
		return;
	}
	if (ClassixAppendOpenPolygonPoint(globals, port, h, v, state->lr)) {]=]
    [=[	classix_region_record_line(globals, port, fromH, fromV, h, v);
	if (ClassixAppendOpenPolygonPoint(globals, port, h, v, state->lr)) {
		port.color.pnLoc.h = h;
		port.color.pnLoc.v = v;
		return;
	}
	if (!classix_region_pen_visible(port)) {]=]
    classix_unknown_text "${classix_unknown_text}")
  if(NOT classix_unknown_text MATCHES "classix_region_record_rect" OR
     NOT classix_unknown_text MATCHES "classix_region_record_line")
    message(FATAL_ERROR "Could not connect Classix region recording")
  endif()
  if(NOT classix_unknown_text MATCHES "windowPart = classix_hit_window_def" OR
     NOT classix_globals_text MATCHES "windowDefinitions;")
    message(FATAL_ERROR "Could not connect Classix WDEF hit testing")
  endif()
  foreach(classix_pixpat_shape IN ITEMS FrameRect LineTo)
    classix_replace(
      "void InterfaceLib_${classix_pixpat_shape}(InterfaceLib::Globals* globals, MachineState* state)\n{"
      "void InterfaceLib_${classix_pixpat_shape}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_require_pixpat_shape_support(globals, true);"
      classix_unknown_text "${classix_unknown_text}")
  endforeach()
  classix_replace( "IPCMessage::SetWindowVisibility, state->r3, true);"
    "IPCMessage::SetWindowVisibility, state->r3, true, false);"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace( "IPCMessage::SetWindowVisibility, state->r3, false);"
    "IPCMessage::SetWindowVisibility, state->r3, false, false);"
    classix_unknown_text "${classix_unknown_text}")
  classix_replace(
    "const bool wasVisible = windowRecord[visibleFlagOffset] != 0;\n    \twindowRecord[visibleFlagOffset] = 1;"
    "const bool wasVisible = windowRecord[visibleFlagOffset] != 0;\n\tif (wasVisible) return;\n    \twindowRecord[visibleFlagOffset] = 1;"
    classix_unknown_text "${classix_unknown_text}")
  file(WRITE ${classix_unknown_cpp} "${classix_unknown_text}")
