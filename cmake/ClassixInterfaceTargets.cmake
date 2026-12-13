# ClassixInterfaceTargets patches; included in Classix execution order.
  file(GLOB classix_interfacelib_sources CONFIGURE_DEPENDS
    ${classix_compat_dir}/InterfaceLib/*.cpp)
  add_library(classix-interfacelib MODULE
    ${classix_interfacelib_sources}
    ${classix_SOURCE_DIR}/ClassixCore/CFM/SymbolResolver.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/FourCharCode.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/FileMapping.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Libraries/NativeSymbolResolver.cpp
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/Gestalt.cpp
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/Managers.cpp
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ResourceManager.cpp
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ThreadManager.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/NativeCall.cpp)
  target_sources(classix-interfacelib PRIVATE
    ${CMAKE_SOURCE_DIR}/cmake/ClassixDesktop.mm
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_region.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_fragments.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_pef_validate.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_dialog.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_file_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_filesystem_client.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_quicktime.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_standard_file.cpp
    ${CMAKE_SOURCE_DIR}/src/audio/classic_sound.cpp
    ${CMAKE_SOURCE_DIR}/src/audio/classic_sound_file.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_apple_events.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_sound.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_window_def.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_window_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_scrollbar.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_cport.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_display.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_cicon.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_pixpat.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_pixpat_resource.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_copybits.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_color.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_munger.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_memory.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_os.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_quickdraw.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_text.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_lowmem.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_ui.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_menus.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_resources.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_appleevents.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_glue.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_toolbox_files.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_datetime.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_fixmath.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_origin.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_pict.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_screen_pixels.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_text_layout.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_bitmap_font.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_text_shim.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classic68k.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classic68k_sane.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classic68k_vbl.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classic68k_traps.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classic_region.cpp
    ${CMAKE_SOURCE_DIR}/src/macho/classic.cpp)
  target_include_directories(classix-interfacelib PRIVATE
    ${CMAKE_BINARY_DIR}
    ${CMAKE_SOURCE_DIR}/cmake
    ${CMAKE_SOURCE_DIR}/src
    ${classix_SOURCE_DIR}/ClassixCore
    ${classix_SOURCE_DIR}/ClassixCore/Common
    ${classix_SOURCE_DIR}/ClassixCore/CFM
    ${classix_SOURCE_DIR}/ClassixCore/Libraries
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment
    ${classix_SOURCE_DIR}/ClassixCore/PEF
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-interfacelib PRIVATE -fexceptions -frtti
    "SHELL:-include \"${CMAKE_SOURCE_DIR}/src/kernel/classix_text_shim.h\"")
  target_link_libraries(classix-interfacelib PRIVATE classix-mathlib classix-pef musashi classic-sound-input
    "-framework Cocoa" "-framework CoreFoundation" "-framework CoreGraphics" "-framework IOSurface"
    "-framework CoreText" "-framework ApplicationServices" "-framework AudioUnit" "-framework CoreAudio")
  set_target_properties(classix-interfacelib PROPERTIES
    PREFIX "" OUTPUT_NAME "ClassixInterfaceLib")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixStringConversions.cmake")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixStringCompare.cmake")
  find_program(classix_xcodebuild xcodebuild REQUIRED)
  set(classix_head_derived "${CMAKE_CURRENT_BINARY_DIR}/classix-xcode")
  set(classix_head_app
    "${classix_head_derived}/Build/Products/Release/InterfaceLibHead.app")
  add_library(classix-host-identity SHARED src/viewer/host_identity.mm src/macho/classic.cpp)
  target_include_directories(classix-host-identity PRIVATE src)
  target_link_libraries(classix-host-identity PRIVATE "-framework Cocoa" "-framework ApplicationServices")
  set_target_properties(classix-host-identity PROPERTIES OBJCXX_STANDARD 20)
  foreach(classix_common_definitions IN ITEMS
      "${classix_compat_dir}/InterfaceLib/CommonDefinitions.h"
      "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
    file(READ "${classix_common_definitions}" classix_common_definitions_text)
    classix_replace(
      "struct __attribute__((packed)) PixMap\n\t{\n\t\tvoid* baseAddr;"
      "struct __attribute__((packed)) PixMap\n\t{\n\t\tCommon::UInt32 baseAddr;"
      classix_common_definitions_text "${classix_common_definitions_text}")
    if(NOT classix_common_definitions_text MATCHES
        "struct __attribute__\\(\\(packed\\)\\) PixMap\n\t\\{\n\t\tCommon::UInt32 baseAddr;")
      message(FATAL_ERROR "Could not correct Classix PixMap guest pointer layout")
    endif()
    classix_replace(
      "\t\tInterfaceLib::Style txFace;\n\t\t\n\t\tCommon::SInt16 txMode;"
      "\t\tInterfaceLib::Style txFace;\n\t\tuint8_t txFacePadding;\n\t\t\n\t\tCommon::SInt16 txMode;"
      classix_common_definitions_text "${classix_common_definitions_text}")
    if(NOT classix_common_definitions_text MATCHES "txFacePadding")
      message(FATAL_ERROR "Could not correct Classix gray GrafPort alignment")
    endif()
    if(NOT classix_common_definitions_text MATCHES "DialogTextEdit,")
      message(FATAL_ERROR "Could not add Classix dialog editing IPC")
    endif()
    if(NOT classix_common_definitions_text MATCHES "DialogItemText,")
      message(FATAL_ERROR "Could not add Classix dialog text IPC")
    endif()
    if(NOT classix_common_definitions_text MATCHES "SetDialogDefaultItem")
      message(FATAL_ERROR "Could not add Classix dialog default item IPC")
    endif()
    if(NOT classix_common_definitions_text MATCHES "ClearWindowUpdates")
      message(FATAL_ERROR "Could not add Classix window update IPC")
    endif()
    if(NOT classix_common_definitions_text MATCHES "ChooseColor")
      message(FATAL_ERROR "Could not add Classix ColorPicker IPC")
    endif()
    file(WRITE "${classix_common_definitions}"
      "${classix_common_definitions_text}")
  endforeach()
  file(READ "${classix_graf_port_header}" classix_pixmap_header_text)
  if(NOT classix_pixmap_header_text MATCHES "IsSupportPixMap")
    classix_replace(
      "\t\tInterfaceLib::ColorTable* ColorTableOfGrafPort(InterfaceLib::UGrafPort& port);"
      "\t\tInterfaceLib::ColorTable* ColorTableOfGrafPort(InterfaceLib::UGrafPort& port);\n\t\tbool IsSupportPixMap(InterfaceLib::UGrafPort& port, uint32_t address);"
      classix_pixmap_header_text "${classix_pixmap_header_text}")
  endif()
  if(NOT classix_pixmap_header_text MATCHES "IsSupportPixMap")
    message(FATAL_ERROR "Could not declare Classix support PixMap lookup")
  endif()
  file(WRITE "${classix_graf_port_header}" "${classix_pixmap_header_text}")
  file(READ "${classix_graf_port_cpp}" classix_pixmap_manager_text)
  if(NOT classix_pixmap_manager_text MATCHES "GrafPortManager::IsSupportPixMap")
    classix_replace(
      "\tUGrafPort* GrafPortManager::PortForBits(uint32_t address)"
      [=[	bool GrafPortManager::IsSupportPixMap(UGrafPort& port, uint32_t address)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		return iter != ports.end() && iter->second.support &&
			allocator.ToIntPtr(&iter->second.support->pixMap) == address;
	}

	UGrafPort* GrafPortManager::PortForBits(uint32_t address)]=]
      classix_pixmap_manager_text "${classix_pixmap_manager_text}")
  endif()
  if(NOT classix_pixmap_manager_text MATCHES "GrafPortManager::IsSupportPixMap")
    message(FATAL_ERROR "Could not implement Classix support PixMap lookup")
  endif()
  file(WRITE "${classix_graf_port_cpp}" "${classix_pixmap_manager_text}")
  file(READ "${classix_graf_port_header}" classix_bitmap_drawing_header)
  classix_replace(
    "\t\tCGContextRef ContextOfGrafPort(InterfaceLib::UGrafPort& port);"
    "\t\tCGContextRef ContextOfGrafPort(InterfaceLib::UGrafPort& port);\n\t\tCGContextRef ExchangeDrawingContext(InterfaceLib::UGrafPort& port, CGContextRef context, bool guestBitmapDrawing);"
    classix_bitmap_drawing_header "${classix_bitmap_drawing_header}")
  if(NOT classix_bitmap_drawing_header MATCHES "ExchangeDrawingContext")
    message(FATAL_ERROR "Could not declare Classix bitmap drawing context exchange")
  endif()
  file(WRITE "${classix_graf_port_header}" "${classix_bitmap_drawing_header}")
  file(READ "${classix_graf_port_cpp}" classix_bitmap_drawing_manager)
  classix_replace(
    "\t\tbool sharedScreenSurface = false;"
    "\t\tbool sharedScreenSurface = false;\n\t\tbool guestBitmapDrawing = false;"
    classix_bitmap_drawing_manager "${classix_bitmap_drawing_manager}")
  classix_replace(
    "\tCGContextRef GrafPortManager::ContextOfGrafPort(InterfaceLib::UGrafPort &port)"
    [=[	CGContextRef GrafPortManager::ExchangeDrawingContext(UGrafPort& port, CGContextRef context, bool guestBitmapDrawing)
	{
		auto& data = ports.at(allocator.ToIntPtr(&port));
		CGContextRef previous = data.drawingContext;
		data.drawingContext = context;
		data.guestBitmapDrawing = guestBitmapDrawing;
		return previous;
	}

	CGContextRef GrafPortManager::ContextOfGrafPort(InterfaceLib::UGrafPort &port)]=]
    classix_bitmap_drawing_manager "${classix_bitmap_drawing_manager}")
  classix_replace(
    "\t\tCGContextFlush(ContextOfGrafPort(port));\n\t\tregion = SurfaceRect(port, region);"
    "\t\tCGContextFlush(ContextOfGrafPort(port));\n\t\tif (ports.at(allocator.ToIntPtr(&port)).guestBitmapDrawing) return true;\n\t\tregion = SurfaceRect(port, region);"
    classix_bitmap_drawing_manager "${classix_bitmap_drawing_manager}")
  classix_replace(
    "\t\th = iter->second.baseH + iter->second.originH;"
    "\t\tif (iter->second.guestBitmapDrawing) {\n\t\t\tconst auto transform = CGContextGetCTM(iter->second.drawingContext);\n\t\t\th = -transform.tx;\n\t\t\tv = transform.ty;\n\t\t\treturn;\n\t\t}\n\t\th = iter->second.baseH + iter->second.originH;"
    classix_bitmap_drawing_manager "${classix_bitmap_drawing_manager}")
  if(NOT classix_bitmap_drawing_manager MATCHES "guestBitmapDrawing\\) return true")
    message(FATAL_ERROR "Could not suppress screen publication for guest bitmap drawing")
  endif()
  file(WRITE "${classix_graf_port_cpp}" "${classix_bitmap_drawing_manager}")
  file(READ "${classix_graf_port_header}" classix_dirty_batch_header)
  if(NOT classix_dirty_batch_header MATCHES "BeginDirtyBatch")
    classix_replace(
      "\t\tbool UpdateRegion(InterfaceLib::UGrafPort& port, CGRect region);"
      "\t\tbool BeginDirtyBatch(InterfaceLib::UGrafPort& port);\n\t\tCGRect EndDirtyBatch(InterfaceLib::UGrafPort& port);\n\t\tbool UpdateRegion(InterfaceLib::UGrafPort& port, CGRect region);"
      classix_dirty_batch_header "${classix_dirty_batch_header}")
    if(NOT classix_dirty_batch_header MATCHES "BeginDirtyBatch")
      message(FATAL_ERROR "Could not declare Classix dirty batching")
    endif()
    file(WRITE "${classix_graf_port_header}" "${classix_dirty_batch_header}")
  endif()
  file(READ "${classix_graf_port_cpp}" classix_dirty_batch_manager)
  if(NOT classix_dirty_batch_manager MATCHES "GrafPortManager::BeginDirtyBatch")
    classix_replace(
      "\tbool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)"
      [=[	bool GrafPortManager::BeginDirtyBatch(InterfaceLib::UGrafPort &port)
	{
		return updatedRegions.emplace(allocator.ToIntPtr(&port), CGRectNull).second;
	}

	CGRect GrafPortManager::EndDirtyBatch(InterfaceLib::UGrafPort &port)
	{
		auto iter = updatedRegions.find(allocator.ToIntPtr(&port));
		if (iter == updatedRegions.end())
			throw std::logic_error("Unbalanced dirty batch");
		const CGRect dirty = iter->second;
		updatedRegions.erase(iter);
		return dirty;
	}

	bool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)]=]
      classix_dirty_batch_manager "${classix_dirty_batch_manager}")
    if(NOT classix_dirty_batch_manager MATCHES "GrafPortManager::BeginDirtyBatch")
      message(FATAL_ERROR "Could not implement Classix dirty batching")
    endif()
    file(WRITE "${classix_graf_port_cpp}" "${classix_dirty_batch_manager}")
  endif()
  file(READ "${classix_unknown_cpp}" classix_frame_batch_text)
  if(NOT classix_frame_batch_text MATCHES "frameDirtyBatch")
    classix_replace(
      "\tconst int32_t topHeight = std::min(penHeight, height);"
      [=[	const bool frameDirtyBatch = globals->grafPorts.BeginDirtyBatch(port);
	struct DirtyBatchGuard {
		InterfaceLib::Globals* globals;
		UGrafPort& port;
		bool active;
		~DirtyBatchGuard() {
			if (active) globals->grafPorts.EndDirtyBatch(port);
		}
	} dirtyBatchGuard{globals, port, frameDirtyBatch};
	const int32_t topHeight = std::min(penHeight, height);]=]
      classix_frame_batch_text "${classix_frame_batch_text}")
    classix_replace(
      "\t\t\tfillStrip(right - rightWidth, middleTop, right, middleBottom);\n\t}\n}\n\nvoid InterfaceLib_FrameRgn"
      [=[			fillStrip(right - rightWidth, middleTop, right, middleBottom);
	}
	if (frameDirtyBatch) {
		const CGRect dirty = globals->grafPorts.EndDirtyBatch(port);
		dirtyBatchGuard.active = false;
		if (!CGRectIsNull(dirty) && !CGRectIsEmpty(dirty))
			globals->ipc().PerformAction<void>(IPCMessage::SetDirtyRect, portKey, dirty);
	}
}

void InterfaceLib_FrameRgn]=]
      classix_frame_batch_text "${classix_frame_batch_text}")
    if(NOT classix_frame_batch_text MATCHES "dirtyBatchGuard.active = false")
      message(FATAL_ERROR "Could not batch Classix FrameRect publication")
    endif()
    file(WRITE "${classix_unknown_cpp}" "${classix_frame_batch_text}")
  endif()
  foreach(classix_bitmap_drawing_file Quickdraw.cpp QuickdrawText.cpp Unknown.cpp)
    set(classix_bitmap_drawing_path "${classix_compat_dir}/InterfaceLib/${classix_bitmap_drawing_file}")
    file(READ "${classix_bitmap_drawing_path}" classix_bitmap_drawing_text)
    classix_prepend_once(classix_bitmap_drawing_text "${classix_bitmap_drawing_text}" "#include \"kernel/classix_copybits.h\"\n")
    foreach(classix_bitmap_drawing_function
        DrawPicture DrawString DrawChar DrawText Line LineTo ScrollRect
        PaintRect PaintOval PaintPoly EraseRect ErasePoly FillRect FillCRect
        FrameRect FrameOval FramePoly FrameRoundRect InvertRect)
      set(classix_bitmap_drawing_source
        "void InterfaceLib_${classix_bitmap_drawing_function}(InterfaceLib::Globals* globals, MachineState* state)\n{")
      set(classix_bitmap_drawing_patched
        "${classix_bitmap_drawing_source}\n\tClassixPortDrawing bitmapDrawing(globals);")
      string(FIND "${classix_bitmap_drawing_text}" "${classix_bitmap_drawing_source}"
        classix_bitmap_drawing_source_position)
      string(FIND "${classix_bitmap_drawing_text}" "${classix_bitmap_drawing_patched}"
        classix_bitmap_drawing_patched_position)
      if(NOT classix_bitmap_drawing_source_position EQUAL -1 OR
         NOT classix_bitmap_drawing_patched_position EQUAL -1)
        classix_replace("${classix_bitmap_drawing_source}"
          "${classix_bitmap_drawing_patched}"
          classix_bitmap_drawing_text "${classix_bitmap_drawing_text}")
      endif()
    endforeach()
    foreach(classix_line IN ITEMS Line LineTo)
      if(classix_line STREQUAL "Line")
        set(classix_line_relative true)
      else()
        set(classix_line_relative false)
      endif()
      set(classix_line_source
        "void InterfaceLib_${classix_line}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tClassixPortDrawing bitmapDrawing(globals);")
      set(classix_line_patched
        "void InterfaceLib_${classix_line}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tClassixPortDrawing bitmapDrawing(globals, state, ${classix_line_relative});")
      string(FIND "${classix_bitmap_drawing_text}" "${classix_line_source}"
        classix_line_source_position)
      string(FIND "${classix_bitmap_drawing_text}" "${classix_line_patched}"
        classix_line_patched_position)
      if(NOT classix_line_source_position EQUAL -1 OR
         NOT classix_line_patched_position EQUAL -1)
        classix_replace("${classix_line_source}" "${classix_line_patched}"
          classix_bitmap_drawing_text "${classix_bitmap_drawing_text}")
      endif()
    endforeach()
    foreach(classix_area_function
        PaintRect:RectInR3 PaintOval:RectInR3 EraseRect:RectInR3 FillRect:RectInR3
        FillCRect:RectInR3 FrameRect:RectInR3 FrameOval:RectInR3 FrameRoundRect:RectInR3
        InvertRect:RectInR3 ScrollRect:RectInR3
        PaintPoly:PolygonInR3 ErasePoly:PolygonInR3 FramePoly:PolygonInR3
        DrawString:TextAtPen DrawChar:TextAtPen DrawText:TextAtPen)
      classix_replace( ":" ";" classix_area_pair "${classix_area_function}")
      list(GET classix_area_pair 0 classix_area_name)
      list(GET classix_area_pair 1 classix_area_kind)
      set(classix_area_source
        "void InterfaceLib_${classix_area_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tClassixPortDrawing bitmapDrawing(globals);")
      set(classix_area_patched
        "void InterfaceLib_${classix_area_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tClassixPortDrawing bitmapDrawing(globals, state, ClassixDrawingArea::${classix_area_kind});")
      string(FIND "${classix_bitmap_drawing_text}" "${classix_area_source}"
        classix_area_source_position)
      string(FIND "${classix_bitmap_drawing_text}" "${classix_area_patched}"
        classix_area_patched_position)
      if(NOT classix_area_source_position EQUAL -1 OR
         NOT classix_area_patched_position EQUAL -1)
        classix_replace("${classix_area_source}" "${classix_area_patched}"
          classix_bitmap_drawing_text "${classix_bitmap_drawing_text}")
      endif()
    endforeach()
    if(NOT classix_bitmap_drawing_text MATCHES "ClassixPortDrawing bitmapDrawing")
      message(FATAL_ERROR "Could not patch Classix bitmap drawing in ${classix_bitmap_drawing_file}")
    endif()
    file(WRITE "${classix_bitmap_drawing_path}" "${classix_bitmap_drawing_text}")
  endforeach()
