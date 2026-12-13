# ClassixInterfaceBootstrap patches; included in Classix execution order.
# Classix InterfaceLib build, compatibility patches, and host UI integration.
  set(classix_compat_dir "${CMAKE_CURRENT_BINARY_DIR}/classix-compat")
  set(classix_ipc_header "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
  file(READ "${classix_ipc_header}" classix_ipc_header_text)
  set(classix_ipc_tail
    "\t\tMenuKey,\n\t\tCheckItem,\n\t\tMoveWindow,\n\t\tSetWindowVisibility,\n\t\tResizeWindow,\n\t\tGetWindowOrigin,\n\t\tSendBehind,\n\t\tSetWindowTitle,\n\t\tSetWindowDecoration,\n\t\tRegisterScreenPort,\n\t\tPrepareScreenPort,\n\t\tUnregisterScreenPort,\n\t\tInvalidateWindow,\n\t\tClearWindowUpdates,\n\t\tChooseColor,\n\t\tGetOrderedWindow,\n\t\tRedrawWindowFrame,\n\t\tSetDialogDefaultItem,\n\t\tDialogItemText,\n\t\tPostEvent,\n\t\tDialogTextEdit,\n\t\tChooseFile,\n\t\tGetKeyMap,\n\t\tChooseSaveFile,\n\t\tSetMenuBarHidden,\n\t\tChooseNativeFile,\n\t};")
  if(NOT classix_ipc_header_text MATCHES "ChooseNativeFile,")
    if(classix_ipc_header_text MATCHES "GetKeyMap,")
      classix_replace("\t\tDialogTextEdit,\n\t\tChooseFile,\n\t\tGetKeyMap,\n\t};"
        "\t\tDialogTextEdit,\n\t\tChooseFile,\n\t\tGetKeyMap,\n\t\tChooseSaveFile,\n\t\tSetMenuBarHidden,\n\t\tChooseNativeFile,\n\t};"
        classix_ipc_header_text "${classix_ipc_header_text}")
    else()
      classix_replace("\t\tMenuKey,\n\t\tCheckItem,\n\t};"
        "${classix_ipc_tail}"
        classix_ipc_header_text "${classix_ipc_header_text}")
    endif()
  endif()
  if(NOT classix_ipc_header_text MATCHES "SetGrowOutline,")
    classix_replace(
      "\t\tChooseNativeFile,\n\t};"
      "\t\tChooseNativeFile,\n\t\tSetGrowOutline,\n\t};"
      classix_ipc_header_text "${classix_ipc_header_text}")
  endif()
  if(NOT classix_ipc_header_text MATCHES "SetDesktopMode,")
    classix_replace(
      "\t\tSetGrowOutline,\n\t};"
      "\t\tSetGrowOutline,\n\t\tSetDesktopMode,\n\t};"
      classix_ipc_header_text "${classix_ipc_header_text}")
  endif()
  file(WRITE "${classix_ipc_header}" "${classix_ipc_header_text}")
  set(classix_host_application "${classix_SOURCE_DIR}/InterfaceLibHead/CXILApplication.mm")
  file(READ "${classix_host_application}" classix_host_application_text)
  if(NOT classix_host_application_text MATCHES "GetWindowOrigin")
    classix_replace(
      "\tIPC_INDEX(FindWindowByCoordinates) = @selector(findWindow),"
      "\tIPC_INDEX(FindWindowByCoordinates) = @selector(findWindow),\n\tIPC_INDEX(GetWindowOrigin) = @selector(getWindowOrigin),"
      classix_host_application_text "${classix_host_application_text}")
    classix_replace(
      "\n-(void)findFrontWindow\n"
      [=[
-(void)getWindowOrigin
{
	IPC_PARAM(key, uint32_t);
	[self expectDone];

	NSWindow* window = [windowDelegate windowForKey:key];
	bool hasWindow = window != nil;
	InterfaceLib::Point origin{};
	if (hasWindow)
	{
		NSRect contentRect = [window contentRectForFrameRect:window.frame];
		origin = [self xPointToClassicPoint:NSMakePoint(NSMinX(contentRect), NSMaxY(contentRect))];
	}

	channel->Write(hasWindow);
	channel->Write(origin);
	[self sendDone:_cmd];
}

-(void)findFrontWindow
]=]
      classix_host_application_text "${classix_host_application_text}")
  endif()
  if(NOT classix_host_application_text MATCHES "convertPointToScreen:theEvent.locationInWindow")
    classix_replace(
      "\tNSPoint globalCoordinates = [NSEvent mouseLocation];"
      [=[	NSPoint globalCoordinates = [NSEvent mouseLocation];
	if (theEvent.window != nil &&
		(theEvent.type == NSLeftMouseDown || theEvent.type == NSLeftMouseUp ||
		 theEvent.type == NSRightMouseDown || theEvent.type == NSRightMouseUp ||
		 theEvent.type == NSOtherMouseDown || theEvent.type == NSOtherMouseUp ||
		 theEvent.type == NSMouseMoved || theEvent.type == NSLeftMouseDragged ||
		 theEvent.type == NSRightMouseDragged || theEvent.type == NSOtherMouseDragged))
	{
		globalCoordinates =
			[theEvent.window convertPointToScreen:theEvent.locationInWindow];
	}
]=]
      classix_host_application_text "${classix_host_application_text}")
  endif()
  classix_replace(
    [=[		NSLog(@"CLASSIX native mouse event type=%ld host=(%.1f,%.1f) guest=(%d,%d)",
			static_cast<long>(theEvent.type), globalCoordinates.x, globalCoordinates.y,
			static_cast<int>(eventRecord.where.h), static_cast<int>(eventRecord.where.v));
]=]
    ""
    classix_host_application_text "${classix_host_application_text}")
  file(WRITE "${classix_host_application}" "${classix_host_application_text}")
  file(COPY ${classix_SOURCE_DIR}/InterfaceLib DESTINATION ${classix_compat_dir})
  set(classix_resource_types_cpp "${classix_compat_dir}/InterfaceLib/ResourceTypes.cpp")
  file(READ "${classix_resource_types_cpp}" classix_resource_types_text)
  classix_replace(
    "\t\tptr = newPtr;\n\t\t// align on 32 bits\n\t\tintptr_t remainder = reinterpret_cast<intptr_t>(ptr) % 4;\n\t\tif (remainder != 0)\n\t\t\tnewPtr += 4 - remainder;"
    "\t\t// DITL entries are padded to an even byte boundary.\n\t\tif (reinterpret_cast<uintptr_t>(newPtr) & 1)\n\t\t\t++newPtr;\n\t\tptr = newPtr;"
    classix_resource_types_text "${classix_resource_types_text}")
  classix_replace(
    "control.enabled = ptr[12] >> 7;"
    "control.enabled = (ptr[12] & 0x80) == 0;"
    classix_resource_types_text "${classix_resource_types_text}")
  if(NOT classix_resource_types_text MATCHES "control.enabled = \\(ptr\\[12\\] & 0x80\\) == 0;" OR
     NOT classix_resource_types_text MATCHES "DITL entries are padded to an even byte boundary")
    message(FATAL_ERROR "Could not patch Classix DITL enumeration")
  endif()
  file(WRITE "${classix_resource_types_cpp}" "${classix_resource_types_text}")
  set(classix_interface_lib_cpp "${classix_compat_dir}/InterfaceLib/InterfaceLib.cpp")
  file(READ "${classix_interface_lib_cpp}" classix_interface_lib_text)
  classix_replace(
    "#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"kernel/classix_sound.h\"\n#include \"kernel/classix_filesystem_client.h\"\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>"
    classix_interface_lib_text "${classix_interface_lib_text}")
  classix_replace(
    "SymbolType LibraryLookup(InterfaceLib::Globals* globals, const char* symbolName, void** result)\n{\n"
    [=[SymbolType LibraryLookup(InterfaceLib::Globals* globals, const char* symbolName, void** result)
{
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	if ((!trace || std::strcmp(trace, "0") != 0) && symbolName &&
		(std::strstr(symbolName, "Snd") || std::strstr(symbolName, "Sound") ||
		 std::strstr(symbolName, "Audio") || std::strstr(symbolName, "Channel") ||
		 std::strstr(symbolName, "Beep") || std::strstr(symbolName, "SPB")))
		std::fprintf(stderr, "Classix Sound: InterfaceLib import %s\n", symbolName);
]=]
    classix_interface_lib_text "${classix_interface_lib_text}")
  if(NOT classix_interface_lib_text MATCHES "Classix Sound: InterfaceLib import")
    message(FATAL_ERROR "Could not patch Classix Sound Manager import tracing")
  endif()
  classix_replace( "\"SetSysBeepVolume\"," "\"SetSysBeepVolume\",\n\t\"SetSoundVol\",\n\t\"GetSoundVol\","
    classix_interface_lib_text "${classix_interface_lib_text}")
  if(NOT classix_interface_lib_text MATCHES "\"SetSoundVol\"" OR
     NOT classix_interface_lib_text MATCHES "\"GetSoundVol\"")
    message(FATAL_ERROR "Could not add Classix SoundVol exports")
  endif()
  classix_replace(
    "return allocator->Allocate<InterfaceLib::Globals>(\"InterfaceLib globals\", *allocator, *managers);"
    "auto* globals = allocator->Allocate<InterfaceLib::Globals>(\"InterfaceLib globals\", *allocator, *managers);\n\tallocator->SetGuestCallbackPoll(globals, classix_poll_sound_callbacks);\n\treturn globals;"
    classix_interface_lib_text "${classix_interface_lib_text}")
  if(NOT classix_interface_lib_text MATCHES "SetGuestCallbackPoll\\(globals, classix_poll_sound_callbacks\\)")
    message(FATAL_ERROR "Could not register Classix guest sound callback poll")
  endif()
  classix_replace(
    "allocator->SetGuestCallbackPoll(globals, classix_poll_sound_callbacks);"
    "allocator->SetGuestCallbackPoll(globals, classix_poll_sound_callbacks);\n\tglobals->resources().SetForkWriter(classix_write_managed_fork);"
    classix_interface_lib_text "${classix_interface_lib_text}")
  classix_replace(
    "void LibraryUnload(InterfaceLib::Globals* context)\n{\n\tcontext->allocator.Deallocate(context);\n}"
    "void LibraryUnload(InterfaceLib::Globals* context)\n{\n\tcontext->allocator.SetGuestCallbackPoll(context, nullptr);\n\tclassix_release_mixed_mode_state(context);\n\tcontext->allocator.Deallocate(context);\n}"
    classix_interface_lib_text "${classix_interface_lib_text}")
  classix_replace(
    "context->allocator.SetGuestCallbackPoll(context, nullptr);"
    "context->allocator.SetGuestCallbackPoll(context, nullptr);\n\tcontext->resources().SetForkWriter(nullptr);"
    classix_interface_lib_text "${classix_interface_lib_text}")
  if(NOT classix_interface_lib_text MATCHES "classix_release_mixed_mode_state\\(context\\)")
    message(FATAL_ERROR "Could not patch Classix mixed-mode state cleanup")
  endif()
  if(NOT classix_interface_lib_text MATCHES "kernel/classix_color.h")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"kernel/classix_color.h\"\n#include \"InterfaceLib.h\""
      classix_interface_lib_text "${classix_interface_lib_text}")
  endif()
  if(NOT classix_interface_lib_text MATCHES "classix_release_color_manager\\(\\)")
    classix_replace(
      "\tclassix_release_mixed_mode_state(context);\n\tcontext->allocator.Deallocate(context);"
      "\tclassix_release_mixed_mode_state(context);\n\tclassix_release_color_manager();\n\tcontext->allocator.Deallocate(context);"
      classix_interface_lib_text "${classix_interface_lib_text}")
  endif()
  if(NOT classix_interface_lib_text MATCHES "classix_release_fragments\\(context\\)")
    classix_replace(
      "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_fragments.h\""
      classix_interface_lib_text "${classix_interface_lib_text}")
    classix_replace(
      "\tclassix_release_mixed_mode_state(context);"
      "\tclassix_release_fragments(context);\n\tclassix_release_mixed_mode_state(context);"
      classix_interface_lib_text "${classix_interface_lib_text}")
    if(NOT classix_interface_lib_text MATCHES "classix_release_fragments\\(context\\)")
      message(FATAL_ERROR "Could not patch Classix fragment cleanup")
    endif()
  endif()
  if(NOT classix_interface_lib_text MATCHES "classix_release_color_manager\\(\\)")
    message(FATAL_ERROR "Could not patch Classix ColorPicker helper cleanup")
  endif()
  if(NOT classix_interface_lib_text MATCHES "classix_quicktime_release\\(context\\)")
    classix_replace(
      "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\nextern \"C\" void classix_quicktime_release(InterfaceLib::Globals*);"
      classix_interface_lib_text "${classix_interface_lib_text}")
    classix_replace(
      "\tclassix_release_mixed_mode_state(context);"
      "\tclassix_quicktime_release(context);\n\tclassix_release_mixed_mode_state(context);"
      classix_interface_lib_text "${classix_interface_lib_text}")
    if(NOT classix_interface_lib_text MATCHES "classix_quicktime_release\\(context\\)")
      message(FATAL_ERROR "Could not patch Classix QuickTime cleanup")
    endif()
  endif()
  if(NOT classix_interface_lib_text MATCHES "classix_release_window_pixels\\(context\\)")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_screen_pixels.h\""
      classix_interface_lib_text "${classix_interface_lib_text}")
    classix_replace( "\tclassix_release_mixed_mode_state(context);"
      "\tclassix_release_window_pixels(context);\n\tclassix_release_mixed_mode_state(context);"
      classix_interface_lib_text "${classix_interface_lib_text}")
  endif()
  if(NOT classix_interface_lib_text MATCHES "classix_release_display_state\\(context\\)")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_display.h\""
      classix_interface_lib_text "${classix_interface_lib_text}")
    classix_replace( "\tclassix_release_window_pixels(context);"
      "\tclassix_release_window_pixels(context);\n\tclassix_release_display_state(context);"
      classix_interface_lib_text "${classix_interface_lib_text}")
    if(NOT classix_interface_lib_text MATCHES "classix_release_display_state\\(context\\)")
      message(FATAL_ERROR "Could not patch Classix display cleanup")
    endif()
  endif()
  file(WRITE "${classix_interface_lib_cpp}" "${classix_interface_lib_text}")
  set(classix_interface_gestalt_cpp "${classix_compat_dir}/InterfaceLib/Gestalt.cpp")
  file(READ "${classix_interface_gestalt_cpp}" classix_interface_gestalt_text)
  classix_replace(
    "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>"
    classix_interface_gestalt_text "${classix_interface_gestalt_text}")
  classix_replace(
    "void InterfaceLib_Gestalt(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
    [=[void InterfaceLib_Gestalt(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t selector = state->r3;
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	const bool traceGestalt = !trace || std::strcmp(trace, "0") != 0;
	if (classix_toolbox_gestalt(globals, state)) return;
]=]
    classix_interface_gestalt_text "${classix_interface_gestalt_text}")
  classix_replace(
    "if (globals->managers.Gestalt().GetValue(state->r3, result))"
    "if ((state->r3 == 0x736e6420 && (result = 0x1001, true)) ||\n\t\t\tglobals->managers.Gestalt().GetValue(state->r3, result))"
    classix_interface_gestalt_text "${classix_interface_gestalt_text}")
  classix_replace(
    "output = result;\n\t\tstate->r3 = 0;"
    "output = result;\n\t\tstate->r3 = 0;\n\t\tif (traceGestalt) std::fprintf(stderr, \"Classix Sound: Gestalt selector=0x%08x result=%d response=0x%08x\\n\", selector, state->r3, static_cast<uint32_t>(output));"
    classix_interface_gestalt_text "${classix_interface_gestalt_text}")
  classix_replace(
    "output = 0;\n\t\tstate->r3 = -5551;"
    "output = 0;\n\t\tstate->r3 = -5551;\n\t\tif (traceGestalt) std::fprintf(stderr, \"Classix Sound: Gestalt selector=0x%08x result=%d response=0\\n\", selector, state->r3);"
    classix_interface_gestalt_text "${classix_interface_gestalt_text}")
  if(NOT classix_interface_gestalt_text MATCHES "Classix Sound: Gestalt selector")
    message(FATAL_ERROR "Could not patch Sound Manager Gestalt tracing")
  endif()
  file(WRITE "${classix_interface_gestalt_cpp}" "${classix_interface_gestalt_text}")
  set(classix_sound_cpp "${classix_compat_dir}/InterfaceLib/Sound.cpp")
  file(READ "${classix_sound_cpp}" classix_sound_text)
  classix_replace( "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include \"kernel/classix_sound.h\""
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndNewChannel(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndNewChannel(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_new_channel(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndPlay(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndPlay(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_play(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndDoCommand(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndDoCommand(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_do_command(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndDoImmediate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndDoImmediate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_do_command(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndPlayDoubleBuffer(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndPlayDoubleBuffer(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_play_double_buffer(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndDisposeChannel(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndDisposeChannel(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_dispose_channel(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndChannelStatus(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndChannelStatus(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_channel_status(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndManagerStatus(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndManagerStatus(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_manager_status(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndControl(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndControl(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_control(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SndSoundManagerVersion(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_SndSoundManagerVersion(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_snd_version(globals, state);\n}"
    classix_sound_text "${classix_sound_text}")
  classix_replace(
    "void InterfaceLib_SysBeep(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tglobals->ipc().PerformAction<void>(IPCMessage::Beep);\n}"
    [=[void InterfaceLib_SysBeep(InterfaceLib::Globals* globals, MachineState* state)
{
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	if (!trace || std::strcmp(trace, "0") != 0)
		std::fprintf(stderr, "Classix Sound: SysBeep duration=%d\n",
			static_cast<int16_t>(state->r3));
	globals->ipc().PerformAction<void>(IPCMessage::Beep);
}]=]
    classix_sound_text "${classix_sound_text}")
  if(NOT classix_sound_text MATCHES "classix_snd_new_channel" OR
     NOT classix_sound_text MATCHES "classix_snd_play" OR
     NOT classix_sound_text MATCHES "classix_snd_play_double_buffer")
    message(FATAL_ERROR "Could not patch Classix Sound Manager entry points")
  endif()
  file(WRITE "${classix_sound_cpp}" "${classix_sound_text}")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixSoundFile.cmake")
  set(classix_memory_cpp "${classix_compat_dir}/InterfaceLib/MacMemory.cpp")
  file(READ "${classix_memory_cpp}" classix_memory_text)
  classix_replace(
    "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>"
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_HGetState(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_HGetState(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tstate->r3 = 0;\n}"
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_MemError(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_MemError(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tstate->r3 = 0;\n}"
    classix_memory_text "${classix_memory_text}")
  foreach(classix_handle_function HLock HUnlock HSetState)
    classix_replace(
      "void InterfaceLib_${classix_handle_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_handle_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t// Allocations are fixed and cannot move or purge.\n}"
      classix_memory_text "${classix_memory_text}")
  endforeach()
  classix_replace(
    "void InterfaceLib_NewPtr(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tvoid* ptr = globals->allocator.Allocate(\"Program Allocation\", state->r3);\n\tstate->r3 = globals->allocator.ToIntPtr(ptr);\n}"
    [=[void InterfaceLib_NewPtr(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t requestedSize = state->r3;
	void* pointer = globals->allocator.Allocate("Program Allocation", requestedSize);
	const uint32_t result = globals->allocator.ToIntPtr(pointer);
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	static unsigned traceCount = 0;
	const bool traceSoundPath = state->lr >= 0x00061e00 && state->lr < 0x00064000;
	if ((!trace || std::strcmp(trace, "0") != 0) && requestedSize <= 512 &&
			(traceCount < 128 || traceSoundPath)) {
		std::fprintf(stderr,
			"Classix Sound: NewPtr size=%u result=0x%08x lr=0x%08x\n",
			requestedSize, result, state->lr);
		++traceCount;
	}
	state->r3 = result;
}]=]
    classix_memory_text "${classix_memory_text}")
  if(NOT classix_memory_text MATCHES "InterfaceLib_HGetState" OR
     classix_memory_text MATCHES "InterfaceLib_HGetState\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tthrow PPCVM::NotImplementedException")
    message(FATAL_ERROR "Could not patch Classix nonmoving handle state support")
  endif()
  if(classix_memory_text MATCHES "InterfaceLib_MemError\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tthrow PPCVM::NotImplementedException")
    message(FATAL_ERROR "Could not patch Classix MemError support")
  endif()
  foreach(classix_handle_function HLock HUnlock HSetState)
    if(classix_memory_text MATCHES "InterfaceLib_${classix_handle_function}\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tthrow PPCVM::NotImplementedException")
      message(FATAL_ERROR "Could not patch Classix ${classix_handle_function} support")
    endif()
  endforeach()
  file(WRITE "${classix_memory_cpp}" "${classix_memory_text}")
  set(classix_midi_cpp "${classix_compat_dir}/InterfaceLib/MIDI.cpp")
  file(READ "${classix_midi_cpp}" classix_midi_text)
  classix_replace(
    "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>"
    classix_midi_text "${classix_midi_text}")
  foreach(classix_midi_function IN ITEMS MIDISignIn MIDISignOut MIDIAddPort MIDIRemovePort)
    classix_replace(
      "void InterfaceLib_${classix_midi_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_midi_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tconst char* trace = std::getenv(\"COCAINE_CLASSIX_TRACE_SOUND\");\n\tif (!trace || std::strcmp(trace, \"0\") != 0)\n\t\tstd::fprintf(stderr, \"Classix Sound: ${classix_midi_function} r3=0x%08x r4=0x%08x r5=0x%08x r6=0x%08x\\n\", state->r3, state->r4, state->r5, state->r6);\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      classix_midi_text "${classix_midi_text}")
  endforeach()
  if(NOT classix_midi_text MATCHES "Classix Sound: MIDISignIn" OR
     NOT classix_midi_text MATCHES "Classix Sound: MIDIAddPort" OR
     NOT classix_midi_text MATCHES "Classix Sound: MIDIRemovePort" OR
     NOT classix_midi_text MATCHES "Classix Sound: MIDISignOut")
    message(FATAL_ERROR "Could not patch Classix MIDI Manager tracing")
  endif()
  file(WRITE "${classix_midi_cpp}" "${classix_midi_text}")
