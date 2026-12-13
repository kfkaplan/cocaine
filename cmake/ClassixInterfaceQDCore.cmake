# Classix QuickDraw core patches; included in Classix execution order.
# ClassixInterfaceQuickDraw patches; included in Classix execution order.
  set(classix_quickdraw_cpp "${classix_compat_dir}/InterfaceLib/Quickdraw.cpp")
  file(READ ${classix_quickdraw_cpp} classix_quickdraw_text)
  if(NOT classix_quickdraw_text MATCHES "kernel/classix_pixpat.h")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_pixpat.h\""
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  foreach(classix_pixpat_function IN ITEMS GetPixPat DisposePixPat PenPixPat BackPixPat FillCRect)
    if(classix_pixpat_function STREQUAL "GetPixPat")
      set(classix_pixpat_helper classix_get_pixpat)
    elseif(classix_pixpat_function STREQUAL "DisposePixPat")
      set(classix_pixpat_helper classix_dispose_pixpat)
    elseif(classix_pixpat_function STREQUAL "PenPixPat")
      set(classix_pixpat_helper classix_pen_pixpat)
    elseif(classix_pixpat_function STREQUAL "BackPixPat")
      set(classix_pixpat_helper classix_back_pixpat)
    else()
      set(classix_pixpat_helper classix_fill_c_rect)
    endif()
    classix_replace(
      "void InterfaceLib_${classix_pixpat_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_pixpat_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_pixpat_helper}(globals, state);\n}"
      classix_quickdraw_text "${classix_quickdraw_text}")
    if(NOT classix_quickdraw_text MATCHES "${classix_pixpat_helper}\\(globals, state\\)")
      message(FATAL_ERROR "Could not connect Classix ${classix_pixpat_function}")
    endif()
  endforeach()
  if(NOT classix_quickdraw_text MATCHES "kernel/classix_region.h")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_region.h\""
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  classix_replace( "#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"ClassixDesktop.h\""
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace( "#include <iostream>\n#include <limits>"
    [=[#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include "kernel/classix_pict.h"
]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "ClassixPolygonRecord")
    classix_replace(
      "#include \"InterfaceLib.h\""
      [=[#include "InterfaceLib.h"
namespace
{
	struct __attribute__((packed)) ClassixPolygonRecord
	{
		Common::SInt16 size;
		InterfaceLib::Rect bounds;
	};
	static_assert(sizeof(ClassixPolygonRecord) == 10);

	uint32_t ClassixPolySave(InterfaceLib::UGrafPort& port)
	{
		return port.IsColor()
			? port.color.polySave.Get() : port.gray.polySave.Get();
	}

	void ClassixSetPolySave(InterfaceLib::UGrafPort& port, uint32_t handle)
	{
		if (port.IsColor())
			port.color.polySave.Set(handle);
		else
			port.gray.polySave.Set(handle);
	}

	ClassixPolygonRecord* ClassixGetPolygonRecord(
			InterfaceLib::Globals* globals, uint32_t handleAddress,
			uint32_t caller)
	{
		const auto handleDetails = globals->allocator.GetDetails(handleAddress);
		if (handleAddress == 0 || !handleDetails ||
				globals->allocator.GetAllocationOffset(handleAddress) >
					handleDetails->Size() ||
				handleDetails->Size() -
					globals->allocator.GetAllocationOffset(handleAddress) <
					sizeof(Common::UInt32)) {
			std::fprintf(stderr,
				"CLASSIX_POLYGON_INVALID handle=0x%08x caller=0x%08x allocated=%d\n",
				handleAddress, caller, handleDetails != nullptr);
			throw std::invalid_argument("QuickDraw received an invalid polygon handle");
		}
		const uint32_t recordAddress =
			globals->allocator.ToPointer<Common::UInt32>(handleAddress)->Get();
		const auto recordDetails = globals->allocator.GetDetails(recordAddress);
		if (recordAddress == 0 || !recordDetails)
			throw std::invalid_argument("QuickDraw polygon handle has no record");
		const size_t recordOffset =
			globals->allocator.GetAllocationOffset(recordAddress);
		if (recordOffset > recordDetails->Size() ||
				recordDetails->Size() - recordOffset <
					sizeof(ClassixPolygonRecord))
			throw std::invalid_argument("QuickDraw polygon record is truncated");
		auto* polygon =
			globals->allocator.ToPointer<ClassixPolygonRecord>(recordAddress);
		const int32_t size = polygon->size.Get();
		if (size < static_cast<int32_t>(sizeof(ClassixPolygonRecord)) ||
				static_cast<size_t>(size) > recordDetails->Size() - recordOffset ||
				(size - static_cast<int32_t>(sizeof(ClassixPolygonRecord))) %
					static_cast<int32_t>(sizeof(InterfaceLib::Point)) != 0)
			throw std::invalid_argument("QuickDraw polygon has an invalid size");
		return polygon;
	}

	void ClassixAppendPolygonPoint(InterfaceLib::Globals* globals,
			uint32_t handleAddress, int16_t h, int16_t v, uint32_t caller)
	{
		auto* handle =
			globals->allocator.ToPointer<Common::UInt32>(handleAddress);
		auto* polygon = ClassixGetPolygonRecord(globals, handleAddress, caller);
		const int32_t oldSize = polygon->size.Get();
		const size_t newSize = static_cast<size_t>(oldSize) +
			sizeof(InterfaceLib::Point);
		if (newSize > 32767)
			throw std::runtime_error("QuickDraw polygon exceeds its size limit");

		auto* replacement = globals->allocator.Allocate(
			"QuickDraw polygon", newSize);
		std::memcpy(replacement, polygon, static_cast<size_t>(oldSize));
		auto* updated = reinterpret_cast<ClassixPolygonRecord*>(replacement);
		auto* point = reinterpret_cast<InterfaceLib::Point*>(
			replacement + oldSize);
		point->h = h;
		point->v = v;
		updated->size.Set(static_cast<int16_t>(newSize));
		if (oldSize == static_cast<int32_t>(sizeof(ClassixPolygonRecord))) {
			updated->bounds.top = v;
			updated->bounds.bottom = v;
			updated->bounds.left = h;
			updated->bounds.right = h;
		} else {
			updated->bounds.top = std::min(
				static_cast<int16_t>(updated->bounds.top), v);
			updated->bounds.bottom = std::max(
				static_cast<int16_t>(updated->bounds.bottom), v);
			updated->bounds.left = std::min(
				static_cast<int16_t>(updated->bounds.left), h);
			updated->bounds.right = std::max(
				static_cast<int16_t>(updated->bounds.right), h);
		}

		const uint32_t oldAddress = handle->Get();
		handle->Set(globals->allocator.ToIntPtr(replacement));
		globals->allocator.Deallocate(
			globals->allocator.ToPointer<uint8_t>(oldAddress));
	}

	void ClassixDrawPolygon(InterfaceLib::Globals* globals,
			uint32_t handleAddress, bool fill, uint32_t caller)
	{
		auto* polygon = ClassixGetPolygonRecord(globals, handleAddress, caller);
		const int32_t pointCount =
			(polygon->size.Get() - sizeof(ClassixPolygonRecord)) /
			sizeof(InterfaceLib::Point);
		if (pointCount < (fill ? 3 : 2))
			return;

		InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
		CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
		const CGFloat contextHeight = CGBitmapContextGetHeight(context);
		const auto* points = reinterpret_cast<const InterfaceLib::Point*>(
			reinterpret_cast<const uint8_t*>(polygon) +
			sizeof(ClassixPolygonRecord));
		CGContextBeginPath(context);
		for (int32_t index = 0; index < pointCount; ++index) {
			const CGPoint point = CGPointMake(
				points[index].h, contextHeight - points[index].v);
			if (index == 0)
				CGContextMoveToPoint(context, point.x, point.y);
			else
				CGContextAddLineToPoint(context, point.x, point.y);
		}
		CGContextClosePath(context);
		if (fill)
			CGContextFillPath(context);
		else
			CGContextStrokePath(context);
		CGContextFlush(context);

		const CGFloat margin =
			std::max<int16_t>(1, port.color.pnSize.h) / 2.0;
		const CGFloat left = polygon->bounds.left;
		const CGFloat top = polygon->bounds.top;
		const CGFloat right = polygon->bounds.right;
		const CGFloat bottom = polygon->bounds.bottom;
		const CGRect dirty = CGRectMake(left - margin,
			contextHeight - bottom - margin,
			std::max<CGFloat>(1, right - left) + margin * 2,
			std::max<CGFloat>(1, bottom - top) + margin * 2);
		const uint32_t key = globals->allocator.ToIntPtr(&port);
		if (!globals->grafPorts.UpdateRegion(port, dirty))
			globals->ipc().PerformAction<void>(
				InterfaceLib::IPCMessage::SetDirtyRect, key, dirty);
	}

	void ClassixSetBackgroundFillColor(
			InterfaceLib::UGrafPort& port, CGContextRef context)
	{
		CGFloat red;
		CGFloat green;
		CGFloat blue;
		if (port.IsColor()) {
			const InterfaceLib::RGBColor& background = port.color.rgbBgColor;
			red = background.red / 65535.0;
			green = background.green / 65535.0;
			blue = background.blue / 65535.0;
		} else {
			const uint32_t background =
				static_cast<uint32_t>(port.gray.bkColor);
			red = ((background >> 16) & 0xff) / 255.0;
			green = ((background >> 8) & 0xff) / 255.0;
			blue = (background & 0xff) / 255.0;
		}
		CGContextSetRGBFillColor(context, red, green, blue, 1);
	}
}

bool ClassixAppendOpenPolygonPoint(InterfaceLib::Globals* globals,
		InterfaceLib::UGrafPort& port, int16_t h, int16_t v, uint32_t caller)
{
	const uint32_t handleAddress = ClassixPolySave(port);
	if (handleAddress == 0)
		return false;
	auto* polygon = ClassixGetPolygonRecord(globals, handleAddress, caller);
	if (polygon->size.Get() ==
			static_cast<int32_t>(sizeof(ClassixPolygonRecord))) {
		const int16_t currentH = port.IsColor()
			? static_cast<int16_t>(port.color.pnLoc.h)
			: static_cast<int16_t>(port.gray.pnLoc.h);
		const int16_t currentV = port.IsColor()
			? static_cast<int16_t>(port.color.pnLoc.v)
			: static_cast<int16_t>(port.gray.pnLoc.v);
		ClassixAppendPolygonPoint(globals, handleAddress,
			currentH, currentV, caller);
	}
	ClassixAppendPolygonPoint(globals, handleAddress, h, v, caller);
	return true;
}]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
    if(NOT classix_quickdraw_text MATCHES "ClassixAppendOpenPolygonPoint")
      message(FATAL_ERROR "Could not add Classix polygon support")
    endif()
  endif()
    if(NOT classix_quickdraw_text MATCHES "CLASSIX_POLYGON_TRUNCATED_TRACE")
      classix_replace(
        [=[		if (recordOffset > recordDetails->Size() ||
				recordDetails->Size() - recordOffset <
					sizeof(ClassixPolygonRecord))
			throw std::invalid_argument("QuickDraw polygon record is truncated");]=]
        [=[		if (recordOffset > recordDetails->Size() ||
				recordDetails->Size() - recordOffset <
					sizeof(ClassixPolygonRecord)) {
			std::fprintf(stderr,
				"CLASSIX_POLYGON_TRUNCATED_TRACE handle=0x%08x "
				"record=0x%08x caller=0x%08x offset=%zu allocation=%zu\n",
				handleAddress, recordAddress, caller, recordOffset,
				recordDetails->Size());
			throw std::invalid_argument("QuickDraw polygon record is truncated");
		}]=]
        classix_quickdraw_text "${classix_quickdraw_text}")
      if(NOT classix_quickdraw_text MATCHES "CLASSIX_POLYGON_TRUNCATED_TRACE")
        message(FATAL_ERROR "Could not add QuickDraw polygon diagnostics")
      endif()
    endif()
  classix_replace(
    "CGFloat height = rect.bottom - rect.top;\n\t\treturn CGRectMake(rect.left, CGBitmapContextGetHeight(context) - rect.top - height, rect.right - rect.left, height);"
    "const CGFloat top = static_cast<CGFloat>(rect.top);\n\t\tconst CGFloat bottom = static_cast<CGFloat>(rect.bottom);\n\t\tconst CGFloat left = static_cast<CGFloat>(rect.left);\n\t\tconst CGFloat right = static_cast<CGFloat>(rect.right);\n\t\tconst CGFloat contextHeight = static_cast<CGFloat>(CGBitmapContextGetHeight(context));\n\t\treturn CGRectMake(left, contextHeight - bottom, right - left, bottom - top);"
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[void InterfaceLib_InitGraf(InterfaceLib::Globals* globals, MachineState* state)
{
	CFOwningRef<CGDisplayModeRef> displayMode = CGDisplayCopyDisplayMode(CGMainDisplayID());
	int16_t width = static_cast<int16_t>(CGDisplayModeGetWidth(displayMode));
	int16_t height = static_cast<int16_t>(CGDisplayModeGetHeight(displayMode));
	
	InterfaceLib::Rect screenRect;
	screenRect.left = 0;
	screenRect.right = width;
	screenRect.top = 0;
	screenRect.bottom = height;
	InterfaceLib::UGrafPort& port = globals->grafPorts.AllocateColorGrafPort(screenRect, nullptr, "QD Screen Port");
	uint32_t grafPtr = globals->allocator.ToIntPtr(&port);
	
	// initialize qd while we're at it
	QDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(state->r3 - sizeof(QDGlobals) + sizeof(UInt32));
	qd->screenBits.bounds = screenRect;
	qd->thePort = grafPtr;
	
	TODO("Initialize patterns and cursor");
}]=]
    [=[void InterfaceLib_InitGraf(InterfaceLib::Globals* globals, MachineState* state)
{
	const CGRect desktop = classix_desktop_bounds();
	InterfaceLib::Rect screenRect{};
	screenRect.right = static_cast<int16_t>(desktop.size.width);
	screenRect.bottom = static_cast<int16_t>(desktop.size.height);
	const int16_t width = screenRect.right.Get();
	InterfaceLib::UGrafPort& port = globals->grafPorts.AllocateColorGrafPort(screenRect, nullptr, "QD Screen Port");
	uint32_t grafPtr = globals->allocator.ToIntPtr(&port);
	globals->grafPorts.SetScreenPort(port);
	
	QDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(state->r3 - sizeof(QDGlobals) + sizeof(UInt32));
	qd->screenBits.baseAddr = 0;
	qd->screenBits.rowBytes = (width + 7) / 8;
	qd->screenBits.bounds = screenRect;
	globals->screenBits = qd->screenBits;
	qd->thePort = grafPtr;
	static constexpr uint8_t dkGray[8] = {0xee, 0xbb, 0xee, 0xbb, 0xee, 0xbb, 0xee, 0xbb};
	static constexpr uint8_t ltGray[8] = {0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22};
	static constexpr uint8_t gray[8] = {0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55};
	static constexpr uint8_t black[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
	static constexpr uint8_t white[8] = {};
	std::memcpy(qd->dkGray.pat, dkGray, sizeof(dkGray));
	std::memcpy(qd->ltGray.pat, ltGray, sizeof(ltGray));
	std::memcpy(qd->gray.pat, gray, sizeof(gray));
	std::memcpy(qd->black.pat, black, sizeof(black));
	std::memcpy(qd->white.pat, white, sizeof(white));
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "globals->grafPorts.SetScreenPort(port);\n\tglobals->grafPorts.SetCurrentPort(port);"
    "globals->grafPorts.SetScreenPort(port);"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "classix_quickdraw_random.h")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"kernel/classix_quickdraw_random.h\"\n#include \"InterfaceLib.h\""
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "quickdrawGlobalsAddress")
    classix_replace(
      "QDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(state->r3 - sizeof(QDGlobals) + sizeof(UInt32));"
      "globals->quickdrawGlobalsAddress = state->r3 - sizeof(QDGlobals) + sizeof(UInt32);\n\tQDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(globals->quickdrawGlobalsAddress);\n\tqd->randSeed = 1;"
      classix_quickdraw_text "${classix_quickdraw_text}")
    classix_replace(
      [=[void InterfaceLib_Random(InterfaceLib::Globals* globals, MachineState* state)
{
	// FIXME cheap implementation that doesn't use the value of randSeed
	int16_t number = static_cast<int16_t>(random() & 0xffff);
	state->r3 = number;
}]=]
      [=[void InterfaceLib_Random(InterfaceLib::Globals* globals, MachineState* state)
{
	if (globals->quickdrawGlobalsAddress == 0)
		throw std::runtime_error("Random requires initialized QuickDraw globals");
	QDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(globals->quickdrawGlobalsAddress);
	uint32_t seed = static_cast<uint32_t>(static_cast<int32_t>(qd->randSeed));
	const uint32_t initialSeed = seed;
	const int16_t value = classix_quickdraw_random(seed);
	qd->randSeed = static_cast<int32_t>(seed);
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(value));
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace) {
		static uint32_t previousSeed = 0;
		static unsigned int reseedCount = 0;
		if (initialSeed != previousSeed && reseedCount++ < 64)
			std::fprintf(stderr, "CLASSIX_RANDOM_RESEED caller=0x%08x seed=0x%08x\n", state->lr, initialSeed);
		previousSeed = seed;
	}
}]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "classix_quickdraw_random\\(seed\\)" OR
     NOT classix_quickdraw_text MATCHES "qd->randSeed = 1")
    message(FATAL_ERROR "Could not connect QuickDraw Random to guest globals")
  endif()
  if(NOT classix_quickdraw_text MATCHES "OpenPort received a truncated GrafPort")
    classix_replace(
      "void InterfaceLib_ClosePort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      [=[void InterfaceLib_ClosePort(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("ClosePort requires a GrafPort");
	const auto portDetails = globals->allocator.GetDetails(state->r3);
	if (!portDetails)
		throw std::invalid_argument("ClosePort received an invalid GrafPort");
	const uint32_t portOffset = globals->allocator.GetAllocationOffset(state->r3);
	if (portOffset > portDetails->Size() ||
			sizeof(InterfaceLib::GrafPort) > portDetails->Size() - portOffset)
		throw std::invalid_argument("ClosePort received a truncated GrafPort");
	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);
	if (globals->grafPorts.IsScreenGrayGrafPort(port)) {
		globals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, state->r3);
		globals->grafPorts.DestroyGrafPort(port);
	}
}]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
    classix_replace(
      "void InterfaceLib_OpenPort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      [=[void InterfaceLib_OpenPort(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("OpenPort requires a GrafPort");
	const auto portDetails = globals->allocator.GetDetails(state->r3);
	if (!portDetails)
		throw std::invalid_argument("OpenPort received an invalid GrafPort");
	const uint32_t portOffset = globals->allocator.GetAllocationOffset(state->r3);
	if (portOffset > portDetails->Size() ||
			sizeof(InterfaceLib::GrafPort) > portDetails->Size() - portOffset)
		throw std::invalid_argument("OpenPort received a truncated GrafPort");

	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);
	globals->grafPorts.InitializeScreenGrayGrafPort(port);
	port.gray.portBits = globals->screenBits;

	static constexpr uint8_t blackPattern[8] =
		{0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
	std::memcpy(port.gray.pnPat.pat, blackPattern, sizeof(blackPattern));
	std::memcpy(port.gray.fillPat.pat, blackPattern, sizeof(blackPattern));
	port.gray.pnSize.h = 1;
	port.gray.pnSize.v = 1;
	port.gray.pnMode = 8;
	port.gray.txFont = 0;
	port.gray.txMode = 1;
	port.gray.txSize = 12;
	port.gray.fgColor = 0;
	port.gray.bkColor = -1;
	const IOSurfaceID surface = globals->grafPorts.SurfaceOfGrafPort(port);
	if (!globals->ipc().PerformAction<bool>(
			IPCMessage::RegisterScreenPort, state->r3, surface)) {
		globals->grafPorts.DestroyGrafPort(port);
		throw std::runtime_error("OpenPort could not register its screen surface");
	}
	globals->grafPorts.SetCurrentPort(port);
}]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
    if(NOT classix_quickdraw_text MATCHES "OpenPort received a truncated GrafPort")
      message(FATAL_ERROR "Could not patch Classix OpenPort")
    endif()
    classix_replace(
      "\t\tthrow std::runtime_error(\"OpenPort could not register its screen surface\");\n\t}\n}"
      "\t\tthrow std::runtime_error(\"OpenPort could not register its screen surface\");\n\t}\n\tglobals->grafPorts.SetCurrentPort(port);\n}"
      classix_quickdraw_text "${classix_quickdraw_text}")
    classix_replace(
      "\tstd::memset(&port.gray, 0, sizeof(port.gray));\n\tglobals->grafPorts.InitializeScreenGrayGrafPort(port);"
      "\tglobals->grafPorts.InitializeScreenGrayGrafPort(port);"
      classix_quickdraw_text "${classix_quickdraw_text}")
    classix_replace(
      "\tport.gray.pnMode = 0;\n\tport.gray.txFont = 0;\n\tport.gray.txSize = 12;"
      "\tport.gray.pnMode = 8;\n\tport.gray.txFont = 0;\n\tport.gray.txMode = 1;\n\tport.gray.txSize = 12;"
      classix_quickdraw_text "${classix_quickdraw_text}")
    if(NOT classix_quickdraw_text MATCHES "CLASSIX_SCREEN_PORT_TRACE")
      classix_replace(
        "\tif (globals->grafPorts.IsScreenGrayGrafPort(port)) {\n\t\tglobals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, state->r3);"
        "\tif (globals->grafPorts.IsScreenGrayGrafPort(port)) {\n\t\tif (const char* trace = std::getenv(\"COCAINE_CLASSIX_TRACE_DRAWING\"); trace && *trace)\n\t\t\tstd::fprintf(stderr, \"CLASSIX_SCREEN_PORT_TRACE action=close port=0x%08x caller=0x%08x\\n\", state->r3, state->lr);\n\t\tglobals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, state->r3);"
        classix_quickdraw_text "${classix_quickdraw_text}")
      classix_replace(
        "\tglobals->grafPorts.SetCurrentPort(port);\n}\n\nvoid InterfaceLib_"
        "\tglobals->grafPorts.SetCurrentPort(port);\n\tif (const char* trace = std::getenv(\"COCAINE_CLASSIX_TRACE_DRAWING\"); trace && *trace)\n\t\tstd::fprintf(stderr, \"CLASSIX_SCREEN_PORT_TRACE action=open port=0x%08x caller=0x%08x\\n\", state->r3, state->lr);\n}\n\nvoid InterfaceLib_"
        classix_quickdraw_text "${classix_quickdraw_text}")
      if(NOT classix_quickdraw_text MATCHES "CLASSIX_SCREEN_PORT_TRACE action=close" OR
         NOT classix_quickdraw_text MATCHES "CLASSIX_SCREEN_PORT_TRACE action=open")
        message(FATAL_ERROR "Could not add screen port diagnostics")
      endif()
    endif()
  endif()
  classix_replace(
    "void InterfaceLib_ClipRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ClipRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("ClipRect requires a rectangle");
	const auto rectDetails = globals->allocator.GetDetails(state->r3);
	if (!rectDetails)
		throw std::invalid_argument("ClipRect received an invalid rectangle");
	const uint32_t rectOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (rectOffset > rectDetails->Size() ||
			sizeof(InterfaceLib::Rect) > rectDetails->Size() - rectOffset)
		throw std::invalid_argument("ClipRect received a truncated rectangle");

	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (context == nullptr)
		throw std::runtime_error("ClipRect requires a graphics context");
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const CGRect clip = rect.left < rect.right && rect.top < rect.bottom
		? RectToCGRect(rect, context) : CGRectZero;
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	if (trace != nullptr && *trace != '\0' && *trace != '0') {
		static unsigned int clipTraceCount = 0;
		if (clipTraceCount++ < 64) {
			const CGRect previous = CGContextGetClipBoundingBox(context);
			std::fprintf(stderr,
				"CLASSIX_CLIPRECT_TRACE count=%u caller=0x%08x "
				"rect=(%d,%d,%d,%d) clip=(%.1f,%.1f,%.1f,%.1f) "
				"previous=(%.1f,%.1f,%.1f,%.1f)\n",
				clipTraceCount, state->lr, rect.left, rect.top,
				rect.right, rect.bottom, clip.origin.x, clip.origin.y,
				clip.size.width, clip.size.height, previous.origin.x,
				previous.origin.y, previous.size.width, previous.size.height);
		}
	}
	CGContextResetClip(context);
	CGContextClipToRect(context, clip);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "ClipRect requires a rectangle")
    message(FATAL_ERROR "Could not patch Classix ClipRect")
  endif()
  classix_replace(
    "\tCGContextResetClip(context);\n\tCGContextClipToRect(context, clip);"
    "\tglobals->grafPorts.SetClipRect(port, clip);"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "grafPorts.SetClipRect\\(port, clip\\)")
    message(FATAL_ERROR "Could not preserve Classix update clipping in ClipRect")
  endif()
  classix_replace(
    "void InterfaceLib_EmptyRgn(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_EmptyRgn(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("EmptyRgn requires a region handle");
	const auto handleDetails = globals->allocator.GetDetails(state->r3);
	if (!handleDetails)
		throw std::invalid_argument("EmptyRgn received an invalid region handle");
	const size_t handleOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (handleOffset > handleDetails->Size() ||
			sizeof(Common::UInt32) > handleDetails->Size() - handleOffset)
		throw std::invalid_argument("EmptyRgn received a truncated region handle");
	const uint32_t regionAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (regionAddress == 0)
		throw std::invalid_argument("EmptyRgn received a null region record");
	const auto regionDetails = globals->allocator.GetDetails(regionAddress);
	if (!regionDetails)
		throw std::invalid_argument("EmptyRgn received an invalid region record");
	const size_t regionOffset =
		globals->allocator.GetAllocationOffset(regionAddress);
	if (regionOffset > regionDetails->Size() ||
			regionDetails->Size() - regionOffset < sizeof(InterfaceLib::MacRegion))
		throw std::invalid_argument("EmptyRgn received a truncated region record");
	const auto* region =
		globals->allocator.ToPointer<InterfaceLib::MacRegion>(regionAddress);
	const size_t regionSize = region->rgnSize.Get();
	if (regionSize < sizeof(InterfaceLib::MacRegion) ||
			regionSize > regionDetails->Size() - regionOffset)
		throw std::invalid_argument("EmptyRgn received an invalid region size");
	state->r3 = region->rgnBBox.left >= region->rgnBBox.right ||
		region->rgnBBox.top >= region->rgnBBox.bottom;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_EmptyRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_EmptyRect(InterfaceLib::Globals* globals, MachineState* state)
{
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	state->r3 = rect.top >= rect.bottom || rect.left >= rect.right;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_LocalToGlobal(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LocalToGlobal(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("LocalToGlobal requires a point");

	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const InterfaceLib::Rect& portRect =
		port.IsColor() ? port.color.portRect : port.gray.portRect;
	const InterfaceLib::Rect* pixelsBounds = nullptr;
	bool isGuestGWorldPixMap = false;
	if (port.IsColor())
	{
		const uint32_t pixMapHandle = port.color.portPixMap.Get();
		if (pixMapHandle == 0)
			throw std::invalid_argument("LocalToGlobal requires a PixMap");
		const uint32_t pixMapAddress =
			globals->allocator.ToPointer<Common::UInt32>(pixMapHandle)->Get();
		if (pixMapAddress == 0)
			throw std::invalid_argument("LocalToGlobal requires a PixMap");
		const auto pixMapDetails = globals->allocator.GetDetails(pixMapAddress);
		if (!pixMapDetails)
			throw std::invalid_argument("LocalToGlobal requires an allocated PixMap");
		isGuestGWorldPixMap =
			pixMapDetails->GetAllocationName() == "GWorld PixMap and pixels";
		const size_t boundsOffset =
			isGuestGWorldPixMap
				? offsetof(InterfaceLib::BitMap, bounds)
				: offsetof(InterfaceLib::PixMap, bounds);
		pixelsBounds =
			globals->allocator.ToPointer<InterfaceLib::Rect>(pixMapAddress + boundsOffset);
	}
	else
	{
		pixelsBounds = &port.gray.portBits.bounds;
	}
	int16_t originH = static_cast<int16_t>(
		pixelsBounds->left.Get() - portRect.left.Get());
	int16_t originV = static_cast<int16_t>(
		pixelsBounds->top.Get() - portRect.top.Get());
	if (!isGuestGWorldPixMap)
	{
		const uint32_t portKey = globals->allocator.ToIntPtr(&port);
		const auto windowOrigin =
			globals->ipc().PerformComplexAction<std::tuple<bool, InterfaceLib::Point>>(
				IPCMessage::GetWindowOrigin, portKey);
		if (std::get<0>(windowOrigin))
		{
			originH = static_cast<int16_t>(std::get<1>(windowOrigin).h);
			originV = static_cast<int16_t>(std::get<1>(windowOrigin).v);
		}
		else if (port.IsColor())
		{
			if (originH == 0)
				originH = portRect.left.Get();
			if (originV == 0)
				originV = portRect.top.Get();
		}
	}
	InterfaceLib::Point* point =
		globals->allocator.ToPointer<InterfaceLib::Point>(state->r3);
	const int16_t inputH = point->h;
	const int16_t inputV = point->v;
	point->h = static_cast<int16_t>(
		static_cast<int16_t>(point->h) + originH);
	point->v = static_cast<int16_t>(
		static_cast<int16_t>(point->v) + originV);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0' && *trace != '0') {
		static unsigned int count = 0;
		if (count++ < 256)
			std::fprintf(stderr,
				"CLASSIX_COORD_TRACE LocalToGlobal caller=0x%08x port=0x%08x "
				"point=(%d,%d) origin=(%d,%d) result=(%d,%d)\n",
				state->lr, globals->allocator.ToIntPtr(&port), inputH, inputV,
				originH, originV, static_cast<int16_t>(point->h),
				static_cast<int16_t>(point->v));
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GlobalToLocal(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GlobalToLocal(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GlobalToLocal requires a point");

	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const InterfaceLib::Rect& portRect =
		port.IsColor() ? port.color.portRect : port.gray.portRect;
	const InterfaceLib::Rect* pixelsBounds = nullptr;
	bool isGuestGWorldPixMap = false;
	if (port.IsColor())
	{
		const uint32_t pixMapHandle = port.color.portPixMap.Get();
		if (pixMapHandle == 0)
			throw std::invalid_argument("GlobalToLocal requires a PixMap");
		const uint32_t pixMapAddress =
			globals->allocator.ToPointer<Common::UInt32>(pixMapHandle)->Get();
		if (pixMapAddress == 0)
			throw std::invalid_argument("GlobalToLocal requires a PixMap");
		const auto pixMapDetails = globals->allocator.GetDetails(pixMapAddress);
		if (!pixMapDetails)
			throw std::invalid_argument("GlobalToLocal requires an allocated PixMap");
		isGuestGWorldPixMap =
			pixMapDetails->GetAllocationName() == "GWorld PixMap and pixels";
		const size_t boundsOffset =
			isGuestGWorldPixMap
				? offsetof(InterfaceLib::BitMap, bounds)
				: offsetof(InterfaceLib::PixMap, bounds);
		pixelsBounds =
			globals->allocator.ToPointer<InterfaceLib::Rect>(pixMapAddress + boundsOffset);
	}
	else
	{
		pixelsBounds = &port.gray.portBits.bounds;
	}
	int16_t originH = static_cast<int16_t>(
		pixelsBounds->left.Get() - portRect.left.Get());
	int16_t originV = static_cast<int16_t>(
		pixelsBounds->top.Get() - portRect.top.Get());
	if (!isGuestGWorldPixMap)
	{
		const uint32_t portKey = globals->allocator.ToIntPtr(&port);
		const auto windowOrigin =
			globals->ipc().PerformComplexAction<std::tuple<bool, InterfaceLib::Point>>(
				IPCMessage::GetWindowOrigin, portKey);
		if (std::get<0>(windowOrigin))
		{
			originH = static_cast<int16_t>(std::get<1>(windowOrigin).h);
			originV = static_cast<int16_t>(std::get<1>(windowOrigin).v);
		}
		else if (port.IsColor())
		{
			if (originH == 0)
				originH = portRect.left.Get();
			if (originV == 0)
				originV = portRect.top.Get();
		}
	}
	InterfaceLib::Point* point =
		globals->allocator.ToPointer<InterfaceLib::Point>(state->r3);
	const int16_t inputH = point->h;
	const int16_t inputV = point->v;
	point->h = static_cast<int16_t>(
		static_cast<int16_t>(point->h) - originH);
	point->v = static_cast<int16_t>(
		static_cast<int16_t>(point->v) - originV);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0' && *trace != '0') {
		static unsigned int count = 0;
		if (count++ < 256)
			std::fprintf(stderr,
				"CLASSIX_COORD_TRACE GlobalToLocal caller=0x%08x port=0x%08x "
				"point=(%d,%d) origin=(%d,%d) result=(%d,%d)\n",
				state->lr, globals->allocator.ToIntPtr(&port), inputH, inputV,
				originH, originV, static_cast<int16_t>(point->h),
				static_cast<int16_t>(point->v));
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GetMainDevice(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetMainDevice(InterfaceLib::Globals* globals, MachineState* state)
{
	#pragma pack(push, 2)
	struct GuestGDevice {
		Common::SInt16 gdRefNum;
		Common::SInt16 gdID;
		Common::SInt16 gdType;
		Common::UInt32 gdITable;
		Common::SInt16 gdResPref;
		Common::UInt32 gdSearchProc;
		Common::UInt32 gdCompProc;
		Common::SInt16 gdFlags;
		Common::UInt32 gdPMap;
		Common::SInt32 gdRefCon;
		Common::UInt32 gdNextGD;
		InterfaceLib::Rect gdRect;
		Common::SInt32 gdMode;
		Common::SInt16 gdCCBytes;
		Common::SInt16 gdCCDepth;
		Common::UInt32 gdCCXData;
		Common::UInt32 gdCCXMask;
		Common::UInt32 gdExt;
	};
	struct GuestPixMap {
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
	#pragma pack(pop)
	static_assert(offsetof(GuestGDevice, gdRect) == 34);
	static_assert(sizeof(GuestGDevice) == 62);
	static_assert(offsetof(GuestPixMap, packSize) == 18);
	static_assert(sizeof(GuestPixMap) == 50);

	if (globals->mainDeviceHandle == 0) {
		auto* device = globals->allocator.Allocate<GuestGDevice>("main display device");
		auto* handle = globals->allocator.Allocate<Common::UInt32>("main display device handle");
		const CGRect desktop = classix_desktop_bounds();
		const size_t width = std::max<size_t>(1, std::min<size_t>(desktop.size.width, 0x3fff));
		const size_t rowBytes = width;
		const size_t maxHeight = std::min<size_t>(
			std::numeric_limits<int16_t>::max(), (64 * 1024 * 1024) / rowBytes);
		const size_t height = std::max<size_t>(
			1, std::min<size_t>(desktop.size.height, maxHeight));
		auto* pixmap = globals->allocator.Allocate<GuestPixMap>("main display pixel map");
		auto* pixmapHandle = globals->allocator.Allocate<Common::UInt32>("main display pixel map handle");
		constexpr size_t colorCount = 256;
		auto* colorTableHandle = globals->allocator.Allocate<Common::UInt32>("main display color table handle");
		auto* colorTableBytes = globals->allocator.Allocate(
			"main display color table",
			sizeof(InterfaceLib::ColorTable) + colorCount * sizeof(InterfaceLib::ColorSpec));
		auto* colorTable = reinterpret_cast<InterfaceLib::ColorTable*>(colorTableBytes);
		auto* colorSpecs = reinterpret_cast<InterfaceLib::ColorSpec*>(
			colorTableBytes + sizeof(InterfaceLib::ColorTable));
		const auto& defaultPalette = globals->grafPorts.GetDefaultPalette();
		if (defaultPalette.pmEntries.Get() != colorCount)
			throw std::runtime_error("Main display requires the standard 256-color palette");
		colorTable->count = colorCount - 1;
		for (size_t i = 0; i < colorCount; ++i) {
			colorSpecs[i].value = static_cast<int16_t>(i);
			const auto& color = defaultPalette.pmInfo[i].ciRGB;
			colorSpecs[i].rgb.red = static_cast<uint16_t>((color.red.Get() >> 8) * 257);
			colorSpecs[i].rgb.green = static_cast<uint16_t>((color.green.Get() >> 8) * 257);
			colorSpecs[i].rgb.blue = static_cast<uint16_t>((color.blue.Get() >> 8) * 257);
		}
		colorTableHandle->Set(globals->allocator.ToIntPtr(colorTable));
		auto* pixels = globals->allocator.Allocate("main display pixels", rowBytes * height);
		std::memset(pixels, 0, rowBytes * height);
		device->gdNextGD = 0;
		device->gdType = 2;
		constexpr uint16_t colorDeviceAttribute = 0;
		constexpr uint16_t screenDeviceAttribute = 13;
		constexpr uint16_t screenActiveAttribute = 15;
		const uint16_t deviceFlags =
			(uint16_t{1} << colorDeviceAttribute) |
			(uint16_t{1} << screenDeviceAttribute) |
			(uint16_t{1} << screenActiveAttribute);
		device->gdFlags = static_cast<int16_t>(deviceFlags);
		device->gdCCDepth = 8;
		device->gdPMap = globals->allocator.ToIntPtr(pixmapHandle);
		device->gdRect.bottom = static_cast<int16_t>(height);
		device->gdRect.right = static_cast<int16_t>(width);
		pixmap->baseAddr = globals->allocator.ToIntPtr(pixels);
		pixmap->rowBytes = static_cast<int16_t>(rowBytes | 0x8000);
		pixmap->bounds.bottom = static_cast<int16_t>(height);
		pixmap->bounds.right = static_cast<int16_t>(width);
		pixmap->hRes = 72 << 16;
		pixmap->vRes = 72 << 16;
		pixmap->pixelType = 0;
		pixmap->pixelSize = 8;
		pixmap->cmpCount = 1;
		pixmap->cmpSize = 8;
		pixmap->pixelFormat = 0x08;
		pixmap->pmTable = globals->allocator.ToIntPtr(colorTableHandle);
		pixmapHandle->Set(globals->allocator.ToIntPtr(pixmap));
		handle->Set(globals->allocator.ToIntPtr(device));
		globals->mainDeviceHandle = globals->allocator.ToIntPtr(handle);
		classix_track_screen_pixels(globals, globals->allocator.ToIntPtr(pixmap));
	}
	state->r3 = globals->mainDeviceHandle;
	if (globals->currentDeviceHandle == 0)
		globals->currentDeviceHandle = globals->mainDeviceHandle;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GetGDevice(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetGDevice(InterfaceLib::Globals* globals, MachineState* state)
{
	if (globals->currentDeviceHandle == 0)
		InterfaceLib_GetMainDevice(globals, state);
	else
		state->r3 = globals->currentDeviceHandle;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace( "device->gdType = 2;" "device->gdType = 0;"
    classix_quickdraw_text "${classix_quickdraw_text}")
  # A device's color table indexes by position (ctFlags bit 15); its entries'
  # value fields hold reservation and client bits, not indices. Copies of it
  # made with HandToHand must keep that flag.
  if(NOT classix_quickdraw_text MATCHES "ClassixDeviceTableFlag")
    classix_replace( "\t\tcolorTable->count = colorCount - 1;\n"
      "\t\tconstexpr uint16_t ClassixDeviceTableFlag = 0x8000;\n\t\tcolorTable->seed = 8;\n\t\tcolorTable->flags = static_cast<int16_t>(ClassixDeviceTableFlag);\n\t\tcolorTable->count = colorCount - 1;\n"
      classix_quickdraw_text "${classix_quickdraw_text}")
    if(NOT classix_quickdraw_text MATCHES "ClassixDeviceTableFlag")
      message(FATAL_ERROR "Could not mark the Classix main display color table as a device table")
    endif()
  endif()
  classix_replace(
    "void InterfaceLib_ProtectEntry(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[namespace {
bool ClassixColorRange(Common::Allocator& allocator, uint32_t address, size_t size)
{
	const auto details = allocator.GetDetails(address);
	if (!details) return false;
	const size_t offset = allocator.GetAllocationOffset(address);
	return offset <= details->Size() && size <= details->Size() - offset &&
		allocator.IsGuestMemoryAccessible(address, size);
}

struct ClassixDeviceColorTable {
	InterfaceLib::ColorTable* table;
	uint32_t address;
	uint8_t client;
};

ClassixDeviceColorTable ClassixCurrentDeviceColorTable(InterfaceLib::Globals* globals)
{
	MachineState deviceState{};
	InterfaceLib_GetGDevice(globals, &deviceState);
	auto& allocator = globals->allocator;
	auto readHandle = [&](uint32_t address) {
		if (!ClassixColorRange(allocator, address, sizeof(Common::UInt32)))
			throw std::runtime_error("Color Manager encountered an invalid handle");
		return allocator.ToPointer<Common::UInt32>(address)->Get();
	};
	const uint32_t device = readHandle(deviceState.r3);
	if (!ClassixColorRange(allocator, device, 26))
		throw std::runtime_error("Color Manager encountered an invalid graphics device");
	const uint32_t pixmapHandle = allocator.ToPointer<Common::UInt32>(device + 22)->Get();
	const uint32_t pixmap = readHandle(pixmapHandle);
	if (!ClassixColorRange(allocator, pixmap, 46))
		throw std::runtime_error("Color Manager encountered an invalid pixel map");
	const uint32_t tableHandle = allocator.ToPointer<Common::UInt32>(pixmap + 42)->Get();
	const uint32_t tableAddress = readHandle(tableHandle);
	if (!ClassixColorRange(allocator, tableAddress, sizeof(InterfaceLib::ColorTable)))
		throw std::runtime_error("Color Manager encountered an invalid color table");
	return {allocator.ToPointer<InterfaceLib::ColorTable>(tableAddress), tableAddress,
		static_cast<uint8_t>(allocator.ToPointer<Common::SInt16>(device + 2)->Get())};
}

InterfaceLib::ColorSpec* ClassixColorTableEntry(InterfaceLib::Globals* globals,
		const ClassixDeviceColorTable& device, int16_t index)
{
	if (index < 0) return nullptr;
	if (index > device.table->count.Get()) {
		globals->quickdrawError = -153;
		return nullptr;
	}
	const size_t tableSize = sizeof(InterfaceLib::ColorTable) +
		(static_cast<size_t>(index) + 1) * sizeof(InterfaceLib::ColorSpec);
	if (!ClassixColorRange(globals->allocator, device.address, tableSize))
		throw std::runtime_error("Color Manager encountered a truncated color table");
	return &device.table->table[index];
}
}

void InterfaceLib_ProtectEntry(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t index = static_cast<int16_t>(state->r3);
	if (index < 0) return;
	const auto device = ClassixCurrentDeviceColorTable(globals);
	auto* entry = ClassixColorTableEntry(globals, device, index);
	if (!entry) return;
	const uint16_t value = static_cast<uint16_t>(entry->value.Get());
	constexpr uint16_t protectedBit = 0x8000;
	if (static_cast<uint8_t>(state->r4) != 0) {
		if (value & protectedBit) {
			globals->quickdrawError = -154;
			return;
		}
		entry->value = static_cast<int16_t>(value | protectedBit);
	} else {
		entry->value = static_cast<int16_t>(value & ~protectedBit);
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "ClassixColorRange")
    classix_replace( "namespace {\nstruct ClassixDeviceColorTable"
      [=[namespace {
bool ClassixColorRange(Common::Allocator& allocator, uint32_t address, size_t size)
{
	const auto details = allocator.GetDetails(address);
	if (!details) return false;
	const size_t offset = allocator.GetAllocationOffset(address);
	return offset <= details->Size() && size <= details->Size() - offset &&
		allocator.IsGuestMemoryAccessible(address, size);
}

struct ClassixDeviceColorTable]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
    classix_replace( "if (!allocator.IsGuestMemoryAccessible(address, sizeof(Common::UInt32)))\n\t\t\tthrow std::runtime_error(\"Color Manager encountered an invalid handle\");"
      "if (!ClassixColorRange(allocator, address, sizeof(Common::UInt32)))\n\t\t\tthrow std::runtime_error(\"Color Manager encountered an invalid handle\");"
      classix_quickdraw_text "${classix_quickdraw_text}")
    foreach(classix_color_range "device, 26" "pixmap, 46" "tableAddress, sizeof(InterfaceLib::ColorTable)")
      classix_replace( "if (!allocator.IsGuestMemoryAccessible(${classix_color_range}))"
        "if (!ClassixColorRange(allocator, ${classix_color_range}))"
        classix_quickdraw_text "${classix_quickdraw_text}")
    endforeach()
    classix_replace( "if (!globals->allocator.IsGuestMemoryAccessible(device.address, tableSize))"
      "if (!ClassixColorRange(globals->allocator, device.address, tableSize))"
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  classix_replace(
    "void InterfaceLib_GetCTSeed(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetCTSeed(InterfaceLib::Globals* globals, MachineState* state)
{
	if (++globals->colorTableSeed == 0) ++globals->colorTableSeed;
	state->r3 = globals->colorTableSeed;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_ReserveEntry(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ReserveEntry(InterfaceLib::Globals* globals, MachineState* state)
{
	const auto device = ClassixCurrentDeviceColorTable(globals);
	globals->quickdrawError = 0;
	auto* entry = ClassixColorTableEntry(globals, device, static_cast<int16_t>(state->r3));
	if (entry) {
		const uint16_t value = static_cast<uint16_t>(entry->value.Get());
		constexpr uint16_t reservedBit = 0x4000;
		if (static_cast<uint8_t>(state->r4) != 0) {
			if (value & reservedBit) globals->quickdrawError = -154;
			entry->value = static_cast<int16_t>((value & 0xff00) | reservedBit | device.client);
		} else {
			entry->value = static_cast<int16_t>(value & ~reservedBit);
		}
	}
	MachineState seedState{};
	do {
		InterfaceLib_GetCTSeed(globals, &seedState);
	} while (seedState.r3 == static_cast<uint32_t>(static_cast<int32_t>(device.table->seed)));
	device.table->seed = static_cast<int32_t>(seedState.r3);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_QDError(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_QDError(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(globals->quickdrawError));
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "kernel/classix_color.h")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"kernel/classix_color.h\"\n#include \"InterfaceLib.h\""
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  classix_replace(
    "void InterfaceLib_MakeITable(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_MakeITable(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_make_itable(globals, state);\n}"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "classix_make_itable\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix MakeITable")
  endif()
  classix_replace(
    "void InterfaceLib_Index2Color(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_Index2Color(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_index_to_color(globals, state);\n}"
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_Color2Index(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_Color2Index(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_color_to_index(globals, state);\n}"
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_DisposeCTable(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_DisposeCTable(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_dispose_ctable(globals, state);\n}"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(classix_quickdraw_text MATCHES "std::numeric_limits<uint16_t>::max\\(\\) - color.red")
    classix_replace(
      [=[void InterfaceLib_InvertColor(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib::RGBColor& color = *globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
	color.red = std::numeric_limits<uint16_t>::max() - color.red;
	color.green = std::numeric_limits<uint16_t>::max() - color.green;
	color.blue = std::numeric_limits<uint16_t>::max() - color.blue;
}]=]
      "void InterfaceLib_InvertColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_invert_color(globals, state);\n}"
      classix_quickdraw_text "${classix_quickdraw_text}")
  else()
    classix_replace(
      "void InterfaceLib_InvertColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_InvertColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_invert_color(globals, state);\n}"
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "classix_index_to_color\\(globals, state\\)" OR
     NOT classix_quickdraw_text MATCHES "classix_color_to_index\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix color conversion")
  endif()
  classix_replace(
    "void InterfaceLib_SetEntries(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetEntries(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t start = static_cast<int16_t>(state->r3);
	const int16_t count = static_cast<int16_t>(state->r4);
	const size_t number = static_cast<size_t>(std::max<int>(count, 0)) + 1;
	MachineState deviceState{};
	InterfaceLib_GetGDevice(globals, &deviceState);
	auto& allocator = globals->allocator;
	if (!allocator.IsGuestMemoryAccessible(deviceState.r3, sizeof(Common::UInt32)))
		throw std::runtime_error("SetEntries received an invalid graphics device handle");
	const uint32_t deviceAddress = allocator.ToPointer<Common::UInt32>(deviceState.r3)->Get();
	if (!allocator.IsGuestMemoryAccessible(deviceAddress, 6))
		throw std::runtime_error("SetEntries received an invalid graphics device");
	globals->quickdrawError = 0;
	if (allocator.ToPointer<Common::SInt16>(deviceAddress + 4)->Get() != 0) {
		globals->quickdrawError = -155;
		return;
	}
	const auto device = ClassixCurrentDeviceColorTable(globals);
	if (device.table->count.Get() < 0 || device.table->count.Get() > 255)
		throw std::runtime_error("SetEntries requires an indexed color table");
	if (start >= 0 && static_cast<size_t>(start) + number >
			static_cast<size_t>(device.table->count.Get()) + 1) {
		globals->quickdrawError = -153;
		return;
	}
	const size_t bytes = number * sizeof(InterfaceLib::ColorSpec);
	const auto details = allocator.GetDetails(state->r5);
	if (!details)
		throw std::runtime_error("SetEntries received an invalid color array");
	const size_t offset = allocator.GetAllocationOffset(state->r5);
	if (offset > details->Size() || bytes > details->Size() - offset ||
			!allocator.IsGuestMemoryAccessible(state->r5, bytes))
		throw std::runtime_error("SetEntries received a truncated color array");
	const auto* input = allocator.ToPointer<InterfaceLib::ColorSpec>(state->r5);
	std::vector<InterfaceLib::ColorSpec> colors(input, input + number);
	std::vector<int16_t> indices;
	indices.reserve(number);
	for (size_t i = 0; i < number; ++i) {
		const int32_t index = start >= 0 ? start + static_cast<int32_t>(i) :
			static_cast<int16_t>(colors[i].value.Get());
		if (index < 0 || index > device.table->count.Get()) {
			indices.push_back(-1);
			continue;
		}
		auto* entry = ClassixColorTableEntry(globals, device, static_cast<int16_t>(index));
		const uint16_t value = static_cast<uint16_t>(entry->value.Get());
		if ((value & 0x8000) || ((value & 0x4000) &&
				static_cast<uint8_t>(value) != device.client)) {
			globals->quickdrawError = -154;
			return;
		}
		indices.push_back(static_cast<int16_t>(index));
	}
	std::array<bool, 256> changed{};
	std::array<uint32_t, 256> palette{};
	for (size_t i = 0; i < number; ++i) {
		if (indices[i] < 0) continue;
		auto* entry = ClassixColorTableEntry(globals, device, indices[i]);
		entry->value = static_cast<int16_t>((static_cast<uint16_t>(entry->value.Get()) & 0xff00) |
			device.client);
		entry->rgb = colors[i].rgb;
		const size_t index = static_cast<size_t>(indices[i]);
		if (index < changed.size()) {
			changed[index] = true;
			palette[index] =
				(static_cast<uint32_t>(static_cast<uint16_t>(entry->rgb.red.Get()) >> 8) << 16) |
				(static_cast<uint32_t>(static_cast<uint16_t>(entry->rgb.green.Get()) >> 8) << 8) |
				(static_cast<uint16_t>(entry->rgb.blue.Get()) >> 8);
		}
	}
	if (deviceState.r3 == globals->mainDeviceHandle) {
		std::vector<ClassixPaletteSurfaceUpdate> updates;
		for (size_t first = 0; first < changed.size();) {
			if (!changed[first]) { ++first; continue; }
			size_t end = first + 1;
			while (end < changed.size() && changed[end]) ++end;
			std::vector<ClassixPaletteSurfaceUpdate> rangeUpdates;
			ClassixApplyPictPalettePixels(static_cast<int16_t>(first),
				palette.data() + first, end - first, &rangeUpdates);
			updates.insert(updates.end(), rangeUpdates.begin(), rangeUpdates.end());
			first = end;
		}
		for (const auto& update : updates) {
			auto* port = allocator.ToPointer<InterfaceLib::UGrafPort>(update.portAddress);
			if (!port || !globals->uiChannel)
				throw std::runtime_error("SetEntries cannot publish an updated palette");
			if (!globals->grafPorts.UpdateRegion(*port, update.dirtyRect))
				globals->ipc().PerformAction<void>(
					IPCMessage::SetDirtyRect, update.portAddress, update.dirtyRect);
			if (globals->windowRegionAllocations.count(update.portAddress))
				globals->ipc().PerformAction<void>(IPCMessage::RequestUpdate, update.portAddress);
		}
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "SetEntries received a truncated color array")
    message(FATAL_ERROR "Could not patch Classix SetEntries")
  endif()
  if(NOT classix_quickdraw_text MATCHES "classix_invalidate_device_inverse\\(globals\\)")
    classix_replace(
      "\tif (deviceState.r3 == globals->mainDeviceHandle) {\n\t\tstd::vector<ClassixPaletteSurfaceUpdate> updates;"
      "\tif (std::any_of(changed.begin(), changed.end(), [](bool entry) { return entry; }))\n\t\tclassix_invalidate_device_inverse(globals);\n\tif (deviceState.r3 == globals->mainDeviceHandle) {\n\t\tstd::vector<ClassixPaletteSurfaceUpdate> updates;"
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "classix_invalidate_device_inverse\\(globals\\)")
    message(FATAL_ERROR "Could not patch Classix palette inverse-table invalidation")
  endif()
  classix_replace(
    "void InterfaceLib_SetClientID(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetClientID(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t client = static_cast<int16_t>(state->r3);
	MachineState deviceState{};
	InterfaceLib_GetGDevice(globals, &deviceState);
	auto& allocator = globals->allocator;
	if (!allocator.IsGuestMemoryAccessible(deviceState.r3, sizeof(Common::UInt32)))
		throw std::runtime_error("SetClientID received an invalid graphics device handle");
	const uint32_t device = allocator.ToPointer<Common::UInt32>(deviceState.r3)->Get();
	if (!allocator.IsGuestMemoryAccessible(device, 4))
		throw std::runtime_error("SetClientID received an invalid graphics device");
	allocator.ToPointer<Common::SInt16>(device + 2)->Set(client);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_SetDeviceAttribute(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetDeviceAttribute(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t attribute = static_cast<int16_t>(state->r4);
	if (attribute < 0 || attribute >= 16)
		throw std::invalid_argument("SetDeviceAttribute received an invalid attribute");
	auto& allocator = globals->allocator;
	if (!allocator.IsGuestMemoryAccessible(state->r3, sizeof(Common::UInt32)))
		throw std::runtime_error("SetDeviceAttribute received an invalid graphics device handle");
	const uint32_t device = allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (!allocator.IsGuestMemoryAccessible(device, 22))
		throw std::runtime_error("SetDeviceAttribute received an invalid graphics device");
	auto* flags = allocator.ToPointer<Common::UInt16>(device + 20);
	const uint16_t bit = uint16_t{1} << attribute;
	flags->Set(static_cast<uint8_t>(state->r5) ? flags->Get() | bit : flags->Get() & ~bit);
	globals->quickdrawError = 0;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "ClassixCurrentDeviceColorTable" OR
     NOT classix_quickdraw_text MATCHES "reservedBit = 0x4000" OR
     NOT classix_quickdraw_text MATCHES "globals->colorTableSeed" OR
     NOT classix_quickdraw_text MATCHES "globals->quickdrawError" OR
     NOT classix_quickdraw_text MATCHES "SetClientID received an invalid graphics device" OR
     NOT classix_quickdraw_text MATCHES "SetDeviceAttribute received an invalid attribute")
    message(FATAL_ERROR "Could not patch Classix Color Manager entry protection and reservation")
  endif()
  classix_replace(
    "void InterfaceLib_GetDeviceList(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetDeviceList(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_GetMainDevice(globals, state);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GetNextDevice(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetNextDevice(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0) {
		state->r3 = 0;
		return;
	}

	const uint32_t deviceAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (deviceAddress == 0) {
		state->r3 = 0;
		return;
	}
	const auto details = globals->allocator.GetDetails(deviceAddress);
	if (!details)
		throw std::runtime_error("GetNextDevice received an invalid GDHandle");

	#pragma pack(push, 2)
	struct DeviceLink
	{
		uint8_t prefix[30];
		Common::UInt32 gdNextGD;
	};
	#pragma pack(pop)
	static_assert(offsetof(DeviceLink, gdNextGD) == 30);
	const uint32_t offset = globals->allocator.GetAllocationOffset(deviceAddress);
	if (offset > details->Size() ||
			details->Size() - offset < sizeof(DeviceLink))
		throw std::runtime_error("GetNextDevice received an incomplete GDevice");
	const auto* device =
		globals->allocator.ToPointer<DeviceLink>(deviceAddress);
	state->r3 = device->gdNextGD.Get();
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_TestDeviceAttribute(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TestDeviceAttribute(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t attribute = static_cast<int16_t>(state->r4);
	if (state->r3 == 0 || attribute < 0 || attribute >= 16) {
		state->r3 = 0;
		return;
	}

	const uint32_t deviceAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto details = globals->allocator.GetDetails(deviceAddress);
	if (deviceAddress == 0 || !details) {
		state->r3 = 0;
		return;
	}

	#pragma pack(push, 2)
	struct DeviceFlags
	{
		uint8_t prefix[20];
		Common::SInt16 gdFlags;
	};
	#pragma pack(pop)
	static_assert(offsetof(DeviceFlags, gdFlags) == 20);
	const uint32_t offset = globals->allocator.GetAllocationOffset(deviceAddress);
	if (offset > details->Size() ||
			details->Size() - offset < sizeof(DeviceFlags))
		throw std::runtime_error("TestDeviceAttribute received an incomplete GDevice");
	const auto* device =
		globals->allocator.ToPointer<DeviceFlags>(deviceAddress);
	const uint16_t flags = static_cast<uint16_t>(device->gdFlags);
	state->r3 = (flags & (uint16_t{1} << attribute)) != 0;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_SetGDevice(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetGDevice(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("SetGDevice requires a GDHandle");

	const uint32_t deviceAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (deviceAddress == 0 || !globals->allocator.GetDetails(deviceAddress))
		throw std::invalid_argument("SetGDevice requires a valid GDHandle");

	globals->currentDeviceHandle = state->r3;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GetPicture(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetPicture(InterfaceLib::Globals* globals, MachineState* state)
{
	if (auto* picture = globals->resources().GetRawResource(
			Common::FourCharCode("PICT"), static_cast<uint16_t>(state->r3)))
		state->r3 = globals->allocator.ToIntPtr(&picture->handle());
	else
		state->r3 = 0;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GetPort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetPort(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetPort requires a GrafPtr output pointer");
	auto* output = globals->allocator.ToPointer<Common::UInt32>(state->r3);
	output->Set(globals->allocator.ToIntPtr(&globals->grafPorts.GetCurrentPort()));
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_BackColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[#include <set>
#include <tuple>

static void ClassixTraceBackgroundColor(InterfaceLib::Globals* globals,
		MachineState* state, const InterfaceLib::RGBColor& color)
{
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	if (!trace || !*trace || *trace == '0') return;
	const uint32_t port = globals->allocator.ToIntPtr(&globals->grafPorts.GetCurrentPort());
	static std::set<std::tuple<uint32_t, uint32_t, uint16_t, uint16_t, uint16_t>> seen;
	if (seen.size() < 512 &&
			seen.emplace(port, state->lr, color.red.Get(), color.green.Get(), color.blue.Get()).second)
		std::fprintf(stderr, "CLASSIX_BACKGROUND_TRACE port=0x%08x bg=%04x,%04x,%04x caller=0x%08x\n",
			port, color.red.Get(), color.green.Get(), color.blue.Get(), state->lr);
}

static InterfaceLib::RGBColor ClassixLegacyQuickDrawColor(uint32_t value)
{
	static constexpr uint16_t colors[8][3] = {
		{0, 0, 0}, {0xfc00, 0xf37d, 0x052f}, {0xf2d7, 0x0856, 0x84ec},
		{0xdd6b, 0x08c2, 0x06a2}, {0x0241, 0xab54, 0xeaff},
		{0, 0x8000, 0x11b0}, {0, 0, 0xd400}, {0xffff, 0xffff, 0xffff}
	};
	const uint32_t index = (value & 1) ? (value >> 6) & 7 : 7;
	InterfaceLib::RGBColor color{};
	color.red = colors[index][0];
	color.green = colors[index][1];
	color.blue = colors[index][2];
	return color;
}

static void ClassixSetBackgroundColor(InterfaceLib::UGrafPort& port,
		const InterfaceLib::RGBColor& color)
{
	if (port.IsColor()) {
		port.color.rgbBgColor = color;
	} else {
		const uint32_t packed = (uint32_t(color.red.Get() >> 8) << 16) |
			(uint32_t(color.green.Get() >> 8) << 8) | uint32_t(color.blue.Get() >> 8);
		port.gray.bkColor = static_cast<int32_t>(packed);
	}
}

void InterfaceLib_BackColor(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	ClassixSetBackgroundColor(port, ClassixLegacyQuickDrawColor(state->r3));
	ClassixTraceBackgroundColor(globals, state, ClassixLegacyQuickDrawColor(state->r3));
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_ForeColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[static void ClassixSetForegroundColor(InterfaceLib::UGrafPort& port,
		CGContextRef context, const InterfaceLib::RGBColor& color)
{
	if (port.IsColor()) {
		port.color.rgbFgColor = color;
	} else {
		const uint32_t packed = (uint32_t(color.red.Get() >> 8) << 16) |
			(uint32_t(color.green.Get() >> 8) << 8) | uint32_t(color.blue.Get() >> 8);
		port.gray.fgColor = static_cast<int32_t>(packed);
	}
	CGContextSetRGBFillColor(context, color.red.Get() / 65535.0,
		color.green.Get() / 65535.0, color.blue.Get() / 65535.0, 1);
	CGContextSetRGBStrokeColor(context, color.red.Get() / 65535.0,
		color.green.Get() / 65535.0, color.blue.Get() / 65535.0, 1);
}

void InterfaceLib_ForeColor(InterfaceLib::Globals* globals, MachineState* state)
{
	static constexpr uint16_t colors[8][3] = {
		{0, 0, 0}, {0xfc00, 0xf37d, 0x052f}, {0xf2d7, 0x0856, 0x84ec},
		{0xdd6b, 0x08c2, 0x06a2}, {0x0241, 0xab54, 0xeaff},
		{0, 0x8000, 0x11b0}, {0, 0, 0xd400}, {0xffff, 0xffff, 0xffff}
	};
	const uint32_t index = (state->r3 & 1) ? (state->r3 >> 6) & 7 : 7;
	InterfaceLib::RGBColor color{};
	color.red = colors[index][0];
	color.green = colors[index][1];
	color.blue = colors[index][2];
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	ClassixSetForegroundColor(port, globals->grafPorts.ContextOfGrafPort(port), color);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[	static constexpr uint16_t colors[8][3] = {
		{0, 0, 0}, {0xfc00, 0xf37d, 0x052f}, {0xf2d7, 0x0856, 0x84ec},
		{0xdd6b, 0x08c2, 0x06a2}, {0x0241, 0xab54, 0xeaff},
		{0, 0x8000, 0x11b0}, {0, 0, 0xd400}, {0xffff, 0xffff, 0xffff}
	};
	const uint32_t index = (state->r3 & 1) ? (state->r3 >> 6) & 7 : 7;
	InterfaceLib::RGBColor color{};
	color.red = colors[index][0];
	color.green = colors[index][1];
	color.blue = colors[index][2];]=]
    [=[	const InterfaceLib::RGBColor color = ClassixLegacyQuickDrawColor(state->r3);]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[	port.color.rgbFgColor = *globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
	
	CGFloat max = std::numeric_limits<uint16_t>::max();
	CGFloat r = port.color.rgbFgColor.red / max;
	CGFloat g = port.color.rgbFgColor.green / max;
	CGFloat b = port.color.rgbFgColor.blue / max;
	
	CGContextRef ctx = globals->grafPorts.ContextOfGrafPort(port);
	CGContextSetRGBFillColor(ctx, r, g, b, 1);
	CGContextSetRGBStrokeColor(ctx, r, g, b, 1);]=]
    [=[	ClassixSetForegroundColor(port, globals->grafPorts.ContextOfGrafPort(port),
		*globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3));]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  string(FIND "${classix_quickdraw_text}"
    "ClassixSetForegroundColor(port, globals->grafPorts.ContextOfGrafPort(port), color);"
    classix_forecolor_call)
  string(FIND "${classix_quickdraw_text}"
    "ClassixSetForegroundColor(port, globals->grafPorts.ContextOfGrafPort(port),\n\t\t*globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3));"
    classix_rgbforecolor_call)
  if(NOT classix_quickdraw_text MATCHES "static void ClassixSetForegroundColor" OR
     classix_forecolor_call EQUAL -1 OR classix_rgbforecolor_call EQUAL -1)
    message(FATAL_ERROR "Could not patch Classix QuickDraw foreground colors")
  endif()
  classix_replace(
    "void InterfaceLib_GetForeColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetForeColor(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetForeColor requires an RGBColor output pointer");
	const UGrafPort& port = globals->grafPorts.GetCurrentPort();
	*globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3) = port.color.rgbFgColor;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[	if (state->r3 == 0)
		throw std::invalid_argument("GetForeColor requires an RGBColor output pointer");
	const UGrafPort& port = globals->grafPorts.GetCurrentPort();
	*globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3) = port.color.rgbFgColor;]=]
    [=[	if (!globals->allocator.IsGuestMemoryAccessible(state->r3, sizeof(InterfaceLib::RGBColor)))
		throw std::invalid_argument("GetForeColor requires an RGBColor output pointer");
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	InterfaceLib::RGBColor& color = *globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
	if (port.IsColor()) {
		color = port.color.rgbFgColor;
	} else {
		const uint32_t packed = static_cast<uint32_t>(port.gray.fgColor.Get());
		color.red = static_cast<uint16_t>(((packed >> 16) & 0xff) * 0x101);
		color.green = static_cast<uint16_t>(((packed >> 8) & 0xff) * 0x101);
		color.blue = static_cast<uint16_t>((packed & 0xff) * 0x101);
	}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "const uint32_t packed = static_cast<uint32_t>\\(port.gray.fgColor.Get\\(\\)\\)")
    message(FATAL_ERROR "Could not patch Classix GetForeColor for gray ports")
  endif()
  classix_replace(
    "void InterfaceLib_GetBackColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetBackColor(InterfaceLib::Globals* globals, MachineState* state)
{
	if (!globals->allocator.IsGuestMemoryAccessible(state->r3, sizeof(InterfaceLib::RGBColor)))
		throw std::invalid_argument("GetBackColor requires an RGBColor output pointer");
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	InterfaceLib::RGBColor& color = *globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
	if (port.IsColor()) {
		color = port.color.rgbBgColor;
	} else {
		const uint32_t packed = static_cast<uint32_t>(port.gray.bkColor.Get());
		color.red = static_cast<uint16_t>(((packed >> 16) & 0xff) * 0x101);
		color.green = static_cast<uint16_t>(((packed >> 8) & 0xff) * 0x101);
		color.blue = static_cast<uint16_t>((packed & 0xff) * 0x101);
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_RGBBackColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_RGBBackColor(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	if (!port.IsColor())
	{
		std::cerr << "*** Using RGBBackColor on a non-color port" << std::endl;
		return;
	}
	if (state->r3 == 0)
		throw std::invalid_argument("RGBBackColor requires an RGBColor pointer");
	port.color.rgbBgColor =
		*globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[	if (state->r3 == 0)
		throw std::invalid_argument("RGBBackColor requires an RGBColor pointer");
	port.color.rgbBgColor =
		*globals->allocator.ToPointer<InterfaceLib::RGBColor>(state->r3);]=]
    [=[	InterfaceLib::RGBColor color{};
	if (!globals->allocator.ReadGuestMemory(state->r3, &color, sizeof(color)))
		throw std::invalid_argument("RGBBackColor requires an RGBColor pointer");
	ClassixSetBackgroundColor(port, color);
	ClassixTraceBackgroundColor(globals, state, color);]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  string(FIND "${classix_quickdraw_text}"
    "ClassixSetBackgroundColor(port, ClassixLegacyQuickDrawColor(state->r3));"
    classix_backcolor_call)
  string(FIND "${classix_quickdraw_text}"
    "ClassixSetBackgroundColor(port, color);"
    classix_rgbbackcolor_call)
  string(FIND "${classix_quickdraw_text}"
    "const InterfaceLib::RGBColor color = ClassixLegacyQuickDrawColor(state->r3);"
    classix_forecolor_mapping)
  if(classix_backcolor_call EQUAL -1 OR classix_rgbbackcolor_call EQUAL -1 OR
     classix_forecolor_mapping EQUAL -1 OR
     NOT classix_quickdraw_text MATCHES "const uint32_t packed = static_cast<uint32_t>\\(port.gray.bkColor.Get\\(\\)\\)")
    message(FATAL_ERROR "Could not patch Classix QuickDraw background colors")
  endif()
  classix_replace(
    "void InterfaceLib_CopyBits(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CopyBits(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_copy_bits(globals, state);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_prepend_once(classix_quickdraw_text "${classix_quickdraw_text}" "#include \"kernel/classix_copybits.h\"\n")
  classix_replace(
    "void InterfaceLib_CopyMask(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_CopyMask(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_copy_mask(globals, state);\n}"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "classix_copy_mask\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix CopyMask")
  endif()
  classix_replace(
    "void InterfaceLib_StdBits(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_StdBits(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r8 = state->r7;
	state->r7 = state->r6;
	state->r6 = state->r5;
	state->r5 = state->r4;
	state->r4 = globals->allocator.ToIntPtr(
		&globals->grafPorts.GetCurrentPort().gray.portBits);
	InterfaceLib_CopyBits(globals, state);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_ErasePoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ErasePoly(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	CGContextSaveGState(context);
	ClassixSetBackgroundFillColor(port, context);
	ClassixDrawPolygon(globals, state->r3, true, state->lr);
	CGContextRestoreGState(context);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_EraseRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_EraseRect(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const auto pixpat = globals->pixPatBackgrounds.find(globals->allocator.ToIntPtr(&port));
	if (pixpat != globals->pixPatBackgrounds.end()) {
		classix_paint_pixpat_rect(globals, state->r3, pixpat->second);
		return;
	}
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	CGRect destination = RectToCGRect(rect, context);
	if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			traceDrawing != nullptr && *traceDrawing != '\0' && *traceDrawing != '0') {
		const InterfaceLib::Rect& bounds =
			port.IsColor() ? port.color.portRect : port.gray.portRect;
		std::cerr << "ERASERECT bounds=(" << bounds.left << "," << bounds.top << ","
			<< bounds.right << "," << bounds.bottom << ") rect=(" << rect.left << ","
			<< rect.top << "," << rect.right << "," << rect.bottom << ")"
			<< " destination=(" << destination.origin.x << ","
			<< destination.origin.y << "," << destination.size.width << ","
			<< destination.size.height << ") context="
			<< CGBitmapContextGetWidth(context) << "x"
			<< CGBitmapContextGetHeight(context) << std::endl;
	}

	CGContextSaveGState(context);
	ClassixSetBackgroundFillColor(port, context);
	CGContextFillRect(context, destination);
	CGContextRestoreGState(context);

	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (!globals->grafPorts.UpdateRegion(port, destination))
		globals->ipc().PerformAction<void>(
			IPCMessage::SetDirtyRect, key, destination);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_ScrollRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ScrollRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("ScrollRect requires a rectangle");
	const auto rectDetails = globals->allocator.GetDetails(state->r3);
	if (!rectDetails)
		throw std::invalid_argument("ScrollRect received an invalid rectangle");
	const size_t rectOffset = globals->allocator.GetAllocationOffset(state->r3);
	if (rectOffset > rectDetails->Size() ||
			sizeof(InterfaceLib::Rect) > rectDetails->Size() - rectOffset)
		throw std::invalid_argument("ScrollRect received a truncated rectangle");

	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (context == nullptr)
		throw std::runtime_error("ScrollRect requires a graphics context");
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const int32_t top = rect.top.Get();
	const int32_t left = rect.left.Get();
	const int32_t bottom = rect.bottom.Get();
	const int32_t right = rect.right.Get();
	const int32_t width = right - left;
	const int32_t height = bottom - top;
	const int32_t dh = static_cast<int16_t>(state->r4);
	const int32_t dv = static_cast<int16_t>(state->r5);

	int32_t updateTop = 0;
	int32_t updateLeft = 0;
	int32_t updateBottom = 0;
	int32_t updateRight = 0;
	if (width > 0 && height > 0 && (dh != 0 || dv != 0)) {
		updateTop = top;
		updateLeft = left;
		updateBottom = bottom;
		updateRight = right;
		if (dh == 0 && dv > 0 && dv < height)
			updateBottom = top + dv;
		else if (dh == 0 && dv < 0 && -dv < height)
			updateTop = bottom + dv;
		else if (dv == 0 && dh > 0 && dh < width)
			updateRight = left + dh;
		else if (dv == 0 && dh < 0 && -dh < width)
			updateLeft = right + dh;
	}

	if (state->r6 != 0) {
		const auto handleDetails = globals->allocator.GetDetails(state->r6);
		if (!handleDetails)
			throw std::invalid_argument("ScrollRect received an invalid region handle");
		const size_t handleOffset =
			globals->allocator.GetAllocationOffset(state->r6);
		if (handleOffset > handleDetails->Size() ||
				sizeof(Common::UInt32) > handleDetails->Size() - handleOffset)
			throw std::invalid_argument("ScrollRect received a truncated region handle");
		const uint32_t regionAddress =
			globals->allocator.ToPointer<Common::UInt32>(state->r6)->Get();
		const auto regionDetails = globals->allocator.GetDetails(regionAddress);
		if (!regionDetails)
			throw std::invalid_argument("ScrollRect received an invalid region record");
		const size_t regionOffset =
			globals->allocator.GetAllocationOffset(regionAddress);
		if (regionOffset > regionDetails->Size() ||
				sizeof(InterfaceLib::MacRegion) >
					regionDetails->Size() - regionOffset)
			throw std::invalid_argument("ScrollRect received a truncated region record");
		InterfaceLib::MacRegion* region =
			globals->allocator.ToPointer<InterfaceLib::MacRegion>(regionAddress);
		region->rgnSize = sizeof(InterfaceLib::MacRegion);
		region->rgnBBox.top.Set(static_cast<int16_t>(updateTop));
		region->rgnBBox.left.Set(static_cast<int16_t>(updateLeft));
		region->rgnBBox.bottom.Set(static_cast<int16_t>(updateBottom));
		region->rgnBBox.right.Set(static_cast<int16_t>(updateRight));
	}

	const CGRect destination = RectToCGRect(rect, context);
	if (width > 0 && height > 0 && (dh != 0 || dv != 0)) {
		const CGRect copyDestination = CGRectIntersection(destination,
			CGRectOffset(destination, dh, -dv));
		if (!CGRectIsNull(copyDestination) && !CGRectIsEmpty(copyDestination)) {
			CGImageRef image = CGBitmapContextCreateImage(context);
			if (image == nullptr)
				throw std::runtime_error("ScrollRect could not snapshot its port");
			CGContextSaveGState(context);
			CGContextClipToRect(context, copyDestination);
			CGContextSetInterpolationQuality(context, kCGInterpolationNone);
			CGContextDrawImage(context,
				CGRectMake(dh, -dv, CGImageGetWidth(image),
					CGImageGetHeight(image)), image);
			CGContextRestoreGState(context);
			CGImageRelease(image);
		}
		const uint32_t key = globals->allocator.ToIntPtr(&port);
		if (!globals->grafPorts.UpdateRegion(port, destination))
			globals->ipc().PerformAction<void>(
				InterfaceLib::IPCMessage::SetDirtyRect, key, destination);
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_PaintRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PaintRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("PaintRect requires a rectangle");
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	if (static_cast<int16_t>(rect.right) <= static_cast<int16_t>(rect.left) ||
			static_cast<int16_t>(rect.bottom) <= static_cast<int16_t>(rect.top))
		return;

	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const auto pixpat = globals->pixPatPens.find(globals->allocator.ToIntPtr(&port));
	if (pixpat != globals->pixPatPens.end()) {
		if (port.color.pnMode.Get() != 8)
			throw std::invalid_argument("PaintRect PixPat mode is unsupported");
		classix_paint_pixpat_rect(globals, state->r3, pixpat->second);
		return;
	}
	auto* storage = globals->allocator.Allocate(
		"PaintRect scratch", sizeof(InterfaceLib::Pattern));
	auto* pattern = reinterpret_cast<InterfaceLib::Pattern*>(storage);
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

	MachineState fillState = *state;
	fillState.r4 = globals->allocator.ToIntPtr(pattern);
	InterfaceLib_FillRect(globals, &fillState);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "bitmapDrawing.paintPatternXor")
    classix_replace(
      [=[	MachineState fillState = *state;
	fillState.r4 = globals->allocator.ToIntPtr(pattern);]=]
      [=[	if ((port.IsColor() ? port.color.pnMode.Get() : port.gray.pnMode.Get()) == 10) {
		bitmapDrawing.paintPatternXor(rect, *pattern);
		return;
	}
	MachineState fillState = *state;
	fillState.r4 = globals->allocator.ToIntPtr(pattern);]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "bitmapDrawing.paintPatternXor")
    message(FATAL_ERROR "Could not patch Classix pattern XOR")
  endif()
  classix_replace(
    "bitmapDrawing.paintPatternXor(rect, *pattern);"
    "bitmapDrawing.paintPatternXor(rect, *pattern, classix_color_to_index);"
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_GetCTable(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetCTable(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* resource = globals->resources().GetRawResource(
		Common::FourCharCode("clut"), static_cast<uint16_t>(state->r3));
	if (resource == nullptr) {
		state->r3 = 0;
		return;
	}

	const size_t resourceSize = resource->end() - resource->begin();
	const size_t writableSize = sizeof(InterfaceLib::ColorTable) +
		256 * sizeof(InterfaceLib::ColorSpec);
	if (resourceSize >= writableSize) {
		state->r3 = globals->allocator.ToIntPtr(&resource->handle());
		return;
	}

	auto* handle = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
		"GetCTable writable copy", writableSize);
	uint8_t* data = reinterpret_cast<uint8_t*>(handle + 1);
	std::fill(data, data + writableSize, 0);
	std::copy(resource->begin(), resource->end(), data);
	handle->Set(globals->allocator.ToIntPtr(data));
	state->r3 = globals->allocator.ToIntPtr(handle);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[void InterfaceLib_GetCTable(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* resource = globals->resources().GetRawResource(
		Common::FourCharCode("clut"), static_cast<uint16_t>(state->r3));
	if (resource == nullptr) {
		state->r3 = 0;
		return;
	}

	const size_t resourceSize = resource->end() - resource->begin();
	const size_t writableSize = sizeof(InterfaceLib::ColorTable) +
		256 * sizeof(InterfaceLib::ColorSpec);
	if (resourceSize >= writableSize) {
		state->r3 = globals->allocator.ToIntPtr(&resource->handle());
		return;
	}

	auto* handle = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
		"GetCTable writable copy", writableSize);
	uint8_t* data = reinterpret_cast<uint8_t*>(handle + 1);
	std::fill(data, data + writableSize, 0);
	std::copy(resource->begin(), resource->end(), data);
	handle->Set(globals->allocator.ToIntPtr(data));
	state->r3 = globals->allocator.ToIntPtr(handle);
}]=]
    "void InterfaceLib_GetCTable(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_ctable(globals, state);\n}"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "classix_get_ctable\\(globals, state\\)" OR
     NOT classix_quickdraw_text MATCHES "classix_dispose_ctable\\(globals, state\\)" OR
     NOT classix_quickdraw_text MATCHES "classix_invert_color\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix color table lifecycle")
  endif()
  classix_replace(
    "void InterfaceLib_PenMode(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PenMode(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const int16_t mode = static_cast<int16_t>(state->r3);
	if (port.IsColor())
		port.color.pnMode = mode;
	else
		port.gray.pnMode = mode;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_PenNormal(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PenNormal(InterfaceLib::Globals* globals, MachineState*)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const uint32_t portKey = globals->allocator.ToIntPtr(&port);
	if (globals->pixPatPens.erase(portKey)) {
		std::fill(globals->penPatterns[portKey].pat, globals->penPatterns[portKey].pat + 8, 0xff);
		port.color.pnPixPat = 0;
	}
	port.color.pnSize.h = 1;
	port.color.pnSize.v = 1;
	port.color.pnMode = 8;
	CGContextSetLineWidth(globals->grafPorts.ContextOfGrafPort(port), 1);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    [=[	if (globals->pixPatPens.erase(portKey)) {
		std::fill(globals->penPatterns[portKey].pat, globals->penPatterns[portKey].pat + 8, 0xff);
		port.color.pnPixPat = 0;
	}]=]
    [=[	globals->penPatterns.erase(portKey);
	if (globals->pixPatPens.erase(portKey))
		port.color.pnPixPat = 0;
	if (!port.IsColor())
		std::fill(port.gray.pnPat.pat, port.gray.pnPat.pat + 8, 0xff);]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_PenPat(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PenPat(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("PenPat requires a pattern");
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const InterfaceLib::Pattern& pattern =
		*globals->allocator.ToPointer<InterfaceLib::Pattern>(state->r3);
	const uint32_t portKey = globals->allocator.ToIntPtr(&port);
	globals->penPatterns[portKey] = pattern;
	if (globals->pixPatPens.erase(portKey))
		port.color.pnPixPat = 0;
	if (!port.IsColor())
		port.gray.pnPat = pattern;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_PenSize(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PenSize(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	port.color.pnSize.h = static_cast<int16_t>(state->r3);
	port.color.pnSize.v = static_cast<int16_t>(state->r4);
	CGContextSetLineWidth(globals->grafPorts.ContextOfGrafPort(port),
			std::max<int16_t>(1, port.color.pnSize.h));
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_Line(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_Line(InterfaceLib::Globals* globals, MachineState* state)
{
	const UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const int16_t h = static_cast<int16_t>(port.color.pnLoc.h + static_cast<int16_t>(state->r3));
	const int16_t v = static_cast<int16_t>(port.color.pnLoc.v + static_cast<int16_t>(state->r4));
	state->r3 = static_cast<uint16_t>(h);
	state->r4 = static_cast<uint16_t>(v);
	InterfaceLib_LineTo(globals, state);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_Move(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_Move(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const int16_t h = static_cast<int16_t>(
		port.color.pnLoc.h + static_cast<int16_t>(state->r3));
	const int16_t v = static_cast<int16_t>(
		port.color.pnLoc.v + static_cast<int16_t>(state->r4));
	port.color.pnLoc.h = h;
	port.color.pnLoc.v = v;

	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	const CGPoint point = PointToCGPoint(port.color.pnLoc, context);
	CGContextMoveToPoint(context, point.x, point.y);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_DrawPicture(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DrawPicture(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* handle = globals->allocator.ToPointer<Common::UInt32>(state->r3);
	if (handle == nullptr)
		throw std::runtime_error("DrawPicture received a null picture handle");
	const uint32_t dataAddress = handle->Get();
	const uint8_t* pictureData = globals->allocator.ToPointer<const uint8_t>(dataAddress);
	const auto details = globals->allocator.GetDetails(dataAddress);
	if (pictureData == nullptr || details == nullptr)
		throw std::runtime_error("DrawPicture received an invalid picture handle");
	const size_t offset = globals->allocator.GetAllocationOffset(dataAddress);
	if (offset > details->Size() || details->Size() - offset < 2)
		throw std::runtime_error("DrawPicture received an incomplete picture resource");
	// Resource lengths are authoritative; PICT's 16-bit picSize wraps on large resources.
	size_t pictureSize = details->Size() - offset;

	const auto* destinationRect =
		globals->allocator.ToPointer<InterfaceLib::Rect>(state->r4);
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	ClassixDecodedPICT decoded = ClassixDecodePICT(pictureData, pictureSize);
	try {
		if (!decoded.indices.empty()) {
			std::array<uint32_t, 256> colors{};
			std::array<bool, 256> present{};
			if (classix_get_pict_palette(globals, colors, present))
				ClassixRemapPictPalette(decoded, colors, present);
		}
	} catch (...) {
		if (decoded.image != nullptr) CGImageRelease(decoded.image);
		throw;
	}
	CGImageRef image = decoded.image;
	if (image == nullptr)
		throw std::runtime_error(
				"Could not decode PICT resource " + details->GetAllocationName());
	const CGRect destination = RectToCGRect(*destinationRect, context);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	const char* tracePath = std::getenv("COCAINE_CLASSIX_TRACE_CALLS");
	const char* tracePictures = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	if ((tracePath != nullptr && *tracePath != '\0') ||
			(tracePictures != nullptr && *tracePictures != '\0' && *tracePictures != '0')) {
		const auto portDetails = globals->allocator.GetDetails(key);
		const InterfaceLib::Rect& bounds =
			port.IsColor() ? port.color.portRect : port.gray.portRect;
		const CGAffineTransform transform = CGContextGetCTM(context);
		const CGRect clip = CGContextGetClipBoundingBox(context);
		size_t nonWhitePixels = 0;
		bool pixelStatsAvailable = false;
		CFDataRef imageData =
			CGDataProviderCopyData(CGImageGetDataProvider(image));
		if (imageData != nullptr) {
			const UInt8* pixels = CFDataGetBytePtr(imageData);
			const size_t pixelCount =
				static_cast<size_t>(CFDataGetLength(imageData)) / 4;
			if (pixels != nullptr) {
				for (size_t i = 0; i < pixelCount; ++i) {
					const size_t offset = i * 4;
					if (pixels[offset] != 0xff || pixels[offset + 1] != 0xff ||
							pixels[offset + 2] != 0xff)
						++nonWhitePixels;
				}
				pixelStatsAvailable = true;
			}
			CFRelease(imageData);
		}
		std::ostringstream line;
		line << "PICT " << details->GetAllocationName()
			<< " port=0x" << std::hex << key << std::dec << " name=";
		if (portDetails)
			line << portDetails->GetAllocationName();
		else
			line << "<unknown>";
		line << " bounds=(" << bounds.left << "," << bounds.top << ","
			<< bounds.right << "," << bounds.bottom << ")"
			<< " rect=(" << destinationRect->left << ","
			<< destinationRect->top << "," << destinationRect->right << ","
			<< destinationRect->bottom << ")"
			<< " context=" << CGBitmapContextGetWidth(context) << "x"
			<< CGBitmapContextGetHeight(context)
			<< " image=" << CGImageGetWidth(image) << "x"
			<< CGImageGetHeight(image) << " nonWhitePixels=";
		if (pixelStatsAvailable)
			line << nonWhitePixels << "/"
				<< CGImageGetWidth(image) * CGImageGetHeight(image);
		else
			line << "unknown";
		line
			<< " destination=(" << destination.origin.x << ","
			<< destination.origin.y << "," << destination.size.width << ","
			<< destination.size.height << ")"
			<< " ctm=(" << transform.a << "," << transform.b << ","
			<< transform.c << "," << transform.d << "," << transform.tx
			<< "," << transform.ty << ")"
			<< " clip=(" << clip.origin.x << "," << clip.origin.y << ","
			<< clip.size.width << "," << clip.size.height << ")";
		if (tracePictures != nullptr && *tracePictures != '\0' && *tracePictures != '0')
			std::cerr << line.str() << std::endl;
		if (tracePath != nullptr && *tracePath != '\0') {
			static std::ofstream trace(tracePath, std::ios::app);
			if (trace)
				trace << line.str() << std::endl;
			else
				std::cerr << "Cannot open Classix call trace: " << tracePath << std::endl;
		}
	}
	CGContextDrawImage(context, destination, image);
	ClassixTrackPictPalettePixels(context, key, destination, decoded);
	CGContextFlush(context);
	const bool updateBatched = globals->grafPorts.UpdateRegion(port, destination);
	if (!updateBatched)
		globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, destination);
	if (tracePictures != nullptr && *tracePictures != '\0' && *tracePictures != '0')
		std::cerr << "PICT_UPDATE " << details->GetAllocationName()
			<< " dirty=" << (updateBatched ? "batched" : "sent")
			<< std::endl;
	CGImageRelease(image);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_NewRgn(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NewRgn(InterfaceLib::Globals* globals, MachineState* state)
{
	MacRegion* region = globals->allocator.Allocate<MacRegion>("NewRgn region");
	region->rgnSize = sizeof(MacRegion);
	region->rgnBBox.top = 0;
	region->rgnBBox.left = 0;
	region->rgnBBox.bottom = 0;
	region->rgnBBox.right = 0;

	Common::UInt32* handle =
			globals->allocator.Allocate<Common::UInt32>("NewRgn handle");
	handle->Set(globals->allocator.ToIntPtr(region));
	state->r3 = globals->allocator.ToIntPtr(handle);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  foreach(classix_region_op OpenRgn CloseRgn HidePen ShowPen DiffRgn DisposeRgn BitMapToRegion
      PtInRgn RectInRgn RectRgn SectRgn SetEmptyRgn)
    if(classix_region_op STREQUAL "OpenRgn")
      set(classix_region_dispatch "classix_region_open(globals, state)")
    elseif(classix_region_op STREQUAL "CloseRgn")
      set(classix_region_dispatch "classix_region_close(globals, state)")
    elseif(classix_region_op STREQUAL "HidePen")
      set(classix_region_dispatch "classix_region_hide_pen(globals, state)")
    elseif(classix_region_op STREQUAL "ShowPen")
      set(classix_region_dispatch "classix_region_show_pen(globals, state)")
    elseif(classix_region_op STREQUAL "BitMapToRegion")
      set(classix_region_dispatch "classix_bitmap_to_region(globals, state)")
    else()
      set(classix_region_dispatch "classix_region_call(globals, state, \"${classix_region_op}\")")
    endif()
    classix_replace(
      "void InterfaceLib_${classix_region_op}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_region_op}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_region_dispatch};\n}"
      classix_quickdraw_text "${classix_quickdraw_text}")
    string(FIND "${classix_quickdraw_text}" "${classix_region_dispatch}" classix_region_patch_position)
    if(classix_region_patch_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_region_op}")
    endif()
  endforeach()
  if(NOT classix_quickdraw_text MATCHES "Classix region recording does not support FrameOval")
    classix_replace(
      "void InterfaceLib_FrameOval(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tUGrafPort& port = globals->grafPorts.GetCurrentPort();"
      [=[void InterfaceLib_FrameOval(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	if ((port.IsColor() ? port.color.rgnSave.Get() : port.gray.rgnSave.Get()) != 0)
		throw std::runtime_error("Classix region recording does not support FrameOval");
	if (!classix_region_pen_visible(port)) return;]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "Classix region recording does not support FrameOval")
    message(FATAL_ERROR "Could not guard Classix region oval recording")
  endif()
  classix_replace(
    "void InterfaceLib_FrameRoundRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FrameRoundRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (!globals->allocator.IsGuestMemoryAccessible(state->r3, sizeof(InterfaceLib::Rect)))
		throw std::invalid_argument("FrameRoundRect requires a rectangle");
	auto& port = globals->grafPorts.GetCurrentPort();
	if ((port.IsColor() ? port.color.rgnSave.Get() : port.gray.rgnSave.Get()) != 0)
		throw std::runtime_error("Classix region recording does not support FrameRoundRect");
	if (!classix_region_pen_visible(port)) return;
	const auto& rect = *globals->allocator.ToPointer<const InterfaceLib::Rect>(state->r3);
	const int left = rect.left.Get(), top = rect.top.Get();
	const int width = rect.right.Get() - left, height = rect.bottom.Get() - top;
	const auto& penSize = port.IsColor() ? port.color.pnSize : port.gray.pnSize;
	const int penWidth = penSize.h.Get(), penHeight = penSize.v.Get();
	if (width <= 0 || height <= 0 || penWidth <= 0 || penHeight <= 0) return;
	const int mode = port.IsColor() ? port.color.pnMode.Get() : port.gray.pnMode.Get();
	if (mode != 8)
		throw std::runtime_error("FrameRoundRect only supports patCopy pen mode; received " + std::to_string(mode));
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (!context) throw std::runtime_error("FrameRoundRect requires a graphics context");
	const CGFloat radiusX = std::min(width, std::max(0, static_cast<int>(static_cast<int16_t>(state->r4)))) / 2.0;
	const CGFloat radiusY = std::min(height, std::max(0, static_cast<int>(static_cast<int16_t>(state->r5)))) / 2.0;
	const CGRect outer = CGRectMake(left, CGBitmapContextGetHeight(context) - rect.bottom.Get(), width, height);
	const CGRect inner = CGRectInset(outer, penWidth, penHeight);
	auto patternStorage = globals->allocator.AllocateAuto("FrameRoundRect pattern", sizeof(InterfaceLib::Pattern));
	auto* pattern = patternStorage.ToPointer<InterfaceLib::Pattern>();
	const auto savedPattern = globals->penPatterns.find(globals->allocator.ToIntPtr(&port));
	if (savedPattern == globals->penPatterns.end())
		std::fill(pattern->pat, pattern->pat + 8, 0xff);
	else
		*pattern = savedPattern->second;
	CGContextSaveGState(context);
	struct RestoreContext {
		CGContextRef context;
		~RestoreContext() { CGContextRestoreGState(context); }
	} restore{context};
	CGContextSetShouldAntialias(context, false);
	CGContextBeginPath(context);
	auto addRounded = [&](CGRect bounds, CGFloat x, CGFloat y) {
		if (x <= 0 || y <= 0) {
			CGContextAddRect(context, bounds);
		} else {
			CGPathRef path = CGPathCreateWithRoundedRect(bounds, x, y, nullptr);
			if (!path) throw std::runtime_error("Cannot create FrameRoundRect path");
			CGContextAddPath(context, path);
			CGPathRelease(path);
		}
	};
	addRounded(outer, radiusX, radiusY);
	if (inner.size.width > 0 && inner.size.height > 0)
		addRounded(inner, std::max<CGFloat>(0, radiusX - penWidth),
			std::max<CGFloat>(0, radiusY - penHeight));
	CGContextEOClip(context);
	MachineState fill{};
	fill.r3 = state->r3;
	fill.r4 = globals->allocator.ToIntPtr(pattern);
	InterfaceLib_FillRect(globals, &fill);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "throw std::runtime_error(\"FrameRoundRect only supports patCopy pen mode\");"
    "throw std::runtime_error(\"FrameRoundRect only supports patCopy pen mode; received \" + std::to_string(mode));"
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "FrameRoundRect only supports patCopy pen mode")
    message(FATAL_ERROR "Could not implement Classix FrameRoundRect")
  endif()
  if(NOT classix_quickdraw_text MATCHES "Classix SetPortBits guest bitmap backing")
  classix_replace(
    "void InterfaceLib_SetPortBits(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetPortBits(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("SetPortBits requires a bitmap");
	const auto bitmapDetails = globals->allocator.GetDetails(state->r3);
	if (!bitmapDetails)
		throw std::invalid_argument("SetPortBits received an invalid bitmap");
	const size_t bitmapOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (bitmapOffset > bitmapDetails->Size() ||
			bitmapDetails->Size() - bitmapOffset < sizeof(InterfaceLib::BitMap))
		throw std::invalid_argument("SetPortBits received an incomplete bitmap");

	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	if (!port.IsColor()) {
		const InterfaceLib::BitMap& bitmap =
			*globals->allocator.ToPointer<InterfaceLib::BitMap>(state->r3);
		if (globals->grafPorts.IsScreenGrayGrafPort(port) &&
				std::memcmp(&bitmap, &globals->screenBits, sizeof(bitmap)) != 0)
			throw std::runtime_error("SetPortBits to an offscreen bitmap is unsupported");
		port.gray.portBits = bitmap;
	}
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "SetPortBits received an invalid bitmap")
    message(FATAL_ERROR "Could not patch Classix SetPortBits")
  endif()
  # Older configured dependencies rejected guest-owned screen-port bitmaps.
  # ClassixPortDrawing now synchronizes each drawing operation through them.
  if(NOT classix_quickdraw_text MATCHES "Classix SetPortBits guest bitmap backing")
    classix_replace(
      [=[		if (globals->grafPorts.IsScreenGrayGrafPort(port) &&
				std::memcmp(&bitmap, &globals->screenBits, sizeof(bitmap)) != 0)
			throw std::runtime_error("SetPortBits to an offscreen bitmap is unsupported");
		port.gray.portBits = bitmap;]=]
      [=[		// Classix SetPortBits guest bitmap backing
		port.gray.portBits = bitmap;]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "Classix SetPortBits guest bitmap backing")
    message(FATAL_ERROR "Could not enable Classix SetPortBits guest bitmap backing")
  endif()
  classix_replace(
    "void InterfaceLib_AddPt(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_AddPt(InterfaceLib::Globals* globals, MachineState* state)
{
    	if (state->r4 == 0)
    		throw std::invalid_argument("AddPt requires a destination point");
	InterfaceLib::Point* point =
    		globals->allocator.ToPointer<InterfaceLib::Point>(state->r4);
    	const InterfaceLib::Point source =
    		InterfaceLib::Point::FromWord(state->r3);
	point->h = static_cast<int16_t>(
    		static_cast<int32_t>(point->h) + static_cast<int16_t>(source.h));
	point->v = static_cast<int16_t>(
    		static_cast<int32_t>(point->v) + static_cast<int16_t>(source.v));
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_SetPt(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetPt(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("SetPt requires a point");
	InterfaceLib::Point* point =
		globals->allocator.ToPointer<InterfaceLib::Point>(state->r3);
	point->h = static_cast<int16_t>(state->r4);
	point->v = static_cast<int16_t>(state->r5);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "SetPt requires a point")
    message(FATAL_ERROR "Could not patch Classix SetPt")
  endif()
  classix_replace(
    "void InterfaceLib_OpenPoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_OpenPoly(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	if (ClassixPolySave(port) != 0 ||
			(port.IsColor() ? port.color.rgnSave.Get() : port.gray.rgnSave.Get()) != 0)
		throw std::runtime_error("OpenPoly cannot nest polygon recording");
	auto* record = globals->allocator.Allocate(
		"QuickDraw polygon", sizeof(ClassixPolygonRecord));
	std::memset(record, 0, sizeof(ClassixPolygonRecord));
	reinterpret_cast<ClassixPolygonRecord*>(record)->size.Set(
		sizeof(ClassixPolygonRecord));
	auto* handle = globals->allocator.Allocate<Common::UInt32>(
		"QuickDraw polygon handle");
	handle->Set(globals->allocator.ToIntPtr(record));
	const uint32_t handleAddress = globals->allocator.ToIntPtr(handle);
	ClassixSetPolySave(port, handleAddress);
	state->r3 = handleAddress;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "if (ClassixPolySave(port) != 0)\n\t\tthrow std::runtime_error(\"OpenPoly cannot nest polygon recording\");"
    "if (ClassixPolySave(port) != 0 ||\n\t\t\t(port.IsColor() ? port.color.rgnSave.Get() : port.gray.rgnSave.Get()) != 0)\n\t\tthrow std::runtime_error(\"OpenPoly cannot nest polygon recording\");"
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_ClosePoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ClosePoly(InterfaceLib::Globals* globals, MachineState*)
{
	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	ClassixSetPolySave(port, 0);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_FramePoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FramePoly(InterfaceLib::Globals* globals, MachineState* state)
{
    	ClassixDrawPolygon(globals, state->r3, false, state->lr);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  if(NOT classix_quickdraw_text MATCHES "Classix region recording does not support FramePoly")
    classix_replace(
      "ClassixDrawPolygon(globals, state->r3, false, state->lr);"
      [=[if (auto& port = globals->grafPorts.GetCurrentPort();
	    (port.IsColor() ? port.color.rgnSave.Get() : port.gray.rgnSave.Get()) != 0)
		throw std::runtime_error("Classix region recording does not support FramePoly");
	auto& port = globals->grafPorts.GetCurrentPort();
	if (!classix_region_pen_visible(port)) return;
	ClassixDrawPolygon(globals, state->r3, false, state->lr);]=]
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "Classix region recording does not support FramePoly")
    message(FATAL_ERROR "Could not guard Classix region polygon recording")
  endif()
  classix_replace(
    "void InterfaceLib_PaintPoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PaintPoly(InterfaceLib::Globals* globals, MachineState* state)
{
    	ClassixDrawPolygon(globals, state->r3, true, state->lr);
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "void InterfaceLib_KillPoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_KillPoly(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t handleAddress = state->r3;
	auto* polygon = ClassixGetPolygonRecord(globals, handleAddress, state->lr);
	auto* handle =
		globals->allocator.ToPointer<Common::UInt32>(handleAddress);
	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	if (ClassixPolySave(port) == handleAddress)
		ClassixSetPolySave(port, 0);
	const uint32_t recordAddress = handle->Get();
	globals->allocator.Deallocate(
		globals->allocator.ToPointer<uint8_t>(recordAddress));
	globals->allocator.Deallocate(handle);
	(void)polygon;
}]=]
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace(
    "#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"kernel/classix_sound.h\""
    classix_quickdraw_text "${classix_quickdraw_text}")
  foreach(classix_bitmap_copy IN ITEMS CopyBits CopyMask)
    classix_replace(
      "void InterfaceLib_${classix_bitmap_copy}(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
      "void InterfaceLib_${classix_bitmap_copy}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_service_window_vbl(globals, state);\n"
      classix_quickdraw_text "${classix_quickdraw_text}")
  endforeach()
  if(NOT classix_quickdraw_text MATCHES "classix_publish_window_pixels\\(globals\\)")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_screen_pixels.h\""
      classix_quickdraw_text "${classix_quickdraw_text}")
    classix_replace(
      "void InterfaceLib_ShowCursor(InterfaceLib::Globals* globals, MachineState* state)\n{"
      "void InterfaceLib_ShowCursor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_publish_window_pixels(globals);"
      classix_quickdraw_text "${classix_quickdraw_text}")
  endif()
  if(NOT classix_quickdraw_text MATCHES "classix_publish_window_pixels\\(globals\\)")
    message(FATAL_ERROR "Could not connect Classix screen pixel publication")
  endif()
  foreach(classix_pixpat_shape IN ITEMS FrameOval FrameRoundRect FramePoly PaintPoly)
    classix_replace(
      "void InterfaceLib_${classix_pixpat_shape}(InterfaceLib::Globals* globals, MachineState* state)\n{"
      "void InterfaceLib_${classix_pixpat_shape}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_require_pixpat_shape_support(globals, true);"
      classix_quickdraw_text "${classix_quickdraw_text}")
  endforeach()
  classix_replace(
    "void InterfaceLib_ErasePoly(InterfaceLib::Globals* globals, MachineState* state)\n{"
    "void InterfaceLib_ErasePoly(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_require_pixpat_shape_support(globals, false);"
    classix_quickdraw_text "${classix_quickdraw_text}")
  classix_replace( "trace && *trace)" "trace && *trace && *trace != '0')"
    classix_quickdraw_text "${classix_quickdraw_text}" 3)
  file(WRITE ${classix_quickdraw_cpp} "${classix_quickdraw_text}")
