# ClassixInterfaceToolboxWindows patches; included in Classix execution order.
  set(classix_windows_cpp "${classix_compat_dir}/InterfaceLib/MacWindows.cpp")
  file(READ ${classix_windows_cpp} classix_windows_text)
  foreach(classix_flag_helper ClassixSetWindowHilited ClassixSetWindowVisible)
    if(NOT classix_windows_text MATCHES "${classix_flag_helper} received an invalid window")
      string(REGEX REPLACE
        "(void ${classix_flag_helper}\\(InterfaceLib::Globals\\* globals,\n\t\t\tuint32_t windowAddress, bool [a-z]+\\)\n\t\\{\n)"
        "\\1\t\tif (!windowAddress || !globals->allocator.IsGuestMemoryAccessible(windowAddress, sizeof(ClassixWindowRecord)))\n\t\t\tthrow std::invalid_argument(\"${classix_flag_helper} received an invalid window\");\n"
        classix_windows_text "${classix_windows_text}")
      if(NOT classix_windows_text MATCHES "${classix_flag_helper} received an invalid window")
        message(FATAL_ERROR "Could not validate ${classix_flag_helper}")
      endif()
    endif()
  endforeach()
  # Normalize the guard before matching either the stub or the implemented body.
  # Older generated files may have the guard attached to either form.
  classix_replace(
    "\tif (!state->r3 || !globals->allocator.IsGuestMemoryAccessible(state->r3, sizeof(ClassixWindowRecord)))\n\t\tthrow std::invalid_argument(\"SelectWindow received an invalid window\");\n"
    ""
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    [=[	// we don't need the point in state->r4
	InterfaceLib::Rect& dragBounds = *globals->allocator.ToPointer<InterfaceLib::Rect>(state->r5);
	
	globals->ipc().PerformAction<void>(IPCMessage::DragWindow, windowKey, dragBounds);]=]
    [=[	InterfaceLib::Point start{};
	start.h = static_cast<int16_t>(state->r4);
	start.v = static_cast<int16_t>(state->r4 >> 16);
	const InterfaceLib::Rect& dragBounds =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r5);
	globals->ipc().PerformAction<void>(IPCMessage::DragWindow, windowKey, dragBounds, start);]=]
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "IPCMessage::DragWindow, windowKey, dragBounds, start")
    message(FATAL_ERROR "Could not forward the Classic drag start point")
  endif()
  classix_replace(
    "void InterfaceLib_GetWMgrPort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetWMgrPort(InterfaceLib::Globals* globals, MachineState* state)
{
	if (!state->r3 || !globals->allocator.IsGuestMemoryAccessible(state->r3, sizeof(Common::UInt32)))
		throw std::invalid_argument("GetWMgrPort requires a valid output pointer");
	if (!globals->quickdrawGlobalsAddress)
		throw std::runtime_error("GetWMgrPort requires initialized QuickDraw");
	if (!globals->windowManagerPortAddress) {
		UGrafPort& previous = globals->grafPorts.GetCurrentPort();
		auto* port = static_cast<Common::Allocator&>(globals->allocator)
			.Allocate<UGrafPort>("Window Manager port");
		MachineState openState{};
		openState.r3 = globals->allocator.ToIntPtr(port);
		try {
			InterfaceLib_OpenPort(globals, &openState);
		} catch (...) {
			globals->grafPorts.DestroyGrafPort(*port);
			globals->allocator.Deallocate(port);
			throw;
		}
		globals->grafPorts.SetCurrentPort(previous);
		globals->windowManagerPortAddress = globals->allocator.ToIntPtr(port);
	}
	globals->allocator.ToPointer<Common::UInt32>(state->r3)->Set(
		globals->windowManagerPortAddress);
}]=]
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "GetWMgrPort requires a valid output pointer")
    message(FATAL_ERROR "Could not patch Classix GetWMgrPort")
  endif()
  classix_replace(
    "void InterfaceLib_GetWRefCon(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetWRefCon(InterfaceLib::Globals* globals, MachineState* state)
{
	auto entry = globals->windowRefCons.find(state->r3);
	state->r3 = entry == globals->windowRefCons.end() ? 0 : entry->second;
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_SetWRefCon(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetWRefCon(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->windowRefCons[state->r3] = state->r4;
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->ipc().PerformAction<void>(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind);"
    "globals->windowRefCons[portAddress] = state->r10;\n\tglobals->ipc().PerformAction<void>(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind);"
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind, static_cast<uint16_t>(window->procID));"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind);"
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind, static_cast<uint16_t>(state->r7));"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind, static_cast<uint16_t>(window->procID));"
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind, static_cast<uint16_t>(window->procID));\n\tclassix_recompute_window_visibility(globals);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind, static_cast<uint16_t>(state->r7));"
    "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind, static_cast<uint16_t>(state->r7));\n\tclassix_recompute_window_visibility(globals);"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "createBehind, static_cast<uint16_t>\\(window->procID\\)" OR
     NOT classix_windows_text MATCHES "createBehind, static_cast<uint16_t>\\(state->r7\\)")
    message(FATAL_ERROR "Could not forward Classix window definition IDs")
  endif()
  classix_replace(
    "bool visible = window->visible;"
    "bool visible = window->visible;\n\tClassixSetWindowVisible(globals, portAddress, visible);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "bool visible = state->r6 != 0;"
    "bool visible = state->r6 != 0;\n\tClassixSetWindowVisible(globals, portAddress, visible);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_SelectWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SelectWindow(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);
	const bool wasVisible = globals->allocator.ToPointer<uint8_t>(
		state->r3)[sizeof(InterfaceLib::UGrafPort) + sizeof(Common::SInt16)] != 0;
    	ClassixSetWindowVisible(globals, state->r3, true);
    	ClassixSetWindowHilited(globals, state->r3, true);
	globals->grafPorts.SetCurrentPort(port);
	globals->ipc().PerformAction<void>(IPCMessage::SetWindowVisibility, state->r3, true, true);
	classix_service_window_vbl(globals, state);
	classix_recompute_window_visibility(globals);
	if (!wasVisible) classix_invalidate_window_content(globals, state->r3);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_SelectWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
    "void InterfaceLib_SelectWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tif (!state->r3 || !globals->allocator.IsGuestMemoryAccessible(state->r3, sizeof(ClassixWindowRecord)))\n\t\tthrow std::invalid_argument(\"SelectWindow received an invalid window\");\n"
    classix_windows_text "${classix_windows_text}")
  if(classix_windows_text MATCHES "The grow-box decoration does not affect")
    classix_replace(
      [=[    	// The grow-box decoration does not affect the window's content update.
    	(void)globals;
    	(void)state;]=]
      "	classix_draw_grow_icon(globals, state->r3);"
      classix_windows_text "${classix_windows_text}")
  endif()
  classix_replace(
    "void InterfaceLib_DrawGrowIcon(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DrawGrowIcon(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_draw_grow_icon(globals, state->r3);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_SendBehind(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SendBehind(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->ipc().PerformAction<void>(IPCMessage::SendBehind, state->r3, state->r4);
	classix_recompute_window_visibility(globals);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->grafPorts.DestroyGrafPort(port);"
    [=[globals->pixPatPens.erase(windowKey);
	globals->pixPatBackgrounds.erase(windowKey);
	globals->penPatterns.erase(windowKey);
	globals->windowRefCons.erase(windowKey);
	auto regionAllocations = globals->windowRegionAllocations.find(windowKey);
	if (regionAllocations != globals->windowRegionAllocations.end())
	{
		for (uint32_t address : regionAllocations->second)
			globals->allocator.Deallocate(
				globals->allocator.ToPointer<void>(address));
		globals->windowRegionAllocations.erase(regionAllocations);
	}
	globals->grafPorts.DestroyGrafPort(port);]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->allocator.Deallocate(&port);"
    "globals->allocator.Deallocate(&port);\n\tclassix_recompute_window_visibility(globals);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->allocator.Deallocate(&port);\n\tclassix_recompute_window_visibility(globals);"
    "globals->allocator.Deallocate(&port);\n\tclassix_recompute_window_visibility(globals, true);"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "windowInvalidations.erase\\(windowKey\\)")
    classix_replace(
      "\tglobals->penPatterns.erase(windowKey);"
      "\tglobals->windowInvalidations.erase(windowKey);\n\tglobals->penPatterns.erase(windowKey);"
      classix_windows_text "${classix_windows_text}")
  endif()
  classix_replace(
    "void InterfaceLib_HideWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HideWindow(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixSetWindowVisible(globals, state->r3, false);
	globals->ipc().PerformAction<void>(IPCMessage::SetWindowVisibility, state->r3, false, false);
	classix_recompute_window_visibility(globals);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "IPCMessage::SetWindowVisibility, state->r3, false, false);\n\tclassix_recompute_window_visibility(globals);"
    "IPCMessage::SetWindowVisibility, state->r3, false, false);\n\tclassix_recompute_window_visibility(globals, true);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_SetWTitle(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetWTitle(InterfaceLib::Globals* globals, MachineState* state)
{
	const std::string title = PascalStringToCPPString(
		globals->allocator.ToPointer<const char>(state->r4));
	globals->ipc().PerformAction<void>(
		IPCMessage::SetWindowTitle, state->r3, title);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_SizeWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SizeWindow(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);
	InterfaceLib::Rect bounds = port.color.portRect;
	bounds.right = static_cast<int16_t>(bounds.left + static_cast<int16_t>(state->r4));
	bounds.bottom = static_cast<int16_t>(bounds.top + static_cast<int16_t>(state->r5));
	globals->grafPorts.ResizeColorGrafPort(port, bounds);
	const IOSurfaceID surfaceId = globals->grafPorts.SurfaceOfGrafPort(port);
	globals->ipc().PerformAction<void>(IPCMessage::ResizeWindow, state->r3, surfaceId, bounds);
	classix_recompute_window_visibility(globals, true, state->r6 ? 0 : state->r3);
	if (state->r6 && globals->allocator.ToPointer<ClassixWindowRecord>(state->r3)->visible)
		classix_invalidate_window_content(globals, state->r3);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_BeginUpdate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tUGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);\n\tglobals->grafPorts.BeginUpdate(port);\n}"
    [=[void InterfaceLib_BeginUpdate(InterfaceLib::Globals* globals, MachineState* state)
{
	uint32_t key = state->r3;
	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(key);
	globals->grafPorts.BeginUpdate(port);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_EndUpdate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tuint32_t key = state->r3;\n\tUGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(key);\n\tCGRect dirtyRect = globals->grafPorts.EndUpdate(port);\n\tglobals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, dirtyRect);\n}"
    [=[void InterfaceLib_EndUpdate(InterfaceLib::Globals* globals, MachineState* state)
{
	uint32_t key = state->r3;
	UGrafPort& port = *globals->allocator.ToPointer<UGrafPort>(key);
	CGRect dirtyRect = globals->grafPorts.EndUpdate(port);
	globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, dirtyRect);
}]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->grafPorts.BeginUpdate(port);"
    "ClassixSetWindowUpdateRegion(globals, key, true);\n\tglobals->grafPorts.BeginUpdate(port);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "ClassixSetWindowUpdateRegion(globals, key, true);\n\tglobals->grafPorts.BeginUpdate(port);"
    [=[CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (!context)
		throw std::runtime_error("BeginUpdate requires a graphics context");
	const CGFloat height = CGBitmapContextGetHeight(context);
	std::vector<CGRect> visible;
	const auto pending = globals->windowInvalidations.find(key);
	if (pending != globals->windowInvalidations.end()) {
		for (const ClassixInvalidRect& rect : pending->second.rectangles)
			visible.push_back(CGRectMake(rect.left, height - rect.bottom,
				rect.right - rect.left, rect.bottom - rect.top));
	} else
		visible.push_back(CGRectMake(0, 0, CGBitmapContextGetWidth(context), height));
	globals->grafPorts.BeginUpdate(port, visible);
	ClassixSetWindowUpdateRegion(globals, key, true);]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    [=[	CGRect visible = CGRectMake(0, 0, CGBitmapContextGetWidth(context), height);
	const auto pending = globals->windowInvalidations.find(key);
	if (pending != globals->windowInvalidations.end()) {
		const ClassixInvalidRect& rect = pending->second;
		visible = CGRectMake(rect.left, height - rect.bottom,
			rect.right - rect.left, rect.bottom - rect.top);
	}]=]
    [=[	std::vector<CGRect> visible;
	const auto pending = globals->windowInvalidations.find(key);
	if (pending != globals->windowInvalidations.end()) {
		for (const ClassixInvalidRect& rect : pending->second.rectangles)
			visible.push_back(CGRectMake(rect.left, height - rect.bottom,
				rect.right - rect.left, rect.bottom - rect.top));
	} else
		visible.push_back(CGRectMake(0, 0, CGBitmapContextGetWidth(context), height));]=]
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "grafPorts.BeginUpdate\\(port, visible\\)")
    message(FATAL_ERROR "Could not clip Classix window updates")
  endif()
  if(NOT classix_windows_text MATCHES "IPCMessage::ClearWindowUpdates")
    classix_replace(
      "globals->grafPorts.BeginUpdate(port, visible);\n\tClassixSetWindowUpdateRegion(globals, key, true);"
      "globals->grafPorts.BeginUpdate(port, visible);\n\tglobals->ipc().PerformAction<void>(IPCMessage::ClearWindowUpdates, key);\n\tClassixSetWindowUpdateRegion(globals, key, true);"
      classix_windows_text "${classix_windows_text}")
    if(NOT classix_windows_text MATCHES "IPCMessage::ClearWindowUpdates")
      message(FATAL_ERROR "Could not clear Classix window update events")
    endif()
  endif()
  classix_replace(
    "CGRect dirtyRect = globals->grafPorts.EndUpdate(port);"
    "CGRect dirtyRect = globals->grafPorts.EndUpdate(port);\n\tClassixSetWindowUpdateRegion(globals, key, false);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"kernel/classix_sound.h\""
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "void InterfaceLib_BeginUpdate(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
    "void InterfaceLib_BeginUpdate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_service_window_vbl(globals, state);\n"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, dirtyRect);\n}"
    "globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, key, dirtyRect);\n\tclassix_service_window_vbl(globals, state);\n}"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "classix_service_window_vbl" OR
     NOT classix_quickdraw_text MATCHES "classix_service_window_vbl")
    message(FATAL_ERROR "Could not patch Classix window VBL servicing")
  endif()
  classix_prepend_once(classix_windows_text "${classix_windows_text}" "#include \"kernel/classix_window_def.h\"\n")
  if(NOT classix_windows_text MATCHES "classix_set_window_title\\(globals, state->r3, title\\)")
    classix_replace(
      "IPCMessage::SetWindowTitle, state->r3, title);"
      "IPCMessage::SetWindowTitle, state->r3, title);\n\tclassix_set_window_title(globals, state->r3, title);\n\tclassix_draw_window_def(globals, state->r3);"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_init_aux_windows\\(globals\\)")
    classix_replace(
      "classix_init_desktop_pattern(globals);"
      "classix_init_desktop_pattern(globals);\n\tclassix_init_aux_windows(globals);"
      classix_windows_text "${classix_windows_text}")
  endif()
  classix_replace(
    "globals->ipc().PerformAction<void>(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind"
    "classix_register_window_def(globals, portAddress, window->procID, window->goAwayFlag != 0, visible);\n\tglobals->ipc().PerformAction<void>(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "globals->ipc().PerformAction<void>(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind"
    "classix_register_window_def(globals, portAddress, static_cast<uint16_t>(state->r7), state->r9 != 0, visible);\n\tglobals->ipc().PerformAction<void>(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, cppTitle, createBehind"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "classix_set_window_title\\(globals, portAddress, title\\)")
    classix_replace(
      "classix_register_window_def(globals, portAddress, window->procID"
      "classix_set_window_title(globals, portAddress, title);\n\tclassix_register_window_def(globals, portAddress, window->procID"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_set_window_title\\(globals, portAddress, cppTitle\\)")
    classix_replace(
      "classix_register_window_def(globals, portAddress, static_cast<uint16_t>(state->r7)"
      "classix_set_window_title(globals, portAddress, cppTitle);\n\tclassix_register_window_def(globals, portAddress, static_cast<uint16_t>(state->r7)"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_draw_window_def\\(globals, portAddress\\)")
    string(REGEX REPLACE
      "(IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, (title|cppTitle), createBehind, static_cast<uint16_t>\\((window->procID|state->r7)\\)\\);)\n"
      "\\1\n\tclassix_draw_window_def(globals, portAddress);\n"
      classix_windows_text "${classix_windows_text}")
  endif()
  string(REGEX MATCHALL "classix_draw_window_def\\(globals, portAddress\\)"
    classix_window_definition_draws "${classix_windows_text}")
  list(LENGTH classix_window_definition_draws classix_window_definition_draw_count)
  if(NOT classix_window_definition_draw_count EQUAL 2)
    message(FATAL_ERROR
      "Could not connect both Classix window-definition draw paths: found ${classix_window_definition_draw_count}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_apply_window_resource_color\\(globals, portAddress, resourceId\\)")
    classix_replace(
      "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind, static_cast<uint16_t>(window->procID));\n\tclassix_draw_window_def(globals, portAddress);"
      "IPCMessage::CreateWindow, portAddress, surfaceId, rect, visible, title, createBehind, static_cast<uint16_t>(window->procID));\n\tclassix_apply_window_resource_color(globals, portAddress, resourceId);\n\tclassix_draw_window_def(globals, portAddress);"
      classix_windows_text "${classix_windows_text}")
  endif()
  classix_replace(
    "IPCMessage::ResizeWindow, state->r3, surfaceId, bounds);"
    "IPCMessage::ResizeWindow, state->r3, surfaceId, bounds);\n\tclassix_draw_window_def(globals, state->r3);"
    classix_windows_text "${classix_windows_text}")
  classix_replace(
    "ClassixSetWindowHilited(globals, state->r3, state->r4 != 0);"
    "ClassixSetWindowHilited(globals, state->r3, state->r4 != 0);\n\tclassix_hilite_window_def(globals, state->r3, state->r4 != 0);"
    classix_windows_text "${classix_windows_text}")
  classix_replace( "globals->windowRefCons.erase(windowKey);"
    "globals->windowRefCons.erase(windowKey);\n\tglobals->windowDefinitions.erase(windowKey);"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "windowProcIDs.erase\\(windowKey\\)")
    classix_replace(
      "globals->windowDefinitions.erase(windowKey);"
      "globals->windowDefinitions.erase(windowKey);\n\tglobals->windowProcIDs.erase(windowKey);"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_dispose_dialog_controls\\(globals, windowKey\\)")
    classix_prepend_once(classix_windows_text "${classix_windows_text}"
      "#include <cstdint>\nnamespace InterfaceLib { struct Globals; }\nvoid classix_dispose_dialog_controls(InterfaceLib::Globals*, uint32_t);\n")
    classix_replace(
      "globals->windowProcIDs.erase(windowKey);"
      "globals->windowProcIDs.erase(windowKey);\n\tclassix_dispose_dialog_controls(globals, windowKey);"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_dispose_aux_window\\(globals, windowKey\\)")
    classix_replace(
      "globals->windowProcIDs.erase(windowKey);"
      "globals->windowProcIDs.erase(windowKey);\n\tclassix_dispose_aux_window(globals, windowKey);"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_dispose_window_title\\(globals, windowKey\\)")
    classix_replace(
      "classix_dispose_aux_window(globals, windowKey);"
      "classix_dispose_aux_window(globals, windowKey);\n\tclassix_dispose_window_title(globals, windowKey);"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "ClassixWindowRefConAddress")
    classix_replace(
      "void InterfaceLib_GetNewCWindow(InterfaceLib::Globals* globals, MachineState* state)"
      [=[namespace {
uint32_t ClassixWindowRefConAddress(uint32_t window)
{
	constexpr uint32_t refConOffset = offsetof(ClassixWindowRecord, refCon);
	if (window == 0 || window > UINT32_MAX - refConOffset)
		throw std::invalid_argument("invalid WindowRecord address");
	return window + refConOffset;
}

void ClassixSetWindowRefCon(InterfaceLib::Globals* globals, uint32_t window, uint32_t value)
{
	Common::UInt32 refCon;
	refCon.Set(value);
	const uint32_t address = ClassixWindowRefConAddress(window);
	if (!globals->allocator.IsGuestMemoryAccessible(address, sizeof(refCon)))
		throw std::invalid_argument("inaccessible WindowRecord refCon");
	std::memcpy(globals->allocator.ToPointer<void>(address), &refCon, sizeof(refCon));
}
}

void InterfaceLib_GetNewCWindow(InterfaceLib::Globals* globals, MachineState* state)]=]
      classix_windows_text "${classix_windows_text}")
  endif()
  classix_replace(
    [=[	auto entry = globals->windowRefCons.find(state->r3);
	state->r3 = entry == globals->windowRefCons.end() ? 0 : entry->second;]=]
    [=[	Common::UInt32 refCon;
	if (!globals->allocator.ReadGuestMemory(ClassixWindowRefConAddress(state->r3),
			&refCon, sizeof(refCon)))
		throw std::invalid_argument("inaccessible WindowRecord refCon");
	state->r3 = refCon.Get();]=]
    classix_windows_text "${classix_windows_text}")
  classix_replace( "globals->windowRefCons[state->r3] = state->r4;"
    "ClassixSetWindowRefCon(globals, state->r3, state->r4);"
    classix_windows_text "${classix_windows_text}")
  classix_replace( "globals->windowRefCons[portAddress] = state->r10;"
    "ClassixSetWindowRefCon(globals, portAddress, state->r10);"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "ClassixSetWindowRefCon\\(globals, portAddress, window->refCon.Get\\(\\)\\)")
    classix_replace(
      "bool visible = window->visible;"
      "ClassixSetWindowRefCon(globals, portAddress, window->refCon.Get());\n\tbool visible = window->visible;"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "ClassixWindowRefConAddress" OR
     NOT classix_windows_text MATCHES "ClassixSetWindowRefCon\\(globals, portAddress, window->refCon.Get\\(\\)\\)" OR
     NOT classix_windows_text MATCHES "ReadGuestMemory\\(ClassixWindowRefConAddress\\(state->r3\\)" OR
     classix_windows_text MATCHES "ClassixWindowRefConAddress\\(globals," OR
     classix_windows_text MATCHES "windowRefCons.find" OR
     classix_windows_text MATCHES "windowRefCons\\[")
    message(FATAL_ERROR "Could not synchronize Classix WindowRecord refCon")
  endif()
  if(NOT classix_windows_text MATCHES "classix_register_window_def\\(globals, portAddress, window->procID" OR
     NOT classix_windows_text MATCHES "classix_register_window_def\\(globals, portAddress, static_cast" OR
     NOT classix_windows_text MATCHES "windowDefinitions.erase\\(windowKey\\)")
    message(FATAL_ERROR "Could not connect Classix WDEF window lifecycle")
  endif()
  classix_replace(
    "const InterfaceLib::Palette* palette, const std::string& title)\n\t{\n\t\tauto* port = classix_allocate_window_record(globals->allocator, rect, title);"
    "const InterfaceLib::Palette* palette, const std::string& title, size_t extra = 0)\n\t{\n\t\tauto* port = classix_allocate_window_record(globals->allocator, rect, title, extra);"
    classix_windows_text "${classix_windows_text}")
  if(NOT classix_windows_text MATCHES "classix_allocate_dialog_port")
    classix_replace(
      "void InterfaceLib_GetNewCWindow(InterfaceLib::Globals* globals, MachineState* state)"
      "InterfaceLib::UGrafPort* classix_allocate_dialog_port(InterfaceLib::Globals* globals, const InterfaceLib::Rect& rect, const std::string& title)\n{\n\treturn ClassixAllocateWindowPort(globals, rect, nullptr, title, 20);\n}\n\nvoid InterfaceLib_GetNewCWindow(InterfaceLib::Globals* globals, MachineState* state)"
      classix_windows_text "${classix_windows_text}")
  endif()
  if(NOT classix_windows_text MATCHES "classix_allocate_dialog_port" OR
     NOT classix_windows_text MATCHES "title, extra\\)")
    message(FATAL_ERROR "Could not allocate Classix dialog records")
  endif()
  # Honor the System 7 positioning word that follows a WIND resource's title.
  if(NOT classix_windows_text MATCHES "classix_auto_position")
    classix_replace( "#include \"kernel/classix_window_record.h\""
      "#include \"kernel/classix_window_record.h\"\n#include \"kernel/classix_dialog.h\"\n#include \"macho/classic.h\""
      classix_windows_text "${classix_windows_text}")
    classix_replace( "\tconst InterfaceLib::Rect& rect = window->windowRect;"
      "\tInterfaceLib::Rect rect = window->windowRect;\n\tif (ResourceEntry* raw = globals->resources().GetRawResource(\"WIND\", resourceId))\n\t\tclassix_auto_position(globals, rect, classic_resource_position(std::span<const uint8_t>(raw->begin(), raw->end()), 18), static_cast<int16_t>(window->procID));"
      classix_windows_text "${classix_windows_text}")
    if(NOT classix_windows_text MATCHES "classix_auto_position\\(globals, rect" OR
       NOT classix_windows_text MATCHES "macho/classic.h")
      message(FATAL_ERROR "Could not add Classix WIND auto-positioning")
    endif()
    if(NOT classix_windows_text MATCHES "ClassixFitInitialWindow\\(rect, static_cast<uint16_t>\\(window->procID\\)\\)")
      classix_replace(
        [=[		classix_auto_position(globals, rect, classic_resource_position(std::span<const uint8_t>(raw->begin(), raw->end()), 18), static_cast<int16_t>(window->procID));]=]
        [=[		classix_auto_position(globals, rect, classic_resource_position(std::span<const uint8_t>(raw->begin(), raw->end()), 18), static_cast<int16_t>(window->procID));
	ClassixFitInitialWindow(rect, static_cast<uint16_t>(window->procID));]=]
        classix_windows_text "${classix_windows_text}")
    endif()
  endif()
  classix_replace( "IPCMessage::SetWindowVisibility, state->r3, true);"
    "IPCMessage::SetWindowVisibility, state->r3, true, true);"
    classix_windows_text "${classix_windows_text}")
  classix_replace( "IPCMessage::SetWindowVisibility, state->r3, false);"
    "IPCMessage::SetWindowVisibility, state->r3, false, false);"
    classix_windows_text "${classix_windows_text}")
  file(WRITE ${classix_windows_cpp} "${classix_windows_text}")
  file(READ "${classix_interface_header}" classix_cport_globals)
  if(NOT classix_cport_globals MATCHES "pixPatPens")
    classix_replace(
      "\t\tstd::unordered_map<uint32_t, Pattern> penPatterns;"
      "\t\tstd::unordered_map<uint32_t, Pattern> penPatterns;\n\t\tstd::unordered_map<uint32_t, uint32_t> pixPatPens;\n\t\tstd::unordered_map<uint32_t, uint32_t> pixPatBackgrounds;"
      classix_cport_globals "${classix_cport_globals}")
    if(NOT classix_cport_globals MATCHES "pixPatBackgrounds")
      message(FATAL_ERROR "Could not add Classix PixPat port tracking")
    endif()
    file(WRITE "${classix_interface_header}" "${classix_cport_globals}")
  endif()
  if(NOT classix_cport_globals MATCHES "colorPortAllocations")
    classix_replace(
      "\t\tstd::unordered_map<uint32_t, Pattern> penPatterns;"
      "\t\tstd::unordered_map<uint32_t, Pattern> penPatterns;\n\t\tstd::unordered_map<uint32_t, std::vector<uint32_t>> colorPortAllocations;"
      classix_cport_globals "${classix_cport_globals}")
    file(WRITE "${classix_interface_header}" "${classix_cport_globals}")
  endif()
  if(NOT classix_cport_globals MATCHES "grayPortAllocations")
    classix_replace(
      "\t\tstd::unordered_map<uint32_t, std::vector<uint32_t>> colorPortAllocations;"
      "\t\tstd::unordered_map<uint32_t, std::vector<uint32_t>> colorPortAllocations;\n\t\tstd::unordered_map<uint32_t, std::vector<uint32_t>> grayPortAllocations;"
      classix_cport_globals "${classix_cport_globals}")
    if(NOT classix_cport_globals MATCHES "grayPortAllocations")
      message(FATAL_ERROR "Could not add Classix gray port allocation tracking")
    endif()
    file(WRITE "${classix_interface_header}" "${classix_cport_globals}")
  endif()
  file(READ "${classix_graf_port_header}" classix_cport_header)
  if(NOT classix_cport_header MATCHES "InitializeScreenColorGrafPort")
    classix_replace(
      "const InterfaceLib::Palette* palette = nullptr);"
      "const InterfaceLib::Palette* palette = nullptr, bool screenBacked = false);"
      classix_cport_header "${classix_cport_header}")
    classix_replace(
      "void InitializeScreenGrayGrafPort(InterfaceLib::UGrafPort& port);"
      "void InitializeScreenGrayGrafPort(InterfaceLib::UGrafPort& port);\n\t\tvoid InitializeScreenColorGrafPort(InterfaceLib::UGrafPort& port, const InterfaceLib::Rect& bounds);"
      classix_cport_header "${classix_cport_header}")
  endif()
  if(NOT classix_cport_header MATCHES "SetQuickDrawGlobals")
    classix_replace(
      "\t\tuint32_t screenPortAddress = 0;"
      "\t\tuint32_t screenPortAddress = 0;\n\t\tuint32_t quickdrawGlobalsAddress = 0;"
      classix_cport_header "${classix_cport_header}")
    classix_replace(
      "\t\tvoid SetCurrentPort(InterfaceLib::UGrafPort& port);"
      "\t\tvoid SetQuickDrawGlobals(uint32_t address);\n\t\tvoid SetCurrentPort(InterfaceLib::UGrafPort& port);"
      classix_cport_header "${classix_cport_header}")
  endif()
  file(WRITE "${classix_graf_port_header}" "${classix_cport_header}")
  file(READ "${classix_graf_port_cpp}" classix_cport_manager)
  if(NOT classix_cport_manager MATCHES "void GrafPortManager::InitializeScreenColorGrafPort")
    classix_replace(
      "void GrafPortManager::InitializeColorGrafPort(InterfaceLib::UGrafPort &uPort, const InterfaceLib::Rect& bounds, const InterfaceLib::Palette* palette)"
      "void GrafPortManager::InitializeColorGrafPort(InterfaceLib::UGrafPort &uPort, const InterfaceLib::Rect& bounds, const InterfaceLib::Palette* palette, bool screenBacked)"
      classix_cport_manager "${classix_cport_manager}")
    classix_replace(
      "GrafPortData& portData = ports.emplace(std::make_pair(address, GrafPortData(&uPort, &support))).first->second;"
      "IOSurfaceRef surface = screenBacked ? ports.at(screenPortAddress).surface : nullptr;\n\t\tGrafPortData& portData = ports.emplace(std::make_pair(address, GrafPortData(&uPort, &support, surface))).first->second;"
      classix_cport_manager "${classix_cport_manager}")
    classix_replace(
      "\tbool GrafPortManager::IsScreenGrayGrafPort(UGrafPort& port)"
      [=[	void GrafPortManager::InitializeScreenColorGrafPort(UGrafPort& port, const Rect& bounds)
	{
		GetScreenPort();
		const uint32_t address = allocator.ToIntPtr(&port);
		if (ports.find(address) != ports.end())
			throw std::invalid_argument("OpenCPort received an already open port");
		std::memset(&port.color, 0, sizeof(port.color));
		InitializeColorGrafPort(port, bounds, nullptr, true);
	}

	bool GrafPortManager::IsScreenGrayGrafPort(UGrafPort& port)]=]
      classix_cport_manager "${classix_cport_manager}")
    classix_replace(
      "\t\t\tif (port.IsColor())\n\t\t\t\tallocator.Deallocate(iter->second.support);"
      "\t\t\tif (port.IsColor()) {\n\t\t\t\tif (iter->second.sharedScreenSurface) {\n\t\t\t\t\tallocator.Deallocate(iter->second.support->palette);\n\t\t\t\t\tallocator.Deallocate(iter->second.support->colorTable);\n\t\t\t\t}\n\t\t\t\tallocator.Deallocate(iter->second.support);\n\t\t\t}"
      classix_cport_manager "${classix_cport_manager}")
  endif()
  if(NOT classix_cport_manager MATCHES "void GrafPortManager::SetQuickDrawGlobals")
    classix_replace(
      "\tvoid GrafPortManager::SetCurrentPort(UGrafPort &port)"
      "\tvoid GrafPortManager::SetQuickDrawGlobals(uint32_t address)\n\t{\n\t\tquickdrawGlobalsAddress = address;\n\t}\n\n\tvoid GrafPortManager::SetCurrentPort(UGrafPort &port)"
      classix_cport_manager "${classix_cport_manager}")
    classix_replace(
      "\t\tcurrentPort = &iter->second;\n\t}"
      "\t\tcurrentPort = &iter->second;\n\t\tif (quickdrawGlobalsAddress)\n\t\t\tallocator.ToPointer<QDGlobals>(quickdrawGlobalsAddress)->thePort = address;\n\t}"
      classix_cport_manager "${classix_cport_manager}")
    classix_replace(
      "\t\t\tif (currentPort == &iter->second)\n\t\t\t\tcurrentPort = screenPortAddress != address ? &ports.at(screenPortAddress) : nullptr;"
      "\t\t\tif (currentPort == &iter->second) {\n\t\t\t\tcurrentPort = screenPortAddress != address ? &ports.at(screenPortAddress) : nullptr;\n\t\t\t\tif (quickdrawGlobalsAddress)\n\t\t\t\t\tallocator.ToPointer<QDGlobals>(quickdrawGlobalsAddress)->thePort = currentPort ? allocator.ToIntPtr(currentPort->port) : 0;\n\t\t\t}"
      classix_cport_manager "${classix_cport_manager}")
  endif()
  if(NOT classix_cport_manager MATCHES "OpenCPort overlaps a registered port")
    classix_replace(
      "\t\tif (ports.find(address) != ports.end())\n\t\t\tthrow std::invalid_argument(\"OpenCPort received an already open port\");"
      [=[		for (const auto& entry : ports) {
			const uint64_t existing = entry.first;
			if (static_cast<uint64_t>(address) < existing + sizeof(UGrafPort) &&
					existing < static_cast<uint64_t>(address) + sizeof(CGrafPort))
				throw std::invalid_argument("OpenCPort overlaps a registered port");
		}]=]
      classix_cport_manager "${classix_cport_manager}")
  endif()
  if(NOT classix_cport_manager MATCHES "OpenPort overlaps a registered port")
    classix_replace(
      "\t\tif (ports.find(address) != ports.end())\n\t\t\tthrow std::invalid_argument(\"OpenPort received an already open port\");"
      [=[		for (const auto& entry : ports) {
			const uint64_t existing = entry.first;
			if (static_cast<uint64_t>(address) < existing + sizeof(UGrafPort) &&
					existing < static_cast<uint64_t>(address) + sizeof(GrafPort))
				throw std::invalid_argument("OpenPort overlaps a registered port");
		}]=]
      classix_cport_manager "${classix_cport_manager}")
  endif()
  if(NOT classix_cport_manager MATCHES "screenBacked \\? ports.at" OR
     NOT classix_cport_manager MATCHES "void GrafPortManager::InitializeScreenColorGrafPort" OR
     NOT classix_cport_manager MATCHES "OpenCPort overlaps a registered port" OR
     NOT classix_cport_manager MATCHES "OpenPort overlaps a registered port" OR
     NOT classix_cport_manager MATCHES "QDGlobals>\\(quickdrawGlobalsAddress\\)->thePort = address")
    message(FATAL_ERROR "Could not patch Classix color screen ports")
  endif()
  file(WRITE "${classix_graf_port_cpp}" "${classix_cport_manager}")
  file(READ "${classix_quickdraw_cpp}" classix_cport_quickdraw)
  if(NOT classix_cport_quickdraw MATCHES "classix_open_cport\\(")
    classix_replace(
      "void InterfaceLib_OpenCPort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      [=[void classix_open_cport(InterfaceLib::Globals*, uint32_t);
void classix_close_cport(InterfaceLib::Globals*, uint32_t);

void InterfaceLib_OpenCPort(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_open_cport(globals, state->r3);
	struct Guard {
		InterfaceLib::Globals* globals;
		uint32_t address;
		bool committed = false;
		~Guard() { if (!committed) classix_close_cport(globals, address); }
	} guard{globals, state->r3};
	auto& port = *globals->allocator.ToPointer<UGrafPort>(state->r3);
	const IOSurfaceID surface = globals->grafPorts.SurfaceOfGrafPort(port);
	if (!globals->ipc().PerformAction<bool>(IPCMessage::RegisterScreenPort, state->r3, surface))
		throw std::runtime_error("OpenCPort could not register its screen surface");
	globals->grafPorts.SetCurrentPort(port);
	guard.committed = true;
}]=]
      classix_cport_quickdraw "${classix_cport_quickdraw}")
    classix_replace(
      "void InterfaceLib_CloseCPort(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      [=[void classix_close_cport(InterfaceLib::Globals*, uint32_t);

void InterfaceLib_CloseCPort(InterfaceLib::Globals* globals, MachineState* state)
{
	if (!globals->colorPortAllocations.count(state->r3))
		throw std::invalid_argument("CloseCPort requires an open color port");
	globals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, state->r3);
	classix_close_cport(globals, state->r3);
}]=]
      classix_cport_quickdraw "${classix_cport_quickdraw}")
    classix_replace(
      "isGuestGWorldPixMap\n\t\t\t\t? offsetof(InterfaceLib::BitMap, bounds)"
      "(isGuestGWorldPixMap || pixMapDetails->GetAllocationName() == \"OpenCPort PixMap\")\n\t\t\t\t? offsetof(InterfaceLib::BitMap, bounds)"
      classix_cport_quickdraw "${classix_cport_quickdraw}" 2)
    file(WRITE "${classix_quickdraw_cpp}" "${classix_cport_quickdraw}")
    if(NOT classix_cport_quickdraw MATCHES "classix_open_port_regions\\(globals")
      classix_replace(
        "void InterfaceLib_OpenPort(InterfaceLib::Globals* globals, MachineState* state)\n{"
        [=[void classix_open_port_regions(InterfaceLib::Globals*, uint32_t);
void classix_close_port_regions(InterfaceLib::Globals*, uint32_t);

void InterfaceLib_OpenPort(InterfaceLib::Globals* globals, MachineState* state)
{]=]
        classix_cport_quickdraw "${classix_cport_quickdraw}")
      classix_replace(
        "\tglobals->grafPorts.InitializeScreenGrayGrafPort(port);\n\tport.gray.portBits = globals->screenBits;"
        [=[	globals->grafPorts.InitializeScreenGrayGrafPort(port);
	struct Guard {
		InterfaceLib::Globals* globals;
		UGrafPort& port;
		uint32_t address;
		bool registered = false;
		bool committed = false;
		~Guard() {
			if (committed) return;
			if (registered)
				globals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, address);
			globals->grafPorts.DestroyGrafPort(port);
			if (globals->grayPortAllocations.count(address))
				classix_close_port_regions(globals, address);
		}
	} guard{globals, port, state->r3};
	classix_open_port_regions(globals, state->r3);
	port.gray.portBits = globals->screenBits;]=]
        classix_cport_quickdraw "${classix_cport_quickdraw}")
      classix_replace(
        "\t\tglobals->grafPorts.DestroyGrafPort(port);\n\t\tthrow std::runtime_error(\"OpenPort could not register its screen surface\");\n\t}\n\tglobals->grafPorts.SetCurrentPort(port);"
        "\t\tthrow std::runtime_error(\"OpenPort could not register its screen surface\");\n\t}\n\tguard.registered = true;\n\tglobals->grafPorts.SetCurrentPort(port);\n\tguard.committed = true;"
        classix_cport_quickdraw "${classix_cport_quickdraw}")
      classix_replace(
        "\t\tglobals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, state->r3);\n\t\tglobals->grafPorts.DestroyGrafPort(port);\n\t}\n}\n\nvoid InterfaceLib_CloseRgn"
        "\t\tglobals->ipc().PerformAction<void>(IPCMessage::UnregisterScreenPort, state->r3);\n\t\tglobals->grafPorts.DestroyGrafPort(port);\n\t\tif (globals->grayPortAllocations.count(state->r3))\n\t\t\tclassix_close_port_regions(globals, state->r3);\n\t}\n}\n\nvoid InterfaceLib_CloseRgn"
        classix_cport_quickdraw "${classix_cport_quickdraw}")
      # ClosePort precedes OpenPort in Quickdraw.cpp.
      classix_replace(
        "void InterfaceLib_ClosePort(InterfaceLib::Globals* globals, MachineState* state)\n{"
        "void classix_close_port_regions(InterfaceLib::Globals*, uint32_t);\n\nvoid InterfaceLib_ClosePort(InterfaceLib::Globals* globals, MachineState* state)\n{"
        classix_cport_quickdraw "${classix_cport_quickdraw}")
    endif()
    if(NOT classix_cport_quickdraw MATCHES "classix_open_port_regions\\(globals" OR
       NOT classix_cport_quickdraw MATCHES "classix_close_port_regions\\(globals, state->r3\\)" OR
       NOT classix_cport_quickdraw MATCHES "guard.registered = true")
      message(FATAL_ERROR "Could not patch Classix gray port regions")
    endif()
    file(WRITE "${classix_quickdraw_cpp}" "${classix_cport_quickdraw}")
  endif()
  if(NOT classix_cport_quickdraw MATCHES "ClosePort cannot close an OpenCPort")
    classix_replace(
      "\tif (globals->grafPorts.IsScreenGrayGrafPort(port)) {\n\t\tif (const char* trace"
      "\tif (globals->colorPortAllocations.count(state->r3))\n\t\tthrow std::invalid_argument(\"ClosePort cannot close an OpenCPort\");\n\tif (globals->grafPorts.IsScreenGrayGrafPort(port)) {\n\t\tif (const char* trace"
      classix_cport_quickdraw "${classix_cport_quickdraw}")
  endif()
  if(NOT classix_cport_quickdraw MATCHES "grafPorts.SetClipRects\\(")
    classix_replace(
      "\tglobals->grafPorts.SetClipRect(port, clip);\n}"
      [=[	const uint32_t clipHandle = port.IsColor()
		? port.color.clipRgn.Get() : port.gray.clipRgn.Get();
	if (!clipHandle)
		throw std::invalid_argument("ClipRect requires a port clip region");
	classic_region::Region requested;
	if (rect.left < rect.right && rect.top < rect.bottom) {
		const classic_region::Band band{
			rect.top, rect.bottom, {{rect.left, rect.right}}};
		std::string error;
		if (!classic_region::make_region(
				std::span<const classic_region::Band>(&band, 1), requested, &error))
			throw std::runtime_error("ClipRect could not construct its rectangle: " + error);
	}
	classix_write_region(globals, clipHandle, requested);
	const uint32_t visibleHandle = port.IsColor()
		? port.color.visRgn.Get() : port.gray.visRgn.Get();
	globals->grafPorts.SetClipRects(
		port, classix_region_rects(requested, CGBitmapContextGetHeight(context)),
		visibleHandle
			? classix_region_rects(classix_read_region(globals, visibleHandle),
				CGBitmapContextGetHeight(context))
			: std::vector<CGRect>{},
		visibleHandle != 0);
}]=]
      classix_cport_quickdraw "${classix_cport_quickdraw}")
  endif()
  classix_replace(
    "\tconst auto currentClip = classix_read_region(globals, clipHandle);\n"
    ""
    classix_cport_quickdraw "${classix_cport_quickdraw}")
  classix_replace(
    [=[	classic_region::Region clipped;
	std::string error;
	if (!classic_region::intersect(currentClip, requested, clipped, &error))
		throw std::runtime_error("ClipRect could not intersect its region: " + error);
	classix_write_region(globals, clipHandle, clipped);]=]
    "\tclassix_write_region(globals, clipHandle, requested);"
    classix_cport_quickdraw "${classix_cport_quickdraw}")
  classix_replace(
    "port, classix_region_rects(clipped, CGBitmapContextGetHeight(context))"
    "port, classix_region_rects(requested, CGBitmapContextGetHeight(context))"
    classix_cport_quickdraw "${classix_cport_quickdraw}")
  if(classix_cport_quickdraw MATCHES "ClipRect could not intersect its region" OR
     NOT classix_cport_quickdraw MATCHES "classix_write_region\\(globals, clipHandle, requested\\)")
    message(FATAL_ERROR "Could not correct Classix ClipRect replacement semantics")
  endif()
  if(NOT classix_cport_quickdraw MATCHES "grafPorts.SetQuickDrawGlobals")
    classix_replace(
      "\tglobals->quickdrawGlobalsAddress = state->r3 - sizeof(QDGlobals) + sizeof(UInt32);\n\tQDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(globals->quickdrawGlobalsAddress);"
      "\tglobals->quickdrawGlobalsAddress = state->r3 - sizeof(QDGlobals) + sizeof(UInt32);\n\tglobals->grafPorts.SetQuickDrawGlobals(globals->quickdrawGlobalsAddress);\n\tQDGlobals* qd = globals->allocator.ToPointer<QDGlobals>(globals->quickdrawGlobalsAddress);"
      classix_cport_quickdraw "${classix_cport_quickdraw}")
  endif()
  if(NOT classix_cport_quickdraw MATCHES "classix_open_cport\\(globals" OR
     NOT classix_cport_quickdraw MATCHES "CloseCPort requires an open color port" OR
     NOT classix_cport_quickdraw MATCHES "OpenCPort PixMap" OR
     NOT classix_cport_quickdraw MATCHES "ClosePort cannot close an OpenCPort" OR
     NOT classix_cport_quickdraw MATCHES "grafPorts.SetClipRects\\(" OR
     NOT classix_cport_quickdraw MATCHES "grafPorts.SetQuickDrawGlobals")
    message(FATAL_ERROR "Could not patch Classix OpenCPort and CloseCPort")
  endif()
  file(WRITE "${classix_quickdraw_cpp}" "${classix_cport_quickdraw}")
  # SetOrigin changes the port coordinate system, not the underlying surface.
  file(READ "${classix_graf_port_header}" classix_origin_header)
  if(NOT classix_origin_header MATCHES "OffsetOrigin\\(")
    classix_replace(
      "void SetClipRect(InterfaceLib::UGrafPort& port, CGRect clip);"
      "void SetClipRect(InterfaceLib::UGrafPort& port, CGRect clip);\n\t\tvoid OffsetOrigin(InterfaceLib::UGrafPort& port, int dh, int dv);\n\t\tvoid GetOriginOffset(InterfaceLib::UGrafPort& port, int& h, int& v);"
      classix_origin_header "${classix_origin_header}")
  endif()
  if(NOT classix_origin_header MATCHES "SurfaceRect\\(")
    classix_replace(
      "void GetOriginOffset(InterfaceLib::UGrafPort& port, int& h, int& v);"
      "void GetOriginOffset(InterfaceLib::UGrafPort& port, int& h, int& v);\n\t\tCGRect SurfaceRect(InterfaceLib::UGrafPort& port, CGRect rect);\n\t\tCGRect UserRect(InterfaceLib::UGrafPort& port, CGRect rect);"
      classix_origin_header "${classix_origin_header}")
  endif()
  if(NOT classix_origin_header MATCHES "GetSurfaceOffset\\(")
    classix_replace(
      "void GetOriginOffset(InterfaceLib::UGrafPort& port, int& h, int& v);"
      "void GetOriginOffset(InterfaceLib::UGrafPort& port, int& h, int& v);\n\t\tvoid GetSurfaceOffset(InterfaceLib::UGrafPort& port, int& h, int& v);"
      classix_origin_header "${classix_origin_header}")
  endif()
  if(NOT classix_origin_header MATCHES "SetClipRects\\(")
    classix_replace(
      "void SetClipRect(InterfaceLib::UGrafPort& port, CGRect clip);"
      "void SetClipRect(InterfaceLib::UGrafPort& port, CGRect clip);\n\t\tvoid SetClipRects(InterfaceLib::UGrafPort& port, const std::vector<CGRect>& clip, const std::vector<CGRect>& visible, bool constrain_visible = true);"
      classix_origin_header "${classix_origin_header}")
  endif()
  file(WRITE "${classix_graf_port_header}" "${classix_origin_header}")
  file(READ "${classix_graf_port_cpp}" classix_origin_manager)
  if(NOT classix_origin_manager MATCHES "bool hasGuestClip = false")
    classix_replace(
      "std::vector<CGRect> updateVisible;"
      "std::vector<CGRect> updateVisible;\n\t\tbool hasGuestClip = false;\n\t\tbool hasVisibleClip = false;\n\t\tstd::vector<CGRect> guestClipRects;\n\t\tstd::vector<CGRect> visibleClipRects;"
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "void ApplyClip\\(\\)")
    classix_replace(
      "GrafPortData(InterfaceLib::UGrafPort* port, ColorGrafPortEverythingElse* support, IOSurfaceRef screenSurface = nullptr)"
      [=[void ApplyClip()
		{
			CGContextResetClip(drawingContext);
			auto apply = [this](const std::vector<CGRect>& rects) {
				if (rects.empty()) {
					CGContextClipToRect(drawingContext, CGRectZero);
					return;
				}
				CGContextBeginPath(drawingContext);
				CGContextAddRects(drawingContext, rects.data(), rects.size());
				CGContextClip(drawingContext);
			};
			if (hasGuestClip) apply(guestClipRects);
			if (hasVisibleClip) apply(visibleClipRects);
			if (updateClipActive) apply(updateVisible);
		}

		GrafPortData(InterfaceLib::UGrafPort* port, ColorGrafPortEverythingElse* support, IOSurfaceRef screenSurface = nullptr)]=]
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "void GrafPortManager::SetClipRects")
    classix_replace(
      [=[	void GrafPortManager::BeginUpdate(InterfaceLib::UGrafPort &port, const std::vector<CGRect>& visible)
	{
		const uint32_t key = allocator.ToIntPtr(&port);
		auto iter = ports.find(key);
		if (iter == ports.end())
			throw std::invalid_argument("BeginUpdate requires a registered port");
		GrafPortData& data = iter->second;
		if (data.updateClipActive)
			throw std::logic_error("BeginUpdate cannot be nested");
		data.updateVisible = visible;
		data.updateClipActive = true;
		CGContextBeginPath(data.drawingContext);
		if (!visible.empty())
			CGContextAddRects(data.drawingContext, visible.data(), visible.size());
		CGContextClip(data.drawingContext);
		updatedRegions[key] = CGRectNull;
	}

	void GrafPortManager::SetClipRect(InterfaceLib::UGrafPort &port, CGRect clip)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("ClipRect requires a registered port");
		GrafPortData& data = iter->second;
		CGContextResetClip(data.drawingContext);
		CGContextClipToRect(data.drawingContext, CGRectIsNull(clip) ? CGRectZero : clip);
		if (data.updateClipActive) {
			data.guestClip = clip;
			CGContextBeginPath(data.drawingContext);
			if (!data.updateVisible.empty())
				CGContextAddRects(data.drawingContext, data.updateVisible.data(), data.updateVisible.size());
			CGContextClip(data.drawingContext);
		}
	}]=]
      [=[	void GrafPortManager::BeginUpdate(InterfaceLib::UGrafPort &port, const std::vector<CGRect>& visible)
	{
		const uint32_t key = allocator.ToIntPtr(&port);
		auto iter = ports.find(key);
		if (iter == ports.end())
			throw std::invalid_argument("BeginUpdate requires a registered port");
		GrafPortData& data = iter->second;
		if (data.updateClipActive)
			throw std::logic_error("BeginUpdate cannot be nested");
		data.updateVisible = visible;
		data.updateClipActive = true;
		data.ApplyClip();
		updatedRegions[key] = CGRectNull;
	}

	void GrafPortManager::SetClipRect(InterfaceLib::UGrafPort &port, CGRect clip)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("ClipRect requires a registered port");
		GrafPortData& data = iter->second;
		data.guestClipRects.clear();
		if (!CGRectIsNull(clip) && !CGRectIsEmpty(clip))
			data.guestClipRects.push_back(clip);
		data.guestClip = clip;
		data.hasGuestClip = true;
		data.hasVisibleClip = false;
		data.visibleClipRects.clear();
		data.ApplyClip();
	}

	void GrafPortManager::SetClipRects(InterfaceLib::UGrafPort &port,
		const std::vector<CGRect>& clip, const std::vector<CGRect>& visible,
		bool constrain_visible)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("SetClipRects requires a registered port");
		GrafPortData& data = iter->second;
		data.guestClipRects = clip;
		data.visibleClipRects = visible;
		data.hasGuestClip = true;
		data.hasVisibleClip = constrain_visible;
		data.guestClip = CGRectNull;
		for (CGRect rect : clip)
			if (!CGRectIsNull(rect) && !CGRectIsEmpty(rect))
				data.guestClip = CGRectIsNull(data.guestClip)
					? rect : CGRectUnion(data.guestClip, rect);
		data.ApplyClip();
	}]=]
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "void GrafPortManager::OffsetOrigin")
    if(NOT classix_origin_manager MATCHES "bool hasGuestClip = false")
      classix_replace(
        "std::vector<CGRect> updateVisible;"
        "std::vector<CGRect> updateVisible;\n\t\tbool hasGuestClip = false;\n\t\tbool hasVisibleClip = false;\n\t\tstd::vector<CGRect> guestClipRects;\n\t\tstd::vector<CGRect> visibleClipRects;"
        classix_origin_manager "${classix_origin_manager}")
    endif()
    if(NOT classix_origin_manager MATCHES "void ApplyClip\\(\\)")
      classix_replace(
        "GrafPortData(InterfaceLib::UGrafPort* port, ColorGrafPortEverythingElse* support, IOSurfaceRef screenSurface = nullptr)"
        [=[void ApplyClip()
		{
			CGContextResetClip(drawingContext);
			auto apply = [this](const std::vector<CGRect>& rects) {
				if (rects.empty()) {
					CGContextClipToRect(drawingContext, CGRectZero);
					return;
				}
				CGContextBeginPath(drawingContext);
				CGContextAddRects(drawingContext, rects.data(), rects.size());
				CGContextClip(drawingContext);
			};
			if (hasGuestClip) apply(guestClipRects);
			if (hasVisibleClip) apply(visibleClipRects);
			if (updateClipActive) apply(updateVisible);
		}

		GrafPortData(InterfaceLib::UGrafPort* port, ColorGrafPortEverythingElse* support, IOSurfaceRef screenSurface = nullptr)]=]
        classix_origin_manager "${classix_origin_manager}")
    endif()
    classix_replace( "CGRect guestClip = CGRectNull;"
      "CGRect guestClip = CGRectNull;\n\t\tint originH = 0;\n\t\tint originV = 0;"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\t\t\t// text attributes"
      "\t\t\tguestClip = CGContextGetClipBoundingBox(drawingContext);\n\n\t\t\t// text attributes"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\t\t\tsharedScreenSurface = that.sharedScreenSurface;"
      "\t\t\tsharedScreenSurface = that.sharedScreenSurface;\n\t\t\tupdateClipActive = that.updateClipActive;\n\t\t\tupdateVisible = std::move(that.updateVisible);\n\t\t\tguestClip = that.guestClip;\n\t\t\toriginH = that.originH;\n\t\t\toriginV = that.originV;"
      classix_origin_manager "${classix_origin_manager}")
    if(NOT classix_origin_manager MATCHES "visibleClipRects = std::move")
      classix_replace(
        "\t\t\tguestClip = that.guestClip;"
        "\t\t\tguestClip = that.guestClip;\n\t\t\thasGuestClip = that.hasGuestClip;\n\t\t\thasVisibleClip = that.hasVisibleClip;\n\t\t\tguestClipRects = std::move(that.guestClipRects);\n\t\t\tvisibleClipRects = std::move(that.visibleClipRects);"
        classix_origin_manager "${classix_origin_manager}")
    endif()
    classix_replace( "\t\tdata.guestClip = CGContextGetClipBoundingBox(data.drawingContext);\n"
      "" classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\tbool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)\n\t{"
      [=[	void GrafPortManager::OffsetOrigin(InterfaceLib::UGrafPort &port, int dh, int dv)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("SetOrigin requires a registered port");
		GrafPortData& data = iter->second;
		CGContextTranslateCTM(data.drawingContext, -dh, dv);
		data.originH += dh;
		data.originV += dv;
		for (CGRect& visible : data.updateVisible)
			visible = CGRectOffset(visible, dh, -dv);
		data.ApplyClip();
	}

	void GrafPortManager::GetOriginOffset(InterfaceLib::UGrafPort &port, int& h, int& v)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("coordinate conversion requires a registered port");
		h = iter->second.originH;
		v = iter->second.originV;
	}

	bool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)
	{]=]
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\t\tCGContextFlush(ContextOfGrafPort(port));"
      "\t\tCGContextFlush(ContextOfGrafPort(port));\n\t\tregion = SurfaceRect(port, region);"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace( "\t\tport.portRect = bounds;\n\t\tport.polySave = 0;"
      "\t\tport.portRect = bounds;\n\t\tport.visRgn = 0;\n\t\tport.clipRgn = 0;\n\t\tport.polySave = 0;"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace( "\t\tport.portVersion = static_cast<int16_t>(0xc000);\n\t\tport.portRect = bounds;"
      "\t\tport.portVersion = static_cast<int16_t>(0xc000);\n\t\tport.portRect = bounds;\n\t\tport.visRgn = 0;\n\t\tport.clipRgn = 0;"
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "visibleClipRects = std::move")
    classix_replace(
      "\t\t\tguestClip = that.guestClip;"
      "\t\t\tguestClip = that.guestClip;\n\t\t\thasGuestClip = that.hasGuestClip;\n\t\t\thasVisibleClip = that.hasVisibleClip;\n\t\t\tguestClipRects = std::move(that.guestClipRects);\n\t\t\tvisibleClipRects = std::move(that.visibleClipRects);"
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "GrafPortManager::SurfaceRect")
    classix_replace(
      "\tbool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)\n\t{"
      [=[	CGRect GrafPortManager::SurfaceRect(InterfaceLib::UGrafPort &port, CGRect rect)
	{
		int h, v;
		GetOriginOffset(port, h, v);
		return CGRectOffset(rect, -h, v);
	}

	CGRect GrafPortManager::UserRect(InterfaceLib::UGrafPort &port, CGRect rect)
	{
		int h, v;
		GetOriginOffset(port, h, v);
		return CGRectOffset(rect, h, -v);
	}

	bool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)
	{]=]
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "int baseH = 0;")
    classix_replace(
      "\t\tint originV = 0;"
      "\t\tint originV = 0;\n\t\tint baseH = 0;\n\t\tint baseV = 0;"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\t\t\tguestClip = CGContextGetClipBoundingBox(drawingContext);"
      "\t\t\tbaseH = port->color.portRect.left.Get();\n\t\t\tbaseV = port->color.portRect.top.Get();\n\t\t\tCGContextTranslateCTM(drawingContext, -baseH, baseV);\n\t\t\tguestClip = CGContextGetClipBoundingBox(drawingContext);"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\t\t\toriginV = that.originV;"
      "\t\t\toriginV = that.originV;\n\t\t\tbaseH = that.baseH;\n\t\t\tbaseV = that.baseV;"
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\tCGRect GrafPortManager::SurfaceRect(InterfaceLib::UGrafPort &port, CGRect rect)"
      [=[	void GrafPortManager::GetSurfaceOffset(InterfaceLib::UGrafPort &port, int& h, int& v)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("surface conversion requires a registered port");
		h = iter->second.baseH + iter->second.originH;
		v = iter->second.baseV + iter->second.originV;
	}

	CGRect GrafPortManager::SurfaceRect(InterfaceLib::UGrafPort &port, CGRect rect)]=]
      classix_origin_manager "${classix_origin_manager}")
    classix_replace(
      "\t\tGetOriginOffset(port, h, v);\n\t\treturn CGRectOffset(rect,"
      "\t\tGetSurfaceOffset(port, h, v);\n\t\treturn CGRectOffset(rect,"
      classix_origin_manager "${classix_origin_manager}" 2)
  endif()
  classix_replace(
    "region = CGContextConvertRectToDeviceSpace(ContextOfGrafPort(port), region);"
    "region = SurfaceRect(port, region);"
    classix_origin_manager "${classix_origin_manager}")
  if(NOT classix_origin_manager MATCHES "InitializeColorGrafPort: screen port is not registered")
    classix_replace(
      "IOSurfaceRef surface = screenBacked ? ports.at(screenPortAddress).surface : nullptr;"
      "if (screenBacked && ports.find(screenPortAddress) == ports.end())\n\t\t\tthrow std::runtime_error(\"InitializeColorGrafPort: screen port is not registered\");\n\t\tIOSurfaceRef surface = screenBacked ? ports.at(screenPortAddress).surface : nullptr;"
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "InitializeScreenGrayGrafPort: screen port is not registered")
    classix_replace(
      "IOSurfaceRef surface = ports.at(screenPortAddress).surface;"
      "if (ports.find(screenPortAddress) == ports.end())\n\t\t\tthrow std::runtime_error(\"InitializeScreenGrayGrafPort: screen port is not registered\");\n\t\tIOSurfaceRef surface = ports.at(screenPortAddress).surface;"
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "DestroyGrafPort: screen port is not registered")
    classix_replace(
      "currentPort = screenPortAddress != address ? &ports.at(screenPortAddress) : nullptr;"
      "if (screenPortAddress != address && ports.find(screenPortAddress) == ports.end())\n\t\t\t\t\tthrow std::runtime_error(\"DestroyGrafPort: screen port is not registered\");\n\t\t\t\tcurrentPort = screenPortAddress != address ? &ports.at(screenPortAddress) : nullptr;"
      classix_origin_manager "${classix_origin_manager}")
  endif()
  if(NOT classix_origin_manager MATCHES "void GrafPortManager::OffsetOrigin" OR
     NOT classix_origin_manager MATCHES "region = SurfaceRect\\(port, region\\)" OR
     NOT classix_origin_manager MATCHES "data.guestClip = clip;")
    message(FATAL_ERROR "Could not patch Classix graphics-port origin handling")
  endif()
  if(NOT classix_origin_manager MATCHES "port.rgnSave = 0")
    classix_replace( "\t\tport.polySave = 0;"
      "\t\tport.rgnSave = 0;\n\t\tport.pnVis = 0;\n\t\tport.polySave = 0;"
      classix_origin_manager "${classix_origin_manager}" 2)
  endif()
  classix_replace(
    "\t\tport.pnVis = 0;\n\t\tport.polySave = 0;"
    "\t\tport.pnVis = 0;\n\t\tport.pnLoc.h = 0;\n\t\tport.pnLoc.v = 0;\n\t\tport.pnSize.h = 1;\n\t\tport.pnSize.v = 1;\n\t\tport.pnMode = 8;\n\t\tport.polySave = 0;"
    classix_origin_manager "${classix_origin_manager}" 2)
  if(NOT classix_origin_manager MATCHES "port.pnSize.h = 1")
    message(FATAL_ERROR "Could not initialize Classix graphics port pens")
  endif()
  if(NOT classix_origin_manager MATCHES "port.rgnSave = 0")
    message(FATAL_ERROR "Could not initialize Classix region recording state")
  endif()
  classix_replace(
    [=[				CGContextBeginPath(drawingContext);
				if (!rects.empty())
					CGContextAddRects(drawingContext, rects.data(), rects.size());
				CGContextClip(drawingContext);]=]
    [=[				if (rects.empty()) {
					CGContextClipToRect(drawingContext, CGRectZero);
					return;
				}
				CGContextBeginPath(drawingContext);
				CGContextAddRects(drawingContext, rects.data(), rects.size());
				CGContextClip(drawingContext);]=]
    classix_origin_manager "${classix_origin_manager}")
  if(NOT classix_origin_manager MATCHES "CGContextClipToRect\\(drawingContext, CGRectZero\\)")
    message(FATAL_ERROR "Could not patch Classix empty graphics-port clips")
  endif()
  file(WRITE "${classix_graf_port_cpp}" "${classix_origin_manager}")

  file(READ "${classix_compat_dir}/InterfaceLib/Quickdraw.cpp" classix_origin_quickdraw)
  if(NOT classix_origin_quickdraw MATCHES "classix_set_origin\\(")
    classix_replace(
      "void InterfaceLib_SetOrigin(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void classix_set_origin(InterfaceLib::Globals*, int16_t, int16_t);\n\nvoid InterfaceLib_SetOrigin(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_set_origin(globals, static_cast<int16_t>(state->r3), static_cast<int16_t>(state->r4));\n}"
      classix_origin_quickdraw "${classix_origin_quickdraw}")
    classix_replace( "originH = portRect.left.Get();"
      "originH = static_cast<int16_t>(portRect.left.Get() - originOffsetH);"
      classix_origin_quickdraw "${classix_origin_quickdraw}" 2)
    classix_replace( "originV = portRect.top.Get();"
      "originV = static_cast<int16_t>(portRect.top.Get() - originOffsetV);"
      classix_origin_quickdraw "${classix_origin_quickdraw}" 2)
    classix_replace(
      "\tint16_t originH = static_cast<int16_t>(\n\t\tpixelsBounds->left.Get() - portRect.left.Get());"
      "\tint originOffsetH, originOffsetV;\n\tglobals->grafPorts.GetOriginOffset(port, originOffsetH, originOffsetV);\n\tint16_t originH = static_cast<int16_t>(\n\t\tpixelsBounds->left.Get() - portRect.left.Get());"
      classix_origin_quickdraw "${classix_origin_quickdraw}" 2)
    classix_replace(
      "\tInterfaceLib::Point* point =\n\t\tglobals->allocator.ToPointer<InterfaceLib::Point>(state->r3);\n\tconst int16_t inputH = point->h;"
      "\toriginH = static_cast<int16_t>(originH - originOffsetH);\n\toriginV = static_cast<int16_t>(originV - originOffsetV);\n\tInterfaceLib::Point* point =\n\t\tglobals->allocator.ToPointer<InterfaceLib::Point>(state->r3);\n\tconst int16_t inputH = point->h;"
      classix_origin_quickdraw "${classix_origin_quickdraw}" 2)
    classix_replace(
      "\t\t\tCGContextDrawImage(context,\n\t\t\t\tCGRectMake(dh, -dv, CGImageGetWidth(image),"
      "\t\t\tint originH, originV;\n\t\t\tglobals->grafPorts.GetOriginOffset(port, originH, originV);\n\t\t\tCGContextDrawImage(context,\n\t\t\t\tCGRectMake(dh + originH, -dv - originV, CGImageGetWidth(image),"
      classix_origin_quickdraw "${classix_origin_quickdraw}")
    file(WRITE "${classix_compat_dir}/InterfaceLib/Quickdraw.cpp" "${classix_origin_quickdraw}")
  endif()
  if(NOT classix_origin_quickdraw MATCHES "classix_set_origin\\(globals" OR
     NOT classix_origin_quickdraw MATCHES "originH - originOffsetH" OR
     NOT classix_origin_quickdraw MATCHES "dh \\+ originH, -dv - originV")
    message(FATAL_ERROR "Could not patch Classix QuickDraw origin handling")
  endif()
  classix_replace(
    "\t\t\tglobals->grafPorts.GetOriginOffset(port, originH, originV);"
    "\t\t\tglobals->grafPorts.GetSurfaceOffset(port, originH, originV);"
    classix_origin_quickdraw "${classix_origin_quickdraw}")
  file(WRITE "${classix_compat_dir}/InterfaceLib/Quickdraw.cpp" "${classix_origin_quickdraw}")
  file(READ "${classix_windows_cpp}" classix_origin_windows)
  classix_replace(
    "visible.push_back(CGRectMake(0, 0, CGBitmapContextGetWidth(context), height));"
    "visible.push_back(globals->grafPorts.UserRect(port, CGRectMake(0, 0, CGBitmapContextGetWidth(context), height)));"
    classix_origin_windows "${classix_origin_windows}")
  classix_replace(
    "visible.push_back(CGContextConvertRectToUserSpace(context, CGRectMake(0, 0, CGBitmapContextGetWidth(context), height)));"
    "visible.push_back(globals->grafPorts.UserRect(port, CGRectMake(0, 0, CGBitmapContextGetWidth(context), height)));"
    classix_origin_windows "${classix_origin_windows}")
  file(WRITE "${classix_windows_cpp}" "${classix_origin_windows}")

  foreach(classix_origin_file IN ITEMS Quickdraw.cpp QuickdrawText.cpp TextEdit.cpp Unknown.cpp)
    set(classix_origin_path "${classix_compat_dir}/InterfaceLib/${classix_origin_file}")
    file(READ "${classix_origin_path}" classix_origin_text)
    foreach(classix_dirty_name IN ITEMS dirty destination cgRect drawingBounds)
      set(classix_dirty_source "SetDirtyRect, key, ${classix_dirty_name})")
      set(classix_dirty_patched
        "SetDirtyRect, key, globals->grafPorts.SurfaceRect(port, ${classix_dirty_name}))")
      string(FIND "${classix_origin_text}" "${classix_dirty_source}"
        classix_dirty_source_position)
      string(FIND "${classix_origin_text}" "${classix_dirty_patched}"
        classix_dirty_patched_position)
      if(NOT classix_dirty_source_position EQUAL -1 OR
         NOT classix_dirty_patched_position EQUAL -1)
        classix_replace("${classix_dirty_source}" "${classix_dirty_patched}"
          classix_origin_text "${classix_origin_text}" ALL)
      endif()
      set(classix_dirty_source
        "SetDirtyRect, key, CGContextConvertRectToDeviceSpace(globals->grafPorts.ContextOfGrafPort(port), ${classix_dirty_name}))")
      string(FIND "${classix_origin_text}" "${classix_dirty_source}"
        classix_dirty_source_position)
      if(NOT classix_dirty_source_position EQUAL -1 OR
         NOT classix_dirty_patched_position EQUAL -1)
        classix_replace("${classix_dirty_source}" "${classix_dirty_patched}"
          classix_origin_text "${classix_origin_text}" ALL)
      endif()
    endforeach()
    if(classix_origin_file STREQUAL "QuickdrawText.cpp")
      classix_replace( "SetDirtyRect, key, dirtyRect)"
        "SetDirtyRect, key, globals->grafPorts.SurfaceRect(port, dirtyRect))"
        classix_origin_text "${classix_origin_text}")
      classix_replace(
        "SetDirtyRect, key, CGContextConvertRectToDeviceSpace(globals->grafPorts.ContextOfGrafPort(port), dirtyRect))"
        "SetDirtyRect, key, globals->grafPorts.SurfaceRect(port, dirtyRect))"
        classix_origin_text "${classix_origin_text}")
    endif()
    if(classix_origin_file STREQUAL "Unknown.cpp")
      classix_replace( "UpdateRegion(*updatedPort, CGContextConvertRectToUserSpace(globals->grafPorts.ContextOfGrafPort(*updatedPort), update.dirtyRect))"
        "UpdateRegion(*updatedPort, update.dirtyRect)"
        classix_origin_text "${classix_origin_text}")
      classix_replace( "SetDirtyRect, update.portAddress, update.dirtyRect)"
        "SetDirtyRect, update.portAddress, globals->grafPorts.SurfaceRect(*updatedPort, update.dirtyRect))"
        classix_origin_text "${classix_origin_text}")
    endif()
    file(WRITE "${classix_origin_path}" "${classix_origin_text}")
  endforeach()

