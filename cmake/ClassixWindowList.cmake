# Keep the Classic list separate from AppKit's visible-only orderedWindows.
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixWindowList.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixWindowList.h" COPYONLY)
foreach(classix_list_source CXILApplication.mm CXILWindowDelegate.mm)
  set(classix_list_path "${classix_SOURCE_DIR}/InterfaceLibHead/${classix_list_source}")
  file(READ "${classix_list_path}" classix_list_text)
  if(NOT classix_list_text MATCHES "#include \"ClassixWindowList.h\"")
    classix_replace( "#import \"CXILWindowDelegate.h\""
      "#import \"CXILWindowDelegate.h\"\n#include \"ClassixWindowList.h\""
      classix_list_text "${classix_list_text}")
  endif()
  if(classix_list_source STREQUAL "CXILWindowDelegate.mm")
    if(NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(self")
      classix_replace(
        "\n\tNSView* contentView = window.contentView;"
        "\n\tClassixInsertListedWindow(self, window, behindKey);\n\t[self updateDockPresentation];\n\tNSView* contentView = window.contentView;"
        classix_list_text "${classix_list_text}")
      classix_replace( "[windows removeObjectForKey:@(windowID)];"
        "[ClassixWindowList(self) removeObjectIdenticalTo:window];\n\t[windows removeObjectForKey:@(windowID)];"
        classix_list_text "${classix_list_text}")
    endif()
    if(NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(self, window, 0xffffffff\\)")
      classix_replace(
        "\t\t[window makeKeyAndOrderFront:self];\n\t}\n}\n\n-(BOOL)registerScreenPort:"
        "\t\t[window makeKeyAndOrderFront:self];\n\t}\n\tClassixInsertListedWindow(self, window, 0xffffffff);\n\t[self updateDockPresentation];\n}\n\n-(BOOL)registerScreenPort:"
        classix_list_text "${classix_list_text}")
    endif()
    if(NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(self" OR
       NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(self, window, 0xffffffff\\)" OR
       NOT classix_list_text MATCHES "ClassixWindowList\\(self\\) removeObjectIdenticalTo")
      message(FATAL_ERROR "Could not persist the complete Classic window list")
    endif()
  else()
    classix_replace( "for (NSWindow* window in NSApp.orderedWindows) {\n\t\tconst uint32_t candidate"
      "for (NSWindow* window in ClassixWindowList(windowDelegate)) {\n\t\tconst uint32_t candidate"
      classix_list_text "${classix_list_text}")
    classix_replace( "if (!candidate || !window.visible) continue;"
      "if (!candidate) continue;" classix_list_text "${classix_list_text}")
    if(NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(windowDelegate, window, 0xffffffff\\)")
      classix_replace(
        "\tif (visible)\n\t\t[window makeKeyAndOrderFront:self];"
        "\tif (visible) {\n\t\tClassixInsertListedWindow(windowDelegate, window, 0xffffffff);\n\t\t[window makeKeyAndOrderFront:self];\n\t}"
        classix_list_text "${classix_list_text}")
    endif()
    if(NOT classix_list_text MATCHES "IPC_PARAM\\(select, bool\\)")
      if(classix_list_text MATCHES "setWindowVisibility\n\\{\n\\tclassixOrderGuard.clear")
        classix_replace(
          "-(void)setWindowVisibility\n{\n\tclassixOrderGuard.clear();\n\tIPC_PARAM(key, uint32_t);\n\tIPC_PARAM(visible, bool);\n\t[self expectDone];"
          "-(void)setWindowVisibility\n{\n\tclassixOrderGuard.clear();\n\tIPC_PARAM(key, uint32_t);\n\tIPC_PARAM(visible, bool);\n\tIPC_PARAM(select, bool);\n\t[self expectDone];"
          classix_list_text "${classix_list_text}")
      else()
        classix_replace(
          "-(void)setWindowVisibility\n{\n\tIPC_PARAM(key, uint32_t);\n\tIPC_PARAM(visible, bool);\n\t[self expectDone];"
          "-(void)setWindowVisibility\n{\n\tclassixOrderGuard.clear();\n\tIPC_PARAM(key, uint32_t);\n\tIPC_PARAM(visible, bool);\n\tIPC_PARAM(select, bool);\n\t[self expectDone];"
          classix_list_text "${classix_list_text}")
      endif()
    endif()
    classix_replace(
      [=[	if (visible) {
		ClassixInsertListedWindow(windowDelegate, window, 0xffffffff);
		[window makeKeyAndOrderFront:self];
	}
	else
		[window orderOut:self];]=]
      [=[	if (visible) {
		if (select) {
			ClassixInsertListedWindow(windowDelegate, window, 0xffffffff);
			[window makeKeyAndOrderFront:self];
		} else {
			[window orderFront:self];
			ClassixPlaceListedWindow(windowDelegate, window);
			ClassixRestoreListedOrder(windowDelegate);
		}
	}
	else
		[window orderOut:self];]=]
      classix_list_text "${classix_list_text}")
    set(classix_send_behind_old [=[	if (behindKey == 0)
	{
		ClassixOrderWindowBehind(window, nil);
	}
	else
	{
		NSWindow* behind = [windowDelegate windowForKey:behindKey];
		NSAssert(behind != nil, @"SendBehind got an unknown behind-window key");
		if (window != behind)
			ClassixOrderWindowBehind(window, behind);
	}]=])
    if(NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(windowDelegate, window, behindKey\\)")
      classix_replace( "${classix_send_behind_old}"
        [=[	classixOrderGuard.clear();
	if (behindKey != 0)
		NSAssert([windowDelegate windowForKey:behindKey] != nil,
			@"SendBehind got an unknown behind-window key");
	ClassixInsertListedWindow(windowDelegate, window, behindKey);]=]
        classix_list_text "${classix_list_text}")
    endif()
    classix_replace(
      "\tif (classixColorPickerActive) return;"
      "\tif ([notification.name isEqualToString:NSApplicationDidBecomeActiveNotification])\n\t\tClassixRestoreListedOrder(windowDelegate);\n\tif (classixColorPickerActive) return;"
      classix_list_text "${classix_list_text}")
    classix_replace(
      "\tif (theEvent.type == NSLeftMouseDown || theEvent.type == NSRightMouseDown) {\n\t\tNSMutableArray<NSWindow*>* managed"
      "\tif (theEvent.type == NSLeftMouseDown || theEvent.type == NSRightMouseDown) {\n\t\tClassixRestoreListedOrder(windowDelegate);\n\t\tNSMutableArray<NSWindow*>* managed"
      classix_list_text "${classix_list_text}")
    string(REGEX MATCHALL "ClassixRestoreListedOrder\\(windowDelegate\\)" classix_restore_calls "${classix_list_text}")
    list(LENGTH classix_restore_calls classix_restore_count)
    if(NOT classix_list_text MATCHES "ClassixWindowList\\(windowDelegate\\)" OR
       NOT classix_restore_count EQUAL 3 OR
       NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(windowDelegate, window, behindKey\\)" OR
       NOT classix_list_text MATCHES "ClassixInsertListedWindow\\(windowDelegate, window, 0xffffffff\\)" OR
       NOT classix_list_text MATCHES "IPC_PARAM\\(select, bool\\)" OR
       NOT classix_list_text MATCHES "ClassixPlaceListedWindow\\(windowDelegate, window\\)")
      message(FATAL_ERROR
        "Could not connect Classic hidden-window ordering (restore calls: ${classix_restore_count})")
    endif()
  endif()
  file(WRITE "${classix_list_path}" "${classix_list_text}")
endforeach()
