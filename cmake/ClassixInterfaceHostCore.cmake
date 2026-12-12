# ClassixInterfaceHostCore patches; included in Classix execution order.
# ClassixInterfaceHostUI patches; included in Classix execution order.
  set(classix_interface_cpp "${classix_compat_dir}/InterfaceLib/InterfaceLib.cpp")
  file(READ "${classix_interface_cpp}" classix_interface_cpp_text)
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(SetGrowOutline\\)")
    classix_replace(
      "IPC_NAME(SendBehind),"
      "IPC_NAME(SendBehind),\n\t\tIPC_NAME(SetGrowOutline),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(SetDesktopMode\\)")
    classix_replace(
      "IPC_NAME(SetGrowOutline),"
      "IPC_NAME(SetGrowOutline),\n\t\tIPC_NAME(SetDesktopMode),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "classix_initialize_application_directory")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_file_manager.h\""
      classix_interface_cpp_text "${classix_interface_cpp_text}")
    classix_replace( "globals->resources().LoadFileResources(programPath);"
      "globals->resources().LoadFileResources(programPath);\n\t\tconst char* hostApp = std::getenv(\"COCAINE_INTERNAL_HOST_APP\");\n\t\tclassix_initialize_application_directory(globals, hostApp && *hostApp ? hostApp : programPath);"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "classix_initialize_application_directory\\(globals,")
    message(FATAL_ERROR "Could not initialize Classix application directory")
  endif()
  # The application's resource fork is read through the Leopard filesystem
  # service; the old mapping of its named fork stays as the fallback.
  if(NOT classix_interface_cpp_text MATCHES "applicationForkBytes")
    classix_replace( "#include \"kernel/classix_file_manager.h\""
      "#include \"kernel/classix_file_manager.h\"\n#include \"kernel/classix_resource_fork.h\"\n#include <fcntl.h>\n#include <unistd.h>\n#include <vector>"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
    classix_replace( "\t\tglobals->resources().LoadFileResources(programPath);"
      [=[		std::vector<uint8_t> applicationFork;
		const std::vector<uint8_t>* applicationForkBytes = nullptr;
		const int applicationFd = ::open(programPath.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
		if (applicationFd >= 0) {
			if (classix_read_resource_fork(applicationFd, applicationFork) == 0 &&
					classix_valid_resource_fork(applicationFork))
				applicationForkBytes = &applicationFork;
			::close(applicationFd);
		}
		globals->resources().LoadFileResources(programPath, applicationForkBytes);]=]
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "LoadFileResources\\(programPath, applicationForkBytes\\)")
    message(FATAL_ERROR "Could not load the Classix application resource fork through Leopard")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "classix_register_application_fork")
    classix_replace(
      "classix_initialize_application_directory(globals, hostApp && *hostApp ? hostApp : programPath);"
      "classix_initialize_application_directory(globals, hostApp && *hostApp ? hostApp : programPath);\n\t\tclassix_register_application_fork(globals, globals->resources().CurrentResourceFile(), hostApp && *hostApp ? hostApp : programPath, programPath);"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "classix_register_application_fork\\(globals,")
    message(FATAL_ERROR "Could not register Classix application resource fork")
  endif()
  # Boot-time low-memory globals and CurApName (classix_toolbox_lowmem.cpp).
  if(NOT classix_interface_cpp_text MATCHES "classix_low_memory_initialize")
    classix_replace( "#include \"kernel/classix_file_manager.h\""
      "#include \"kernel/classix_file_manager.h\"\nvoid classix_low_memory_initialize(InterfaceLib::Globals*, const std::string&);"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
    classix_replace(
      "classix_initialize_application_directory(globals, hostApp && *hostApp ? hostApp : programPath);\n"
      "classix_initialize_application_directory(globals, hostApp && *hostApp ? hostApp : programPath);\n\t\tclassix_low_memory_initialize(globals, hostApp && *hostApp ? hostApp : programPath);\n"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "classix_low_memory_initialize\\(globals,")
    message(FATAL_ERROR "Could not initialize Classix low memory")
  endif()
  classix_replace( "new InterfaceLib::UIChannel(programName)"
    "new InterfaceLib::UIChannel(std::getenv(\"COCAINE_INTERNAL_HOST_APP\") ? std::getenv(\"COCAINE_INTERNAL_HOST_APP\") : programPath)"
    classix_interface_cpp_text "${classix_interface_cpp_text}")
  classix_replace(
    "\t\tstd::string programName = programPath.substr(programPath.find_last_of('/') + 1);\n"
    "" classix_interface_cpp_text "${classix_interface_cpp_text}")
  if(NOT classix_interface_cpp_text MATCHES "COCAINE_INTERNAL_HOST_APP")
    message(FATAL_ERROR "Could not pass the Classic application path to the host UI")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "SetWindowTitle")
    classix_replace(
      "\t\tIPC_NAME(CheckItem),"
      "\t\tIPC_NAME(CheckItem),\n\t\tIPC_NAME(SetWindowTitle),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(SetWindowDecoration\\)")
    classix_replace( "\t\tIPC_NAME(SetWindowTitle),"
      "\t\tIPC_NAME(SetWindowTitle),\n\t\tIPC_NAME(SetWindowDecoration),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(RegisterScreenPort\\)")
    classix_replace( "\t\tIPC_NAME(SetWindowDecoration),"
      "\t\tIPC_NAME(SetWindowDecoration),\n\t\tIPC_NAME(RegisterScreenPort),\n\t\tIPC_NAME(PrepareScreenPort),\n\t\tIPC_NAME(UnregisterScreenPort),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(InvalidateWindow\\)")
    classix_replace( "\t\tIPC_NAME(UnregisterScreenPort),"
      "\t\tIPC_NAME(UnregisterScreenPort),\n\t\tIPC_NAME(InvalidateWindow),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(ClearWindowUpdates\\)")
    classix_replace( "\t\tIPC_NAME(InvalidateWindow),"
      "\t\tIPC_NAME(InvalidateWindow),\n\t\tIPC_NAME(ClearWindowUpdates),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(ChooseColor\\)")
    classix_replace( "\t\tIPC_NAME(ClearWindowUpdates),"
      "\t\tIPC_NAME(ClearWindowUpdates),\n\t\tIPC_NAME(ChooseColor),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(GetOrderedWindow\\)")
    classix_replace( "\t\tIPC_NAME(ChooseColor),"
      "\t\tIPC_NAME(ChooseColor),\n\t\tIPC_NAME(GetOrderedWindow),\n\t\tIPC_NAME(RedrawWindowFrame),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(SetDialogDefaultItem\\)")
    classix_replace( "\t\tIPC_NAME(RedrawWindowFrame),"
      "\t\tIPC_NAME(RedrawWindowFrame),\n\t\tIPC_NAME(SetDialogDefaultItem),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(DialogItemText\\)")
    classix_replace( "\t\tIPC_NAME(SetDialogDefaultItem),"
      "\t\tIPC_NAME(SetDialogDefaultItem),\n\t\tIPC_NAME(DialogItemText),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(PostEvent\\)")
    classix_replace( "\t\tIPC_NAME(DialogItemText),"
      "\t\tIPC_NAME(DialogItemText),\n\t\tIPC_NAME(PostEvent),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(DialogTextEdit\\)")
    classix_replace( "\t\tIPC_NAME(PostEvent),"
      "\t\tIPC_NAME(PostEvent),\n\t\tIPC_NAME(DialogTextEdit),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  file(WRITE "${classix_interface_cpp}" "${classix_interface_cpp_text}")
  set(classix_head_application
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILApplication.mm")
  file(READ "${classix_head_application}" classix_head_application_text)
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(GetOrderedWindow\\)")
    classix_replace( "IPC_INDEX(GetWindowOrigin) = @selector(getWindowOrigin),"
      "IPC_INDEX(GetWindowOrigin) = @selector(getWindowOrigin),\n\tIPC_INDEX(GetOrderedWindow) = @selector(getOrderedWindow),\n\tIPC_INDEX(RedrawWindowFrame) = @selector(redrawWindowFrame),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)findFrontWindow\n{"
      [=[-(void)getOrderedWindow
{
	IPC_PARAM(index, uint32_t);
	[self expectDone];
	uint32_t key = 0;
	InterfaceLib::Point origin{};
	InterfaceLib::Rect frame{};
	for (NSWindow* window in NSApp.orderedWindows) {
		const uint32_t candidate = [windowDelegate keyOfWindow:window];
		if (!candidate || !window.visible) continue;
		if (index-- != 0) continue;
		key = candidate;
		NSRect content = [windowDelegate contentRectOfWindow:window];
		origin = [self xPointToClassicPoint:NSMakePoint(NSMinX(content), NSMaxY(content))];
		NSRect bounds = window.frame;
		const auto topLeft = [self xPointToClassicPoint:NSMakePoint(NSMinX(bounds), NSMaxY(bounds))];
		const auto bottomRight = [self xPointToClassicPoint:NSMakePoint(NSMaxX(bounds), NSMinY(bounds))];
		frame.top = topLeft.v;
		frame.left = topLeft.h;
		frame.bottom = bottomRight.v;
		frame.right = bottomRight.h;
		break;
	}
	channel->Write(key);
	channel->Write(origin);
	channel->Write(frame);
	[self sendDone:_cmd];
}

-(void)redrawWindowFrame
{
	IPC_PARAM(key, uint32_t);
	[self expectDone];
	NSWindow* window = [windowDelegate windowForKey:key];
	if (!window)
		[NSException raise:NSInternalInconsistencyException format:@"Cannot redraw unknown Classix window %u", key];
	[window.contentView setNeedsDisplay:YES];
	[self sendDone:_cmd];
}

-(void)findFrontWindow
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(GetOrderedWindow\\)" OR
     NOT classix_head_application_text MATCHES "-\\(void\\)getOrderedWindow")
    message(FATAL_ERROR "Could not connect Classix window ordering")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(SetDialogDefaultItem\\)")
    classix_replace( "IPC_INDEX(RedrawWindowFrame) = @selector(redrawWindowFrame),"
      "IPC_INDEX(RedrawWindowFrame) = @selector(redrawWindowFrame),\n\tIPC_INDEX(SetDialogDefaultItem) = @selector(setDialogDefaultItem),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)redrawWindowFrame\n{"
      [=[-(void)setDialogDefaultItem
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(bounds, InterfaceLib::Rect);
	[self expectDone];
	NSWindow* window = [windowDelegate windowForKey:key];
	NSView* content = [windowDelegate guestContentOfWindow:window];
	NSRect frame = [self classicRectToXRect:bounds reference:content.bounds];
	NSButton* button = nil;
	for (NSView* view in content.subviews) {
		if ([view isKindOfClass:[NSButton class]] && NSEqualRects(view.frame, frame)) {
			button = (NSButton*)view;
			break;
		}
	}
	if (button)
		window.defaultButtonCell = button.cell;
	channel->Write(button != nil && window.defaultButtonCell == button.cell);
	[self sendDone:_cmd];
}

-(void)redrawWindowFrame
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "-\\(void\\)setDialogDefaultItem")
    message(FATAL_ERROR "Could not connect Classix dialog default item IPC")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(DialogItemText\\)")
    classix_replace( "IPC_INDEX(SetDialogDefaultItem) = @selector(setDialogDefaultItem),"
      "IPC_INDEX(SetDialogDefaultItem) = @selector(setDialogDefaultItem),\n\tIPC_INDEX(DialogItemText) = @selector(dialogItemText),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)setDialogDefaultItem\n{"
      [=[-(void)dialogItemText
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(handle, uint32_t);
	IPC_PARAM(bind, bool);
	IPC_PARAM(bytes, std::string);
	[self expectDone];
	NSWindow* window = [windowDelegate windowForKey:key];
	NSView* content = [windowDelegate guestContentOfWindow:window];
	NSTextField* field = nil;
	if (bind) {
		NSView* view = content.subviews.lastObject;
		if ([view isKindOfClass:[NSTextField class]]) {
			field = (NSTextField*)view;
			field.tag = handle;
		}
	} else {
		for (NSView* view in content.subviews) {
			if ([view isKindOfClass:[NSTextField class]] && [(NSTextField*)view tag] == handle) {
				field = (NSTextField*)view;
				break;
			}
		}
	}
	NSString* text = [[NSString alloc] initWithBytes:bytes.data()
		length:bytes.size() encoding:NSMacOSRomanStringEncoding];
	bool success = field != nil && text != nil;
	if (success) {
		field.stringValue = text;
		success = [field.stringValue isEqualToString:text];
	}
	channel->Write(success);
	[self sendDone:_cmd];
}

-(void)setDialogDefaultItem
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "-\\(void\\)dialogItemText")
    message(FATAL_ERROR "Could not connect Classix dialog text IPC")
  endif()
  if(NOT classix_head_application_text MATCHES "ClassixDialogText.h")
    classix_replace( "#include \"Todo.h\""
      "#include \"Todo.h\"\n#include \"${CMAKE_SOURCE_DIR}/cmake/ClassixDialogText.h\""
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(DialogTextEdit\\)")
    classix_replace( "IPC_INDEX(DialogItemText) = @selector(dialogItemText),"
      "IPC_INDEX(DialogItemText) = @selector(dialogItemText),\n\tIPC_INDEX(DialogTextEdit) = @selector(dialogTextEdit),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)dialogItemText\n{"
      [=[-(void)dialogTextEdit
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(handle, uint32_t);
	IPC_PARAM(action, ClassixDialogTextAction);
	IPC_PARAM(start, int16_t);
	IPC_PARAM(end, int16_t);
	IPC_PARAM(message, uint32_t);
	IPC_PARAM(modifiers, uint16_t);
	[self expectDone];
	NSWindow* window = [windowDelegate windowForKey:key];
	const auto result = ClassixEditDialogText(window,
		[windowDelegate guestContentOfWindow:window], handle, action,
		start, end, message, modifiers);
	channel->Write(result);
	[self sendDone:_cmd];
}

-(void)dialogItemText
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "-\\(void\\)dialogTextEdit")
    message(FATAL_ERROR "Could not connect Classix dialog editing IPC")
  endif()
  classix_replace(
    "\t\tfield.stringValue = text;\n\t\tsuccess = [field.stringValue isEqualToString:text];"
    "\t\tClassixSetDialogText(field, text);\n\t\tsuccess = [field.stringValue isEqualToString:text];"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(PostEvent\\)")
    classix_replace( "IPC_INDEX(DialogItemText) = @selector(dialogItemText),"
      "IPC_INDEX(DialogItemText) = @selector(dialogItemText),\n\tIPC_INDEX(PostEvent) = @selector(postClassicEvent),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)dialogItemText\n{"
      [=[-(void)postClassicEvent
{
	IPC_PARAM(kind, uint16_t);
	IPC_PARAM(message, uint32_t);
	[self expectDone];
	EventRecord record{};
	record.what = kind;
	record.message = message;
	record.when = static_cast<uint32_t>(NSProcessInfo.processInfo.systemUptime * 60);
	record.where = [self xPointToClassicPoint:NSEvent.mouseLocation];
	eventQueue.push_back(record);
	[self suggestEventRecord:record];
	[self sendDone:_cmd];
}

-(void)dialogItemText
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace(
    "channel->Write(button != nil);\n\t[self sendDone:_cmd];\n}\n\n-(void)redrawWindowFrame"
    "channel->Write(button != nil && window.defaultButtonCell == button.cell);\n\t[self sendDone:_cmd];\n}\n\n-(void)redrawWindowFrame"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "cocaineGuestMenuName")
    classix_replace(
      "-(void)finishLaunching\n{\n\t[super finishLaunching];\n\tbaseMenu = [self.mainMenu copy];"
      [=[-(void)finishLaunching
{
	NSString* cocaineGuestMenuName = nil;
	NSArray* cocaineGuestArguments = NSProcessInfo.processInfo.arguments;
	if (cocaineGuestArguments.count == 4) {
		NSString* cocaineGuestPath = cocaineGuestArguments[3];
		NSRange cocaineGuestApp = [cocaineGuestPath rangeOfString:@".app/" options:NSBackwardsSearch];
		if (cocaineGuestApp.location != NSNotFound)
			cocaineGuestPath = [cocaineGuestPath substringToIndex:cocaineGuestApp.location + cocaineGuestApp.length - 1];
		NSString* cocaineGuestLeaf = cocaineGuestPath.lastPathComponent;
		if ([cocaineGuestLeaf.pathExtension.lowercaseString isEqualToString:@"app"])
			cocaineGuestLeaf = cocaineGuestLeaf.stringByDeletingPathExtension;
		if (cocaineGuestLeaf.length)
			cocaineGuestMenuName = cocaineGuestLeaf;
	}
	if (!cocaineGuestMenuName.length)
		cocaineGuestMenuName = NSRunningApplication.currentApplication.localizedName;
	if (cocaineGuestMenuName.length)
		NSProcessInfo.processInfo.processName = cocaineGuestMenuName;
	else
		NSLog(@"cocaine: cannot determine the Classic application menu name");
	NSMenuItem* cocaineAppMenu = self.mainMenu.itemArray.firstObject;
	if (cocaineGuestMenuName.length && cocaineAppMenu.submenu) {
		cocaineAppMenu.title = cocaineGuestMenuName;
		cocaineAppMenu.submenu.title = cocaineGuestMenuName;
	} else {
		NSLog(@"cocaine: cannot update the Classic application menu name");
	}
	[super finishLaunching];
	baseMenu = [self.mainMenu copy];]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "cocaineAppMenu.submenu.title = cocaineGuestMenuName")
    message(FATAL_ERROR "Could not set the Classix application menu name")
  endif()
  if(NOT classix_head_application_text MATCHES "cocaineGuestArguments")
    message(FATAL_ERROR "Could not derive the Classix menu name from the Classic application path")
  endif()
  classix_replace( "if (arguments.count != 3)" "if (arguments.count != 4)"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "arguments.count != 4")
    message(FATAL_ERROR "Could not pass the Classic application path to InterfaceLibHead")
  endif()
  if(NOT classix_head_application_text MATCHES "preventWindowOrdering")
    classix_replace(
      "-(CXILEventHandlerActionResult)handleEvent:(NSEvent *)theEvent\n{\n"
      [=[-(CXILEventHandlerActionResult)handleEvent:(NSEvent *)theEvent
{
	if (theEvent.window != nil &&
			(theEvent.type == NSLeftMouseDown || theEvent.type == NSRightMouseDown ||
			theEvent.type == NSOtherMouseDown) &&
			[windowDelegate keyOfWindow:theEvent.window] != 0)
		[self preventWindowOrdering];
]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "\\[self preventWindowOrdering\\]")
    message(FATAL_ERROR "Could not preserve Classix window ordering on mouse down")
  endif()
  classix_replace(
    [=[	{
		[self preventWindowOrdering];
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace)
			std::fprintf(stderr, "CLASSIX_WINDOW_ORDER mouseDown key=0x%08x front=0x%08x\n",
				[windowDelegate keyOfWindow:theEvent.window], [windowDelegate keyOfFrontWindow]);
	}]=]
    "\t\t[self preventWindowOrdering];"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "ClassixWindowOrderGuard classixOrderGuard")
    classix_replace(
      "\tCXILWindowDelegate* windowDelegate;"
      "\tCXILWindowDelegate* windowDelegate;\n\tClassixWindowOrderGuard classixOrderGuard;"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(CXILEventHandlerActionResult)handleEvent:(NSEvent *)theEvent\n{\n"
      [=[-(CXILEventHandlerActionResult)handleEvent:(NSEvent *)theEvent
{
	if (theEvent.type == NSLeftMouseDown || theEvent.type == NSRightMouseDown) {
		NSMutableArray<NSWindow*>* managed = [NSMutableArray array];
		for (NSWindow* window in NSApp.orderedWindows)
			if ([windowDelegate keyOfWindow:window])
				[managed addObject:window];
		classixOrderGuard.begin(theEvent.window, managed, NSApp.keyWindow);
	}
]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(CXILEventHandlerActionResult)handleNotification:(NSNotification *)notification\n{\n"
      [=[-(CXILEventHandlerActionResult)handleNotification:(NSNotification *)notification
{
	if (classixOrderGuard.handle(notification))
		return kCXILEventHandlerNormalResolution;
]=]
      classix_head_application_text "${classix_head_application_text}")
    foreach(classix_order_rpc setWindowVisibility sendBehind createWindow createDialog closeWindow)
      set(classix_order_source "-(void)${classix_order_rpc}\n{\n")
      set(classix_order_patched "${classix_order_source}\tclassixOrderGuard.clear();\n")
      string(FIND "${classix_head_application_text}" "${classix_order_source}"
        classix_order_source_position)
      string(FIND "${classix_head_application_text}" "${classix_order_patched}"
        classix_order_patched_position)
      if(NOT classix_order_source_position EQUAL -1 OR
         NOT classix_order_patched_position EQUAL -1)
        classix_replace("${classix_order_source}" "${classix_order_patched}"
          classix_head_application_text "${classix_head_application_text}")
      endif()
    endforeach()
  endif()
  if(NOT classix_head_application_text MATCHES "classixOrderGuard.handle\\(notification\\)")
    message(FATAL_ERROR "Could not preserve guest-directed Classix window activation")
  endif()
  classix_replace(
    [=[			[control setBezeled:YES];
			[control setDrawsBackground:YES];]=]
    [=[			[control setBezeled:NO];
			[control setDrawsBackground:YES];]=]
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES
      "CLASSIX_EDITTEXT_CONTROL_TRACE")
    classix_replace(
      [=[			[control setStringValue:nsLabel];
			break;
			
		case Control::StaticText:]=]
      [=[			[control setStringValue:nsLabel];
			if (const char* trace =
					std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
					trace != nullptr && *trace != '\0') {
				static unsigned int editTextTraceCount = 0;
				if (editTextTraceCount++ < 16)
					std::fprintf(stderr,
						"CLASSIX_EDITTEXT_CONTROL_TRACE frame=(%.1f,%.1f,"
						"%.1f,%.1f) bezeled=%d text=%.32s\n",
						frame.origin.x, frame.origin.y, frame.size.width,
						frame.size.height,
						[(NSTextField*)control isBezeled] ? 1 : 0,
						label.c_str());
			}
			break;
			
		case Control::StaticText:]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "ClassixFlushEvents")
    classix_replace(
      "#include \"Todo.h\""
      "#include \"Todo.h\"\n#include \"${CMAKE_SOURCE_DIR}/cmake/ClassixEventQueue.h\""
      classix_head_application_text "${classix_head_application_text}")
    string(FIND "${classix_head_application_text}"
      "-(void)discardEventsUntil\n{" classix_flush_start)
    if(classix_flush_start EQUAL -1)
      message(FATAL_ERROR "Could not find Classix discardEventsUntil")
    endif()
    string(SUBSTRING "${classix_head_application_text}" ${classix_flush_start} -1 classix_flush_tail)
    string(FIND "${classix_flush_tail}" "\t[self sendDone:_cmd];" classix_flush_end)
    if(classix_flush_end EQUAL -1)
      message(FATAL_ERROR "Could not find the end of Classix discardEventsUntil")
    endif()
    string(SUBSTRING "${classix_head_application_text}" 0 ${classix_flush_start} classix_flush_prefix)
    string(SUBSTRING "${classix_flush_tail}" ${classix_flush_end} -1 classix_flush_suffix)
    set(classix_head_application_text "${classix_flush_prefix}-(void)discardEventsUntil\n{\n\tIPC_PARAM(discardMask, uint16_t);\n\tIPC_PARAM(stopMask, uint16_t);\n\t[self expectDone];\n\tClassixFlushEvents(eventQueue, discardMask, stopMask,\n\t\t[](const EventRecord& event) { return event.what.Get(); });\n${classix_flush_suffix}")
    if(NOT classix_head_application_text MATCHES "ClassixFlushEvents\\(eventQueue")
      message(FATAL_ERROR "Could not patch Classix FlushEvents queue handling")
    endif()
  endif()
  classix_replace(
    [=[		case NSKeyDown:
			message = ((theEvent.keyCode & 0xff) << 8);
			message |= [theEvent.characters cStringUsingEncoding:NSMacOSRomanStringEncoding][0];
			eventRecord.what =
			Common::UInt16(static_cast<uint16_t>(theEvent.isARepeat ? EventCode::autoKey : EventCode::keyDown));
			break;]=]
    [=[		case NSKeyDown:
		{
			message = ((theEvent.keyCode & 0xff) << 8);
			message |= ClassixKeyCharacter(theEvent);
			eventRecord.what =
			Common::UInt16(static_cast<uint16_t>(theEvent.isARepeat ? EventCode::autoKey : EventCode::keyDown));
			break;
		}]=]
    classix_head_application_text "${classix_head_application_text}")
  string(FIND "${classix_head_application_text}"
    "uint8_t ClassixKeyCharacter(NSEvent* event)" classix_key_character_position)
  if(classix_key_character_position EQUAL -1)
    classix_replace(
      "@implementation CXILApplication"
      [=[uint8_t ClassixKeyCharacter(NSEvent* event)
{
	switch (event.keyCode) {
		case 51: return 0x08;
		case 117: return 0x7f;
		case 123: return 0x1c;
		case 124: return 0x1d;
		case 125: return 0x1f;
		case 126: return 0x1e;
		default: break;
	}
	const char* encoded = [event.characters cStringUsingEncoding:NSMacOSRomanStringEncoding];
	return encoded ? static_cast<uint8_t>(encoded[0]) : 0;
}

@implementation CXILApplication]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace(
    "case NSKeyUp:\n\t\t\tmessage = ((theEvent.keyCode & 0xff) << 8);\n\t\t\tmessage |= [theEvent.characters cStringUsingEncoding:NSMacOSRomanStringEncoding][0];"
    "case NSKeyUp:\n\t\t\tmessage = ((theEvent.keyCode & 0xff) << 8);\n\t\t\tmessage |= ClassixKeyCharacter(theEvent);"
    classix_head_application_text "${classix_head_application_text}")
  string(REGEX MATCHALL "message \\|= ClassixKeyCharacter\\(theEvent\\)"
    classix_key_event_conversions "${classix_head_application_text}")
  list(LENGTH classix_key_event_conversions classix_key_event_conversion_count)
  if(NOT classix_key_event_conversion_count EQUAL 2)
    message(FATAL_ERROR
      "Could not patch Classix keyboard event conversion: found ${classix_key_event_conversion_count}")
  endif()
  if(NOT classix_head_application_text MATCHES "CLASSIX_INPUT_EVENT_TRACE")
    classix_replace(
      "eventQueue.push_back(eventRecord);"
      [=[eventQueue.push_back(eventRecord);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0' &&
			(eventRecord.what.Get() ==
					static_cast<uint16_t>(EventCode::mouseDown) ||
			 eventRecord.what.Get() ==
					static_cast<uint16_t>(EventCode::mouseUp))) {
		static unsigned int inputEventTraceCount = 0;
		if (inputEventTraceCount++ < 64) {
			std::fprintf(stderr,
				"CLASSIX_INPUT_EVENT_TRACE what=%u where=(%d,%d) "
				"window=%ld waiting=0x%04x queued=%zu\n",
				static_cast<unsigned int>(eventRecord.what.Get()),
				static_cast<int>(eventRecord.where.h.Get()),
				static_cast<int>(eventRecord.where.v.Get()),
				static_cast<long>(theEvent.window.windowNumber),
				static_cast<unsigned int>(currentlyWaitingOn),
				eventQueue.size());
		}
	}]=]
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES "CLASSIX_INPUT_EVENT_TRACE")
      message(FATAL_ERROR "Could not patch Classix mouse-event diagnostics")
    endif()
  endif()
  if(NOT classix_head_application_text MATCHES "NSMomentaryPushInButton")
    classix_replace(
      [=[		case Control::Button:
			control = [[NSButton alloc] initWithFrame:frame];
			[control setTitle:nsLabel];
			break;]=]
      [=[		case Control::Button:
			control = [[NSButton alloc] initWithFrame:frame];
			[control setButtonType:NSMomentaryPushInButton];
			[control setBezelStyle:NSRoundedBezelStyle];
			[control setTitle:nsLabel];
			break;]=]
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES "NSMomentaryPushInButton")
      message(FATAL_ERROR "Could not configure Classix push-button feedback")
    endif()
  endif()
  if(NOT classix_head_application_text MATCHES
      "CLASSIX_BUTTON_PRESS_FEEDBACK")
    classix_replace(
      "eventRecord.message = message;"
      [=[eventRecord.message = message;
	BOOL classixButtonEvent = NO;
	if (theEvent.window != nil &&
			(theEvent.type == NSLeftMouseDown ||
			 theEvent.type == NSLeftMouseUp)) {
		NSView* contentView = theEvent.window.contentView;
		const BOOL pressed = theEvent.type == NSLeftMouseDown;
		NSButton* hitButton = nil;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			const NSPoint pointInButton =
				[button convertPoint:theEvent.locationInWindow fromView:nil];
			if (NSPointInRect(pointInButton, button.bounds))
				hitButton = button;
		}
		BOOL hasHighlightedButton = NO;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			hasHighlightedButton =
				hasHighlightedButton || [button.cell isHighlighted];
			[button.cell setHighlighted:pressed && button == hitButton];
			[button setNeedsDisplay:YES];
			[button displayIfNeeded];
		}
		classixButtonEvent = hitButton != nil ||
			(!pressed && hasHighlightedButton);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int buttonTraceCount = 0;
			if (buttonTraceCount++ < 32)
				std::fprintf(stderr,
					"CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3 event=%u hit=%s\n",
					static_cast<unsigned int>(theEvent.type),
					hitButton != nil ? NSStringFromClass(hitButton.class).UTF8String
						: "<none>");
		}
	}]=]
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES
          "CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3")
      message(FATAL_ERROR "Could not patch Classix button press feedback")
    endif()
  endif()
  if(classix_head_application_text MATCHES
      "CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3" AND
      NOT classix_head_application_text MATCHES
        "CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V4")
    classix_replace(
      [=[		const BOOL pressed = theEvent.type == NSLeftMouseDown;
		NSButton* hitButton = nil;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			const NSPoint pointInButton =
				[button convertPoint:theEvent.locationInWindow fromView:nil];
			if (NSPointInRect(pointInButton, button.bounds))
				hitButton = button;
		}
		BOOL hasHighlightedButton = NO;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			hasHighlightedButton =
				hasHighlightedButton || [button.cell isHighlighted];
			[button.cell setHighlighted:pressed && button == hitButton];
			[button setNeedsDisplay:YES];
			[button displayIfNeeded];
		}
		classixButtonEvent = hitButton != nil ||
			(!pressed && hasHighlightedButton);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int buttonTraceCount = 0;
			if (buttonTraceCount++ < 32)
				std::fprintf(stderr,
					"CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3 event=%u hit=%s\n",
					static_cast<unsigned int>(theEvent.type),
					hitButton != nil ? NSStringFromClass(hitButton.class).UTF8String
						: "<none>");
		}]=]
      [=[		NSMutableArray* buttons = [NSMutableArray array];
		NSMutableArray* pendingViews = [NSMutableArray arrayWithObject:contentView];
		while (pendingViews.count > 0) {
			NSView* currentView = [pendingViews lastObject];
			[pendingViews removeLastObject];
			for (NSView* subview in currentView.subviews) {
				[pendingViews addObject:subview];
				if ([subview isKindOfClass:[NSButton class]])
					[buttons addObject:(NSButton*)subview];
			}
		}
		NSButton* hitButton = nil;
		for (NSButton* button in buttons) {
			const NSPoint pointInButton =
				[button convertPoint:theEvent.locationInWindow fromView:nil];
			if (NSPointInRect(pointInButton, button.bounds))
				hitButton = button;
		}
		const BOOL pressed = theEvent.type == NSLeftMouseDown;
		BOOL hasHighlightedButton = NO;
		for (NSButton* button in buttons) {
			hasHighlightedButton =
				hasHighlightedButton || [button.cell isHighlighted];
			[button.cell setHighlighted:pressed && button == hitButton];
			[button setNeedsDisplay:YES];
			[button displayIfNeeded];
		}
		classixButtonEvent = hitButton != nil ||
			(!pressed && hasHighlightedButton);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int buttonTraceCount = 0;
			if (buttonTraceCount++ < 32) {
				std::fprintf(stderr,
					"CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V4 event=%u "
					"hit=%s point=(%.1f,%.1f) buttons=%lu\n",
					static_cast<unsigned int>(theEvent.type),
					hitButton != nil ? NSStringFromClass(hitButton.class).UTF8String
						: "<none>",
					theEvent.locationInWindow.x, theEvent.locationInWindow.y,
					static_cast<unsigned long>(buttons.count));
				for (NSButton* button in buttons) {
					const NSPoint pointInButton =
						[button convertPoint:theEvent.locationInWindow fromView:nil];
					const NSRect frame =
						[button convertRect:button.bounds toView:contentView];
					std::fprintf(stderr,
						"CLASSIX_BUTTON_VIEW class=%s frame=(%.1f,%.1f,%.1f,%.1f) "
						"point=(%.1f,%.1f) highlighted=%d\n",
						NSStringFromClass(button.class).UTF8String,
						frame.origin.x, frame.origin.y, frame.size.width,
						frame.size.height, pointInButton.x, pointInButton.y,
						[button.cell isHighlighted] ? 1 : 0);
				}
			}
		}]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(classix_head_application_text MATCHES
        "CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3" OR
      classix_head_application_text MATCHES
        "CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V4")
    classix_replace(
      [=[	BOOL classixButtonEvent = NO;
	if (theEvent.window != nil &&
			(theEvent.type == NSLeftMouseDown ||
			 theEvent.type == NSLeftMouseUp)) {
		NSView* contentView = theEvent.window.contentView;
		NSButton* hitButton = nil;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			const NSPoint pointInButton =
				[button convertPoint:theEvent.locationInWindow fromView:nil];
			if (NSPointInRect(pointInButton, button.bounds))
				hitButton = button;
		}
		const BOOL pressed = theEvent.type == NSLeftMouseDown;
		BOOL hasHighlightedButton = NO;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			hasHighlightedButton =
				hasHighlightedButton || [button.cell isHighlighted];
			[button.cell setHighlighted:pressed && button == hitButton];
			[button setNeedsDisplay:YES];
			[button displayIfNeeded];
		}
		classixButtonEvent = hitButton != nil ||
			(!pressed && hasHighlightedButton);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int buttonTraceCount = 0;
			if (buttonTraceCount++ < 32)
				std::fprintf(stderr,
					"CLASSIX_BUTTON_PRESS_FEEDBACK event=%u hit=%s\n",
					static_cast<unsigned int>(theEvent.type),
					hitButton != nil ? NSStringFromClass(hitButton.class).UTF8String
						: "<none>");
		}
	}]=]
      ""
      classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace(
    [=[	// CLASSIX_BUTTON_FEEDBACK_LEGACY_SCOPE
	{
	BOOL classixButtonEvent = NO;
	if (theEvent.window != nil &&
			(theEvent.type == NSLeftMouseDown ||
			 theEvent.type == NSLeftMouseUp)) {
		NSView* contentView = theEvent.window.contentView;
		const BOOL pressed = theEvent.type == NSLeftMouseDown;
		NSButton* hitButton = nil;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			const NSPoint pointInButton =
				[button convertPoint:theEvent.locationInWindow fromView:nil];
			if (NSPointInRect(pointInButton, button.bounds))
				hitButton = button;
		}
		BOOL hasHighlightedButton = NO;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			hasHighlightedButton =
				hasHighlightedButton || [button.cell isHighlighted];
			[button.cell setHighlighted:pressed && button == hitButton];
			[button setNeedsDisplay:YES];
			[button displayIfNeeded];
		}
		classixButtonEvent = hitButton != nil ||
			(!pressed && hasHighlightedButton);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int buttonTraceCount = 0;
			if (buttonTraceCount++ < 32)
				std::fprintf(stderr,
					"CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3 event=%u hit=%s\n",
					static_cast<unsigned int>(theEvent.type),
					hitButton != nil ? NSStringFromClass(hitButton.class).UTF8String
						: "<none>");
		}
	}
	}]=]
    ""
    classix_head_application_text "${classix_head_application_text}")
  if(classix_head_application_text MATCHES
      "CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V4")
    classix_replace(
    [=[	BOOL classixButtonEvent = NO;
	if (theEvent.window != nil &&
			(theEvent.type == NSLeftMouseDown ||
			 theEvent.type == NSLeftMouseUp)) {
		NSView* contentView = theEvent.window.contentView;
		const BOOL pressed = theEvent.type == NSLeftMouseDown;
		NSButton* hitButton = nil;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			const NSPoint pointInButton =
				[button convertPoint:theEvent.locationInWindow fromView:nil];
			if (NSPointInRect(pointInButton, button.bounds))
				hitButton = button;
		}
		BOOL hasHighlightedButton = NO;
		for (NSView* subview in contentView.subviews) {
			if (![subview isKindOfClass:[NSButton class]])
				continue;
			NSButton* button = (NSButton*)subview;
			hasHighlightedButton =
				hasHighlightedButton || [button.cell isHighlighted];
			[button.cell setHighlighted:pressed && button == hitButton];
			[button setNeedsDisplay:YES];
			[button displayIfNeeded];
		}
		classixButtonEvent = hitButton != nil ||
			(!pressed && hasHighlightedButton);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int buttonTraceCount = 0;
			if (buttonTraceCount++ < 32)
				std::fprintf(stderr,
					"CLASSIX_BUTTON_PRESS_FEEDBACK_BOUNDS_V3 event=%u hit=%s\n",
					static_cast<unsigned int>(theEvent.type),
					hitButton != nil ? NSStringFromClass(hitButton.class).UTF8String
						: "<none>");
		}
	}]=]
    ""
    classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace(
    [=[	IPC_PARAM(menuId, uint16_t);
	IPC_PARAM(title, std::string);
	[self expectDone];]=]
    [=[	IPC_PARAM(menuId, uint16_t);
	IPC_PARAM(title, std::string);
	IPC_PARAM(enabled, bool);
	[self expectDone];]=]
    classix_head_application_text "${classix_head_application_text}")
  foreach(classix_menu_item IN ITEMS classixMenu wrappingItem)
    string(REGEX REPLACE
      "(${classix_menu_item}\\.enabled = enabled;\n[\t ]*)+${classix_menu_item}\\.enabled = enabled;"
      "${classix_menu_item}.enabled = enabled;"
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES "${classix_menu_item}\\.enabled = enabled;")
      classix_replace(
        "${classix_menu_item}.tag = menuId;"
        "${classix_menu_item}.tag = menuId;\n\t\t${classix_menu_item}.enabled = enabled;"
        classix_head_application_text "${classix_head_application_text}")
    endif()
    string(REGEX MATCHALL "${classix_menu_item}\\.enabled = enabled;"
      classix_menu_item_enabled "${classix_head_application_text}")
    list(LENGTH classix_menu_item_enabled classix_menu_item_enabled_count)
    set(classix_menu_item_enabled_expected 2)
    if(NOT classix_menu_item_enabled_count EQUAL classix_menu_item_enabled_expected)
      message(FATAL_ERROR
        "Could not normalize Classix ${classix_menu_item} enabled state: found ${classix_menu_item_enabled_count}, expected ${classix_menu_item_enabled_expected}")
    endif()
  endforeach()
  classix_replace(
    [=[-(void)initializeWindowDelegate
{
	if (windowDelegate != nil)
		return;

	CGFloat menubarThickness = NSStatusBar.systemStatusBar.thickness;
	NSRect menuGateRect = NSMakeRect(0, screenBounds.size.height - menubarThickness, screenBounds.size.width, menubarThickness);
	menuGate = [[NSPanel alloc] initWithContentRect:menuGateRect styleMask:NSBorderlessWindowMask backing:NSBackingStoreBuffered defer:NO];
	menuGate.level = NSStatusWindowLevel;
	menuGate.oneShot = YES;
	menuGate.canHide = NO;
	menuGate.ignoresMouseEvents = NO;
	menuGate.alphaValue = 0;
	windowDelegate = [[CXILWindowDelegate alloc] initWithMenuGate:menuGate];
}
]=]
    "" classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "initializeWindowDelegate")
  classix_replace( "\tscreenBounds = NSScreen.mainScreen.frame;\n"
    "" classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "\tCGFloat menubarThickness = NSStatusBar.systemStatusBar.thickness;\n\tNSRect menuGateRect = NSMakeRect(0, screenBounds.size.height - menubarThickness, screenBounds.size.width, menubarThickness);\n\tmenuGate = [[NSPanel alloc] initWithContentRect:menuGateRect styleMask:NSBorderlessWindowMask backing:NSBackingStoreBuffered defer:NO];\n\tmenuGate.level = NSStatusWindowLevel;\n\tmenuGate.oneShot = YES;\n\tmenuGate.canHide = NO;\n\tmenuGate.ignoresMouseEvents = NO;\n\tmenuGate.alphaValue = 0;\n\t\n\twindowDelegate = [[CXILWindowDelegate alloc] initWithMenuGate:menuGate];\n"
    "" classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "-(void)processIPCMessage\n{\n"
    [=[-(void)initializeWindowDelegate
{
	if (windowDelegate != nil)
		return;

	screenBounds = NSScreen.mainScreen.frame;
	CGFloat menubarThickness = NSStatusBar.systemStatusBar.thickness;
	NSRect menuGateRect = NSMakeRect(0, screenBounds.size.height - menubarThickness, screenBounds.size.width, menubarThickness);
	menuGate = [[NSPanel alloc] initWithContentRect:menuGateRect styleMask:NSBorderlessWindowMask backing:NSBackingStoreBuffered defer:NO];
	menuGate.level = NSStatusWindowLevel;
	menuGate.oneShot = YES;
	menuGate.canHide = NO;
	menuGate.ignoresMouseEvents = NO;
	menuGate.alphaValue = 0;
	windowDelegate = [[CXILWindowDelegate alloc] initWithMenuGate:menuGate];
}

-(void)processIPCMessage
{
	[self initializeWindowDelegate];
]=]
    classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "IPC_INDEX(CreateWindow) = @selector(createWindow),"
    "IPC_INDEX(CreateWindow) = @selector(createWindow),\n\tIPC_INDEX(MoveWindow) = @selector(moveWindow),"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "-(void)createWindow\n{\n"
    [=[-(void)moveWindow
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(h, int16_t);
	IPC_PARAM(v, int16_t);
	IPC_PARAM(front, bool);
	[self expectDone];
	if (front) classixOrderGuard.clear();

	NSWindow* window = [windowDelegate windowForKey:key];
	NSAssert(window != nil, @"MoveWindow got an unknown window key");
	NSRect frame = window.frame;
	frame.origin.x = h;
	frame.origin.y = screenBounds.size.height - v - frame.size.height;
	[window setFrame:frame display:YES];
	if (front)
		[window makeKeyAndOrderFront:self];
	[self sendDone:_cmd];
}

-(void)createWindow
{
]=]
    classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace(
    [=[	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace)
		std::fprintf(stderr, "CLASSIX_WINDOW_ORDER move key=0x%08x front=%d\n", key, front);
]=]
    "" classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "setWindowVisibility")
    classix_replace(
      "IPC_INDEX(MoveWindow) = @selector(moveWindow),"
      "IPC_INDEX(MoveWindow) = @selector(moveWindow),\n\tIPC_INDEX(SetWindowVisibility) = @selector(setWindowVisibility),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)createWindow\n{\n"
      [=[-(void)setWindowVisibility
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(visible, bool);
	[self expectDone];

	NSWindow* window = [windowDelegate windowForKey:key];
	NSAssert(window != nil, @"SetWindowVisibility got an unknown window key");
	if (visible)
		[window makeKeyAndOrderFront:self];
	else
		[window orderOut:self];
	[self sendDone:_cmd];
}

-(void)createWindow
{
]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "sendBehind")
    classix_replace(
      "IPC_INDEX(SetWindowVisibility) = @selector(setWindowVisibility),"
      "IPC_INDEX(SetWindowVisibility) = @selector(setWindowVisibility),\n\tIPC_INDEX(SendBehind) = @selector(sendBehind),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)createWindow\n{\n"
      [=[-(void)sendBehind
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(behindKey, uint32_t);
	[self expectDone];

	NSWindow* window = [windowDelegate windowForKey:key];
	NSAssert(window != nil, @"SendBehind got an unknown window key");
	if (behindKey == 0)
	{
		ClassixOrderWindowBehind(window, nil);
	}
	else
	{
		NSWindow* behind = [windowDelegate windowForKey:behindKey];
		NSAssert(behind != nil, @"SendBehind got an unknown behind-window key");
		if (window != behind)
			ClassixOrderWindowBehind(window, behind);
	}
	[self sendDone:_cmd];
}

-(void)createWindow
{
]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "#include \"ClassixWindowOrder.h\"")
    classix_prepend_once(classix_head_application_text "${classix_head_application_text}" "#include \"ClassixWindowOrder.h\"\n")
  endif()
  if(NOT classix_head_application_text MATCHES "ClassixOrderWindowBehind\\(window, behind\\)" AND
     NOT classix_head_application_text MATCHES "ClassixInsertListedWindow\\(windowDelegate, window, behindKey\\)")
    message(FATAL_ERROR "Could not fix Classix SendBehind ordering")
  endif()
  classix_replace(
    [=[	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace)
		std::fprintf(stderr, "CLASSIX_WINDOW_ORDER visibility key=0x%08x visible=%d front=0x%08x\n",
			key, visible, [windowDelegate keyOfFrontWindow]);
]=]
    "" classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "resizeWindow")
    classix_replace(
      "IPC_INDEX(SetWindowVisibility) = @selector(setWindowVisibility),"
      "IPC_INDEX(SetWindowVisibility) = @selector(setWindowVisibility),\n\tIPC_INDEX(ResizeWindow) = @selector(resizeWindow),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)createWindow\n{\n"
      [=[-(void)resizeWindow
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(surfaceId, IOSurfaceID);
	IPC_PARAM(windowRect, InterfaceLib::Rect);
	[self expectDone];

	NSRect frame = [self classicRectToXRect:windowRect];
	IOSurfaceRef surface = IOSurfaceLookup(surfaceId);
	[windowDelegate resizeWindow:key withRect:frame surface:surface];
	IOSurfaceDecrementUseCount(surface);
	[self enqueueUpdateEvent:key];
	[self sendDone:_cmd];
}

-(void)createWindow
{
]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(SetGrowOutline\\)")
    classix_replace(
      "IPC_INDEX(ResizeWindow) = @selector(resizeWindow),"
      "IPC_INDEX(ResizeWindow) = @selector(resizeWindow),\n\tIPC_INDEX(SetGrowOutline) = @selector(setGrowOutline),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)resizeWindow\n{"
      [=[-(void)setGrowOutline
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(width, int16_t);
	IPC_PARAM(height, int16_t);
	IPC_PARAM(visible, bool);
	[self expectDone];
	[windowDelegate setGrowOutline:key width:width height:height visible:visible];
	[self sendDone:_cmd];
}

-(void)resizeWindow
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  string(FIND "${classix_head_application_text}"
    "[window setFrame:frame display:YES];\n\t[windowDelegate updateDockPresentation];\n\tif (front)"
    classix_move_dock_update)
  if(classix_move_dock_update EQUAL -1)
    classix_replace(
      "[window setFrame:frame display:YES];\n\tif (front)"
      "[window setFrame:frame display:YES];\n\t[windowDelegate updateDockPresentation];\n\tif (front)"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  string(FIND "${classix_head_application_text}"
    "[window orderOut:self];\n\t[windowDelegate updateDockPresentation];\n\t[self sendDone:_cmd];"
    classix_visibility_dock_update)
  if(classix_visibility_dock_update EQUAL -1)
    classix_replace(
      "\telse\n\t\t[window orderOut:self];\n\t[self sendDone:_cmd];"
      "\telse\n\t\t[window orderOut:self];\n\t[windowDelegate updateDockPresentation];\n\t[self sendDone:_cmd];"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  string(FIND "${classix_head_application_text}"
    "[windowDelegate resizeWindow:key withRect:frame surface:surface];\n\t[windowDelegate updateDockPresentation];"
    classix_resize_dock_update)
  if(classix_resize_dock_update EQUAL -1)
    classix_replace(
      "[windowDelegate resizeWindow:key withRect:frame surface:surface];"
      "[windowDelegate resizeWindow:key withRect:frame surface:surface];\n\t[windowDelegate updateDockPresentation];"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "setWindowTitle")
    classix_replace(
      "IPC_INDEX(MenuKey) = @selector(menuKey),"
      "IPC_INDEX(MenuKey) = @selector(menuKey),\n\tIPC_INDEX(SetWindowTitle) = @selector(setWindowTitle),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)createWindow\n{\n"
      [=[-(void)setWindowTitle
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(title, std::string);
	[self expectDone];

	NSWindow* window = [windowDelegate windowForKey:key];
	NSAssert(window != nil, @"SetWindowTitle got an unknown window key");
	window.title = [NSString stringWithCString:title.c_str()
		encoding:NSMacOSRomanStringEncoding];
	[self sendDone:_cmd];
}

-(void)createWindow
{
]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
