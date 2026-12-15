# ClassixInterfaceHostDelegate patches; included in Classix execution order.
  set(classix_ui_channel_cpp "${classix_compat_dir}/InterfaceLib/UIChannel.cpp")
  file(READ "${classix_ui_channel_cpp}" classix_ui_channel_text)
  classix_replace( "readFd.str().c_str(), writeFd.str().c_str(), nullptr)"
    "readFd.str().c_str(), writeFd.str().c_str(), dockName.c_str(), nullptr)"
    classix_ui_channel_text "${classix_ui_channel_text}")
  if(NOT classix_ui_channel_text MATCHES "writeFd.str\\(\\).c_str\\(\\), dockName.c_str\\(\\)")
    message(FATAL_ERROR "Could not forward the Classic application path to InterfaceLibHead")
  endif()
  # The head's path and arguments are worked out before fork: the child of a
  # threaded process may only exec. CoreFoundation in the child crashed
  # ("multi-threaded process forked") whenever another thread held a lock
  # it needed, and the parent then read a closed pipe.
  classix_replace(
    "\tvoid LaunchHead(const std::string& dockName, int readPipe, int writePipe) noexcept\n"
    "\tstruct HeadCommand { std::string path, readFd, writeFd, dockName; };\n\n\tHeadCommand MakeHeadCommand(const std::string& dockName, int readPipe, int writePipe)\n"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace(
    "\t\texecl(processPath.str().c_str(),\n\t\t\t  processPath.str().c_str(), readFd.str().c_str(), writeFd.str().c_str(), dockName.c_str(), nullptr);\n"
    "\t\tCFRelease(url);\n\t\treturn {processPath.str(), readFd.str(), writeFd.str(), dockName};\n"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace(
    "\t\thead = fork();\n"
    "\t\tconst HeadCommand command = MakeHeadCommand(dockName, write.read, read.write);\n\t\thead = fork();\n"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace(
    "\t\t\tLaunchHead(dockName, write.read, read.write);\n"
    "\t\t\texecl(command.path.c_str(), command.path.c_str(), command.readFd.c_str(),\n\t\t\t\tcommand.writeFd.c_str(), command.dockName.c_str(), nullptr);\n\t\t\t_exit(127);\n"
    classix_ui_channel_text "${classix_ui_channel_text}")
  if(NOT classix_ui_channel_text MATCHES "MakeHeadCommand\\(dockName, write.read")
    message(FATAL_ERROR "Could not move InterfaceLibHead's launch work before fork")
  endif()
  file(WRITE "${classix_ui_channel_cpp}" "${classix_ui_channel_text}")
  set(classix_head_main "${classix_SOURCE_DIR}/InterfaceLibHead/main.m")
  file(READ "${classix_head_main}" classix_head_main_text)
  if(NOT classix_head_main_text MATCHES "cocaine_host_identity_prepare")
    classix_replace( "#import \"CXILApplication.h\""
      "#import \"CXILApplication.h\"\n#import <dlfcn.h>"
      classix_head_main_text "${classix_head_main_text}")
    classix_replace(
      "\t[CXILApplication sharedApplication];\n\treturn NSApplicationMain(argc, argv);"
      [=[	@autoreleasepool {
		void* identity = NULL;
		void (*apply)(void*) = NULL;
		void (*dispose)(void*) = NULL;
		if (argc == 4) {
			NSString* executable = [NSString stringWithUTF8String:argv[0]];
			NSString* library = [[executable.stringByDeletingLastPathComponent
				stringByDeletingLastPathComponent]
				stringByAppendingPathComponent:@"Frameworks/libclassix-host-identity.dylib"];
			void* handle = dlopen(library.fileSystemRepresentation, RTLD_NOW | RTLD_LOCAL);
			void* (*prepare)(const char*) = handle ? dlsym(handle, "cocaine_host_identity_prepare") : NULL;
			apply = handle ? dlsym(handle, "cocaine_host_identity_apply") : NULL;
			dispose = handle ? dlsym(handle, "cocaine_host_identity_dispose") : NULL;
			if (prepare && apply && dispose)
				identity = prepare(argv[3]);
			else
				NSLog(@"cocaine: cannot load Classic Dock identity helper: %s", dlerror());
		}
		[CXILApplication sharedApplication];
		if (identity) {
			apply(identity);
			[[NSNotificationCenter defaultCenter]
				addObserverForName:NSApplicationWillTerminateNotification object:nil queue:nil
				usingBlock:^(NSNotification* notification) { dispose(identity); }];
		}
		return NSApplicationMain(argc, argv);
	}]=]
      classix_head_main_text "${classix_head_main_text}")
  endif()
  if(NOT classix_head_main_text MATCHES "cocaine_host_identity_prepare")
    message(FATAL_ERROR "Could not install Classic Dock identity initialization")
  endif()
  if(NOT classix_head_main_text MATCHES "cocaineGuestBundleInfo")
    classix_replace(
      "\t\t[CXILApplication sharedApplication];"
      [=[		if (identity) {
			NSString* cocaineGuestName = NSRunningApplication.currentApplication.localizedName;
			CFMutableDictionaryRef cocaineGuestBundleInfo =
				CFBundleGetInfoDictionary(CFBundleGetMainBundle());
			if (cocaineGuestName.length && cocaineGuestBundleInfo) {
				CFDictionarySetValue(cocaineGuestBundleInfo, CFSTR("CFBundleName"),
					(__bridge CFStringRef)cocaineGuestName);
				CFDictionarySetValue(cocaineGuestBundleInfo, CFSTR("CFBundleDisplayName"),
					(__bridge CFStringRef)cocaineGuestName);
				NSProcessInfo.processInfo.processName = cocaineGuestName;
			} else {
				NSLog(@"cocaine: cannot configure the Classic AppKit bundle name");
			}
		}
		[CXILApplication sharedApplication];]=]
      classix_head_main_text "${classix_head_main_text}")
  endif()
  if(NOT classix_head_main_text MATCHES "cocaineGuestBundleInfo")
    message(FATAL_ERROR "Could not configure the Classix AppKit bundle name")
  endif()
  file(WRITE "${classix_head_main}" "${classix_head_main_text}")
  set(classix_head_window_delegate_header
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILWindowDelegate.h")
  file(READ "${classix_head_window_delegate_header}"
    classix_head_window_delegate_header_text)
  string(REGEX REPLACE
    "${classix_window_selector_pattern};"
    "${classix_window_selector_end};"
    classix_head_window_delegate_header_text
    "${classix_head_window_delegate_header_text}")
  string(FIND "${classix_head_window_delegate_header_text}" "${classix_window_selector_end};"
    classix_window_selector_declaration)
  if(classix_window_selector_declaration EQUAL -1)
    message(FATAL_ERROR "Could not declare the Classix window definition selector")
  endif()
  if(NOT classix_head_window_delegate_header_text MATCHES "resizeWindow:")
    classix_replace(
      "-(void)createDialog:(uint32_t)key withRect:(NSRect)rect title:(NSString*)title visible:(BOOL)visible;"
      "-(void)createDialog:(uint32_t)key withRect:(NSRect)rect title:(NSString*)title visible:(BOOL)visible;\n-(void)resizeWindow:(uint32_t)key withRect:(NSRect)rect surface:(IOSurfaceRef)surface;"
      classix_head_window_delegate_header_text
      "${classix_head_window_delegate_header_text}")
  endif()
  if(NOT classix_head_window_delegate_header_text MATCHES "setGrowOutline:")
    classix_replace(
      "-(void)destroyWindow:(uint32_t)windowID;"
      "-(void)setGrowOutline:(uint32_t)key width:(int16_t)width height:(int16_t)height visible:(BOOL)visible;\n-(void)destroyWindow:(uint32_t)windowID;"
      classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}")
  endif()
  if(NOT classix_head_window_delegate_header_text MATCHES "setWindowDecoration:")
    classix_prepend_once(classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}" "namespace InterfaceLib { struct Rect; }\n")
    classix_replace( "-(NSWindow*)windowForKey:(uint32_t)key;"
      "-(NSWindow*)windowForKey:(uint32_t)key;\n-(NSRect)contentRectOfWindow:(NSWindow*)window;\n-(NSView*)guestContentOfWindow:(NSWindow*)window;\n-(void)setWindowDecoration:(uint32_t)key surface:(IOSurfaceRef)surface bounds:(InterfaceLib::Rect)bounds;"
      classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}")
  endif()
  if(NOT classix_head_window_delegate_header_text MATCHES "updateDockPresentation")
    classix_replace(
      "-(void)destroyWindow:(uint32_t)windowID;"
      "-(void)updateDockPresentation;\n-(void)destroyWindow:(uint32_t)windowID;"
      classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}")
  endif()
  file(WRITE "${classix_head_window_delegate_header}"
    "${classix_head_window_delegate_header_text}")
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixScreenCompositor.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixScreenCompositor.h" COPYONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixScreenSurface.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixScreenSurface.h" COPYONLY)
  set(classix_surface_header "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.h")
  file(READ "${classix_surface_header}" classix_surface_header_text)
  if(NOT classix_surface_header_text MATCHES "classixSurface")
    classix_replace( "@end"
      "-(IOSurfaceRef)classixSurface;\n\n@end"
      classix_surface_header_text "${classix_surface_header_text}")
    file(WRITE "${classix_surface_header}" "${classix_surface_header_text}")
  endif()
  file(READ "${classix_head_surface_view}" classix_head_surface_view_text)
  if(NOT classix_head_surface_view_text MATCHES "classixSurface")
    classix_replace( "-(BOOL)wantsDefaultClipping"
      "-(IOSurfaceRef)classixSurface { return surface; }\n\n-(BOOL)wantsDefaultClipping"
      classix_head_surface_view_text "${classix_head_surface_view_text}")
  endif()
  classix_replace(
    "\tsize_t width = (size_t)bounds.size.width;\n\tsize_t height = (size_t)bounds.size.height;\n\tsurfaceContext = CGBitmapContextCreate(buffer, width, height, 8, width * 4, rgb, kCGImageAlphaNoneSkipFirst);"
    "\tsize_t width = IOSurfaceGetWidth(surface);\n\tsize_t height = IOSurfaceGetHeight(surface);\n\tsurfaceContext = CGBitmapContextCreate(buffer, width, height, 8, IOSurfaceGetBytesPerRow(surface), rgb, kCGImageAlphaNoneSkipFirst);"
    classix_head_surface_view_text "${classix_head_surface_view_text}")
  file(WRITE "${classix_head_surface_view}" "${classix_head_surface_view_text}")
  file(READ "${classix_head_window_delegate}" classix_head_window_delegate_text)
  if(NOT classix_head_window_delegate_text MATCHES "ClassixScreenSurface.h")
    classix_replace( "#include \"ClassixWindowFrame.h\""
      "#include \"ClassixWindowFrame.h\"\n#include \"ClassixScreenSurface.h\""
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace( "\tNSMutableDictionary* windows;"
      "\tNSMutableDictionary* windows;\n\tNSMutableDictionary* screenPorts;"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace( "\twindows = [NSMutableDictionary dictionary];"
      "\twindows = [NSMutableDictionary dictionary];\n\tscreenPorts = [NSMutableDictionary dictionary];"
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    classix_replace( "-(void)setDirtyRect:(CGRect)rect inWindow:(uint32_t)key"
      [=[-(BOOL)registerScreenPort:(uint32_t)key surface:(IOSurfaceRef)surface
{
	if (!surface || screenPorts[@(key)])
		return NO;
	CFRetain(surface);
	screenPorts[@(key)] = [NSValue valueWithPointer:surface];
	if (![self prepareScreenPort:key]) {
		[screenPorts removeObjectForKey:@(key)];
		CFRelease(surface);
		return NO;
	}
	return YES;
}

-(BOOL)isScreenPort:(uint32_t)key
{
	return screenPorts[@(key)] != nil;
}

-(BOOL)prepareScreenPort:(uint32_t)key
{
	IOSurfaceRef surface = (IOSurfaceRef)[screenPorts[@(key)] pointerValue];
	if (!surface)
		return NO;
	return ClassixCompositeSurface(windows, surface, ClassixDesktopBounds(),
		CGRectMake(0, 0, IOSurfaceGetWidth(surface), IOSurfaceGetHeight(surface)), false);
}

-(BOOL)publishScreenPort:(uint32_t)key dirty:(CGRect)dirty
{
	IOSurfaceRef surface = (IOSurfaceRef)[screenPorts[@(key)] pointerValue];
	return surface && ClassixCompositeSurface(windows, surface,
		ClassixDesktopBounds(), dirty, true);
}

-(BOOL)refreshScreenPorts
{
	if (screenPorts.count == 0)
		return YES;
	return [self prepareScreenPort:[screenPorts.allKeys.firstObject unsignedIntValue]];
}

-(void)unregisterScreenPort:(uint32_t)key
{
	IOSurfaceRef surface = (IOSurfaceRef)[screenPorts[@(key)] pointerValue];
	if (!surface)
		[NSException raise:NSInternalInconsistencyException format:@"Unknown Classix screen port %u", key];
	[screenPorts removeObjectForKey:@(key)];
	CFRelease(surface);
}

-(void)dealloc
{
	for (NSValue* value in screenPorts.allValues)
		CFRelease((IOSurfaceRef)value.pointerValue);
}

-(void)setDirtyRect:(CGRect)rect inWindow:(uint32_t)key]=]
      classix_head_window_delegate_text "${classix_head_window_delegate_text}")
    file(WRITE "${classix_head_window_delegate}" "${classix_head_window_delegate_text}")
  endif()
  string(REPLACE
    "ClassixScreenDirtyForWindow(ClassixContentRect(window), desktop, dirty)"
    "ClassixScreenDirtyForWindow(ClassixUnpresentRect(ClassixContentRect(window)), desktop, dirty)"
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  classix_replace(
    [=[-(BOOL)refreshScreenPorts
{
	if (screenPorts.count == 0)
		return YES;
	return [self prepareScreenPort:[screenPorts.allKeys.firstObject unsignedIntValue]];
}]=]
    [=[-(BOOL)refreshScreenPorts:(CGRect)dirty inWindow:(uint32_t)key
{
	if (screenPorts.count == 0)
		return YES;
	NSWindow* window = windows[@(key)];
	IOSurfaceRef surface = (IOSurfaceRef)[screenPorts[screenPorts.allKeys.firstObject] pointerValue];
	if (!window || !surface)
		return NO;
	const NSRect desktop = ClassixDesktopBounds();
	const CGRect screenDirty = ClassixScreenDirtyForWindow(ClassixUnpresentRect(ClassixContentRect(window)), desktop, dirty);
	return ClassixCompositeSurface(windows, surface, desktop, screenDirty, false);
}]=]
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  if(NOT classix_head_window_delegate_text MATCHES "refreshScreenPorts:\\(CGRect\\)dirty inWindow:")
    message(FATAL_ERROR "Could not limit Classix screen refresh to the changed window area")
  endif()
  file(WRITE "${classix_head_window_delegate}" "${classix_head_window_delegate_text}")
  file(READ "${classix_head_window_delegate_header}" classix_head_window_delegate_header_text)
  if(NOT classix_head_window_delegate_header_text MATCHES "registerScreenPort:")
    classix_replace( "-(void)setDirtyRect:(CGRect)rect inWindow:(uint32_t)key;"
      "-(void)setDirtyRect:(CGRect)rect inWindow:(uint32_t)key;\n-(BOOL)registerScreenPort:(uint32_t)key surface:(IOSurfaceRef)surface;\n-(BOOL)isScreenPort:(uint32_t)key;\n-(BOOL)prepareScreenPort:(uint32_t)key;\n-(BOOL)publishScreenPort:(uint32_t)key dirty:(CGRect)dirty;\n-(BOOL)refreshScreenPorts;\n-(void)unregisterScreenPort:(uint32_t)key;"
      classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}")
  endif()
  if(NOT classix_head_window_delegate_header_text MATCHES "replaceScreenPortsSurface:")
    classix_replace(
      "-(void)unregisterScreenPort:(uint32_t)key;"
      "-(void)unregisterScreenPort:(uint32_t)key;\n-(BOOL)replaceScreenPortsSurface:(IOSurfaceRef)surface;"
      classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}")
  endif()
  file(READ "${classix_head_window_delegate}" classix_head_window_delegate_text)
  if(NOT classix_head_window_delegate_text MATCHES "replaceScreenPortsSurface:")
      classix_replace(
        "-(void)unregisterScreenPort:(uint32_t)key\n{"
        [=[-(BOOL)replaceScreenPortsSurface:(IOSurfaceRef)surface
{
	if (!surface) return NO;
	NSDictionary* previous = [screenPorts copy];
	for (NSNumber* key in previous) {
		CFRetain(surface);
		screenPorts[key] = [NSValue valueWithPointer:surface];
	}
	BOOL success = screenPorts.count == 0 ||
		[self prepareScreenPort:[screenPorts.allKeys.firstObject unsignedIntValue]];
	if (!success) {
		for (NSNumber* key in previous) {
			CFRelease((IOSurfaceRef)[screenPorts[key] pointerValue]);
			screenPorts[key] = previous[key];
		}
		return NO;
	}
	for (NSValue* value in previous.allValues)
		CFRelease((IOSurfaceRef)value.pointerValue);
	return YES;
}

-(void)unregisterScreenPort:(uint32_t)key
{]=]
        classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  file(WRITE "${classix_head_window_delegate}" "${classix_head_window_delegate_text}")
  classix_replace( "-(BOOL)refreshScreenPorts;"
    "-(BOOL)refreshScreenPorts:(CGRect)dirty inWindow:(uint32_t)key;"
    classix_head_window_delegate_header_text "${classix_head_window_delegate_header_text}")
  file(WRITE "${classix_head_window_delegate_header}" "${classix_head_window_delegate_header_text}")
  file(READ "${classix_head_application}" classix_head_application_text)
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(RegisterScreenPort\\)")
    classix_replace( "IPC_INDEX(SetWindowDecoration) = @selector(setWindowDecoration),"
      "IPC_INDEX(SetWindowDecoration) = @selector(setWindowDecoration),\n\tIPC_INDEX(RegisterScreenPort) = @selector(registerScreenPort),\n\tIPC_INDEX(PrepareScreenPort) = @selector(prepareScreenPort),\n\tIPC_INDEX(UnregisterScreenPort) = @selector(unregisterScreenPort),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)setDirtyRect\n{"
      [=[-(void)registerScreenPort
{
	IPC_PARAM(key, uint32_t);
	IPC_PARAM(surfaceId, IOSurfaceID);
	[self expectDone];
	IOSurfaceRef surface = IOSurfaceLookup(surfaceId);
	bool success = surface && [windowDelegate registerScreenPort:key surface:surface];
	if (surface) CFRelease(surface);
	channel->Write(success);
	[self sendDone:_cmd];
}

-(void)prepareScreenPort
{
	IPC_PARAM(key, uint32_t);
	[self expectDone];
	bool success = [windowDelegate prepareScreenPort:key];
	channel->Write(success);
	[self sendDone:_cmd];
}

-(void)unregisterScreenPort
{
	IPC_PARAM(key, uint32_t);
	[self expectDone];
	[windowDelegate unregisterScreenPort:key];
	[self sendDone:_cmd];
}

-(void)setDirtyRect
{]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "\tdirtyRects.insert(std::make_pair(key, dirtyRect));"
      [=[	if ([windowDelegate isScreenPort:key]) {
		if (![windowDelegate publishScreenPort:key dirty:dirtyRect])
			[NSException raise:NSInternalInconsistencyException format:@"Classix screen port %u could not be published", key];
	} else {
		dirtyRects.insert(std::make_pair(key, dirtyRect));
		if ([windowDelegate windowForKey:key] && ![windowDelegate refreshScreenPorts])
			[NSException raise:NSInternalInconsistencyException format:@"Classix screen surface could not be refreshed"];
	}]=]
      classix_head_application_text "${classix_head_application_text}")
    file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES
      "\\[windowDelegate setDirtyRect:dirtyRect inWindow:key\\]")
    classix_replace(
      "\t\tdirtyRects.insert(std::make_pair(key, dirtyRect));"
      "\t\tdirtyRects.insert(std::make_pair(key, dirtyRect));\n\t\t[windowDelegate setDirtyRect:dirtyRect inWindow:key];"
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES
        "\\[windowDelegate setDirtyRect:dirtyRect inWindow:key\\]")
      message(FATAL_ERROR "Could not connect Classix window drawing to display invalidation")
    endif()
    file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  endif()
  classix_replace( "[windowDelegate refreshScreenPorts]"
    "[windowDelegate refreshScreenPorts:dirtyRect inWindow:key]"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "refreshScreenPorts:dirtyRect inWindow:key")
    message(FATAL_ERROR "Could not pass Classix window damage to screen refresh")
  endif()
  file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "publishScreenPort:key dirty:dirtyRect" OR
     NOT classix_head_window_delegate_text MATCHES "ClassixCompositeSurface")
    message(FATAL_ERROR "Could not connect Classix screen port compositing")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(InvalidateWindow\\)")
    classix_replace( "IPC_INDEX(UnregisterScreenPort) = @selector(unregisterScreenPort),"
      "IPC_INDEX(UnregisterScreenPort) = @selector(unregisterScreenPort),\n\tIPC_INDEX(InvalidateWindow) = @selector(invalidateWindow),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)setDirtyRect\n{"
      [=[-(void)invalidateWindow
{
	IPC_PARAM(key, uint32_t);
	[self expectDone];
	if (![windowDelegate windowForKey:key])
		[NSException raise:NSInternalInconsistencyException format:@"Cannot invalidate unknown Classix window %u", key];
	bool queued = false;
	for (const EventRecord& event : eventQueue)
		if (event.what.Get() == static_cast<uint16_t>(EventCode::updateEvent) &&
				event.message.Get() == key) {
			queued = true;
			break;
		}
	if (!queued)
		[self enqueueUpdateEvent:key];
	[self sendDone:_cmd];
}

-(void)setDirtyRect
{]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "\t[windowDelegate destroyWindow:key];"
      [=[	eventQueue.remove_if([key](const EventRecord& event) {
		return event.what.Get() == static_cast<uint16_t>(EventCode::updateEvent) &&
			event.message.Get() == key;
	});
	[windowDelegate destroyWindow:key];]=]
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES "Cannot invalidate unknown Classix window" OR
       NOT classix_head_application_text MATCHES "eventQueue.remove_if")
      message(FATAL_ERROR "Could not connect Classix window invalidation IPC")
    endif()
    file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(ClearWindowUpdates\\)")
    classix_replace( "IPC_INDEX(InvalidateWindow) = @selector(invalidateWindow),"
      "IPC_INDEX(InvalidateWindow) = @selector(invalidateWindow),\n\tIPC_INDEX(ClearWindowUpdates) = @selector(clearWindowUpdates),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)invalidateWindow\n{"
      [=[-(void)clearWindowUpdates
{
	IPC_PARAM(key, uint32_t);
	[self expectDone];
	ClassixClearWindowUpdates(eventQueue, key,
		[](const EventRecord& event) { return event.what.Get(); },
		[](const EventRecord& event) { return event.message.Get(); });
	[self sendDone:_cmd];
}

-(void)invalidateWindow
{]=]
      classix_head_application_text "${classix_head_application_text}")
    string(FIND "${classix_head_application_text}" "-(void)discardNextEvent\n{" classix_dequeue_start)
    if(classix_dequeue_start EQUAL -1)
      message(FATAL_ERROR "Could not find Classix discardNextEvent")
    endif()
    string(SUBSTRING "${classix_head_application_text}" ${classix_dequeue_start} -1 classix_dequeue_tail)
    string(FIND "${classix_dequeue_tail}" "\t[self sendDone:_cmd];" classix_dequeue_end)
    if(classix_dequeue_end EQUAL -1)
      message(FATAL_ERROR "Could not find the end of Classix discardNextEvent")
    endif()
    string(SUBSTRING "${classix_head_application_text}" 0 ${classix_dequeue_start} classix_dequeue_prefix)
    string(SUBSTRING "${classix_dequeue_tail}" ${classix_dequeue_end} -1 classix_dequeue_suffix)
    set(classix_head_application_text "${classix_dequeue_prefix}-(void)discardNextEvent\n{\n\tIPC_PARAM(desiredEvent, uint16_t);\n\t[self expectDone];\n\tClassixDequeueEvent(eventQueue, desiredEvent,\n\t\t[](const EventRecord& event) { return event.what.Get(); });\n${classix_dequeue_suffix}")
    if(NOT classix_head_application_text MATCHES "ClassixClearWindowUpdates\\(eventQueue" OR
       NOT classix_head_application_text MATCHES "ClassixDequeueEvent\\(eventQueue")
      message(FATAL_ERROR "Could not connect Classix update event lifecycle")
    endif()
    file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "classixEventIsEligible:")
    classix_replace(
      [=[-(BOOL)suggestEventRecord:(const EventRecord &)record
{]=]
      [=[-(BOOL)classixEventIsEligible:(const EventRecord &)record
{
	if (record.what.Get() != static_cast<uint16_t>(EventCode::updateEvent))
		return YES;
	NSWindow* window = [windowDelegate windowForKey:record.message.Get()];
	if (window == nil)
		[NSException raise:NSInternalInconsistencyException
			format:@"Update event references unknown Classix window %u",
			record.message.Get()];
	return window.isVisible;
}

-(BOOL)suggestEventRecord:(const EventRecord &)record
{
	if (![self classixEventIsEligible:record])
		return NO;]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      [=[ClassixDequeueEvent(eventQueue, desiredEvent,
		[](const EventRecord& event) { return event.what.Get(); });]=]
      [=[ClassixDequeueEvent(eventQueue, desiredEvent,
		[](const EventRecord& event) { return event.what.Get(); },
		[self](const EventRecord& event) { return [self classixEventIsEligible:event]; });]=]
      classix_head_application_text "${classix_head_application_text}")
    if(NOT classix_head_application_text MATCHES "\\[self classixEventIsEligible:event\\]" OR
       NOT classix_head_application_text MATCHES "\\[self classixEventIsEligible:record\\]")
      message(FATAL_ERROR "Could not filter hidden Classix window updates")
    endif()
    file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  endif()
  classix_replace(
    "return window != nil && window.isVisible;"
    [=[if (window == nil)
		[NSException raise:NSInternalInconsistencyException
			format:@"Update event references unknown Classix window %u",
			record.message.Get()];
	return window.isVisible;]=]
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "Update event references unknown Classix window")
    message(FATAL_ERROR "Could not validate Classix window update events")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_PARAM\\(classicDragStart, InterfaceLib::Point\\)")
    classix_replace( "IPC_PARAM(classicDragBounds, InterfaceLib::Rect);"
      "IPC_PARAM(classicDragBounds, InterfaceLib::Rect);\n\tIPC_PARAM(classicDragStart, InterfaceLib::Point);"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "mouseLocation:NSEvent.mouseLocation dragBounds:dragBounds"
      "mouseLocation:[self classicPointToXPoint:classicDragStart] dragBounds:dragBounds"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "classicPointToXPoint:classicDragStart")
    message(FATAL_ERROR "Could not receive the Classic drag start point")
  endif()
