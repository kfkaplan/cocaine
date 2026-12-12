# ClassixInterfaceHostPanels patches; included in Classix execution order.
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixColorPicker.h"
    "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixColorPicker.h" COPYONLY)
  if(NOT classix_head_application_text MATCHES "ClassixColorPicker.h")
    classix_prepend_once(classix_head_application_text "${classix_head_application_text}" "#include \"ClassixColorPicker.h\"\n")
  endif()
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(ChooseColor\\)")
    classix_replace( "IPC_INDEX(ClearWindowUpdates) = @selector(clearWindowUpdates),"
      "IPC_INDEX(ClearWindowUpdates) = @selector(clearWindowUpdates),\n\tIPC_INDEX(ChooseColor) = @selector(chooseColor),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "\tBOOL isCursorVisible;"
      "\tBOOL isCursorVisible;\n\tBOOL classixColorPickerActive;"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)sendEvent:(NSEvent *)theEvent\n{"
      "-(void)sendEvent:(NSEvent *)theEvent\n{\n\tif (classixColorPickerActive) {\n\t\t[super sendEvent:theEvent];\n\t\treturn;\n\t}"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)receiveNotification:(NSNotification *)notification\n{"
      "-(void)receiveNotification:(NSNotification *)notification\n{\n\tif (classixColorPickerActive) return;"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)clearWindowUpdates\n{"
      [=[-(void)chooseColor
{
	IPC_PARAM(point, InterfaceLib::Point);
	IPC_PARAM(prompt, std::string);
	IPC_PARAM(color, InterfaceLib::RGBColor);
	[self expectDone];
	NSString* text = [[NSString alloc] initWithBytes:prompt.data()
		length:prompt.size() encoding:NSMacOSRomanStringEncoding];
	if (!text)
		[NSException raise:NSInternalInconsistencyException
			format:@"Classix cannot decode the ColorPicker prompt"];
	uint64_t result;
	classixColorPickerActive = YES;
	@try {
		result = ClassixShowColorPicker(text, color.red.Get(), color.green.Get(),
			color.blue.Get(), point.h.Get(), point.v.Get(), screenBounds);
	} @finally {
		classixColorPickerActive = NO;
	}
	channel->Write(result);
	[self sendDone:_cmd];
}

-(void)clearWindowUpdates
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "ClassixShowColorPicker\\(text" OR
     NOT classix_head_application_text MATCHES "if \\(classixColorPickerActive\\)")
    message(FATAL_ERROR "Could not connect Classix ColorPicker dialog")
  endif()
  if(NOT classix_head_application_text MATCHES "const NSPoint target = ClassixPresentPoint")
    classix_replace( "screenBounds.size.height - v - NSMaxY(content)"
      "NSMaxY(screenBounds) - v - NSMaxY(content)"
      classix_head_application_text "${classix_head_application_text}")
    string(REGEX REPLACE "frame\\.origin\\.x \\+= [^\n]*NSMinX\\(content\\);"
      "frame.origin.x += NSMinX(screenBounds) + h - NSMinX(content);"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES
      "frame\\.origin\\.x \\+= NSMinX\\(screenBounds\\) \\+ h - NSMinX\\(content\\);" AND
     NOT classix_head_application_text MATCHES "const NSPoint target = ClassixPresentPoint")
    message(FATAL_ERROR "Could not normalize Classix window content geometry")
  endif()
  if(NOT classix_head_application_text MATCHES "\\[control setEnabled:enabled\\]")
    classix_replace(
      "\t[guestContent addSubview:control];"
      "\t[control setEnabled:enabled];\n\t[guestContent addSubview:control];"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace(
    "if (NSPointInRect(pointInButton, button.bounds))"
    "if (button.enabled && NSPointInRect(pointInButton, button.bounds))"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "\\[control setEnabled:enabled\\]" OR
     NOT classix_head_application_text MATCHES "button.enabled && NSPointInRect")
    message(FATAL_ERROR "Could not patch Classix control enabled state")
  endif()
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixStandardFileUI.cmake")
  foreach(classix_key_definitions IN ITEMS
      "${classix_compat_dir}/InterfaceLib/CommonDefinitions.h"
      "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
    file(READ "${classix_key_definitions}" classix_key_definitions_text)
    if(NOT classix_key_definitions_text MATCHES "GetKeyMap,")
      classix_replace( "\t\tChooseFile,\n\t};" "\t\tChooseFile,\n\t\tGetKeyMap,\n\t};"
        classix_key_definitions_text "${classix_key_definitions_text}")
    endif()
    if(NOT classix_key_definitions_text MATCHES "GetKeyMap,")
      message(FATAL_ERROR "Could not add Classix keyboard state IPC")
    endif()
    file(WRITE "${classix_key_definitions}" "${classix_key_definitions_text}")
  endforeach()
  file(READ "${classix_interface_cpp}" classix_interface_cpp_text)
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(GetKeyMap\\)")
    classix_replace( "IPC_NAME(ChooseFile),"
      "IPC_NAME(ChooseFile),\n\t\tIPC_NAME(GetKeyMap),"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "IPC_NAME\\(GetKeyMap\\)")
    message(FATAL_ERROR "Could not name Classix keyboard state IPC")
  endif()
  file(WRITE "${classix_interface_cpp}" "${classix_interface_cpp_text}")
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(GetKeyMap\\)")
    classix_replace( "IPC_INDEX(ChooseFile) = @selector(chooseFile),"
      "IPC_INDEX(ChooseFile) = @selector(chooseFile),\n\tIPC_INDEX(GetKeyMap) = @selector(getKeyMap),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "\tBOOL classixColorPickerActive;"
      "\tBOOL classixColorPickerActive;\n\tuint8_t classixKeyMap[16];"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)sendEvent:(NSEvent *)theEvent\n{"
      [=[-(void)sendEvent:(NSEvent *)theEvent
{
	if (theEvent.type == NSEventTypeKeyDown || theEvent.type == NSEventTypeKeyUp ||
			theEvent.type == NSEventTypeFlagsChanged) {
		const unsigned code = theEvent.keyCode;
		if (code < 128) {
			const uint8_t mask = uint8_t(1u << (code & 7));
			bool down = theEvent.type == NSEventTypeKeyDown;
			if (theEvent.type == NSEventTypeFlagsChanged) {
				NSEventModifierFlags flag = 0;
				switch (code) {
					case 54: case 55: flag = NSEventModifierFlagCommand; break;
					case 56: case 60: flag = NSEventModifierFlagShift; break;
					case 57: flag = NSEventModifierFlagCapsLock; break;
					case 58: case 61: flag = NSEventModifierFlagOption; break;
					case 59: case 62: flag = NSEventModifierFlagControl; break;
					case 63: flag = NSEventModifierFlagFunction; break;
					default: break;
				}
				if (flag != 0)
					down = (theEvent.modifierFlags & flag) != 0 &&
						!(classixKeyMap[code / 8] & mask);
			}
			if (down) classixKeyMap[code / 8] |= mask;
			else classixKeyMap[code / 8] &= ~mask;
		}
	}]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "-(void)receiveNotification:(NSNotification *)notification\n{"
      [=[-(void)receiveNotification:(NSNotification *)notification
{
	if ([notification.name isEqualToString:NSApplicationDidResignActiveNotification])
		std::memset(classixKeyMap, 0, sizeof classixKeyMap);]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)tellIsMouseDown\n{"
      [=[-(void)getKeyMap
{
	[self expectDone];
	channel->Write(classixKeyMap);
	[self sendDone:_cmd];
}

-(void)tellIsMouseDown
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  classix_replace( "\tuint8_t classixKeyMap[16] = {};"
    "\tuint8_t classixKeyMap[16];"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(GetKeyMap\\)" OR
     NOT classix_head_application_text MATCHES "classixKeyMap\\[16\\]" OR
     NOT classix_head_application_text MATCHES "channel->Write\\(classixKeyMap\\)")
    message(FATAL_ERROR "Could not implement Classix keyboard state IPC")
  endif()
  if(NOT classix_head_application_text MATCHES "classixMenuSelectPending")
    classix_replace( "\tuint8_t classixKeyMap[16];"
      "\tuint8_t classixKeyMap[16];\n\tBOOL classixMenuSelectPending;"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      [=[	if ([notification.name isEqualToString:NSApplicationDidResignActiveNotification])
		std::memset(classixKeyMap, 0, sizeof classixKeyMap);]=]
      [=[	if ([notification.name isEqualToString:NSApplicationDidResignActiveNotification]) {
		std::memset(classixKeyMap, 0, sizeof classixKeyMap);
		for (NSMenuItem* item in self.mainMenu.itemArray)
			[item.submenu cancelTracking];
		[self.mainMenu cancelTracking];
		if (classixMenuSelectPending)
			[self pickMenuItem:nil];
	}]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      [=[-(void)menuSelect
{
	IPC_PARAM(point, InterfaceLib::Point);
	[self expectDone];]=]
      [=[-(void)menuSelect
{
	IPC_PARAM(point, InterfaceLib::Point);
	[self expectDone];
	classixMenuSelectPending = YES;]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      [=[-(void)pickMenuItem:(NSMenuItem*)sender
{
	if (menuGate.ignoresMouseEvents)
	{]=]
      [=[-(void)pickMenuItem:(NSMenuItem*)sender
{
	if (menuGate.ignoresMouseEvents)
	{
		classixMenuSelectPending = NO;]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "classixMenuSelectPending = YES" OR
     NOT classix_head_application_text MATCHES "classixMenuSelectPending = NO" OR
     NOT classix_head_application_text MATCHES "\\[item.submenu cancelTracking\\]")
    message(FATAL_ERROR "Could not implement Classix menu cancellation on deactivation")
  endif()
  if(NOT classix_head_application_text MATCHES "classixDirectMenuSelections")
    classix_replace(
      "\tstd::list<EventRecord> eventQueue;"
      "\tstd::list<EventRecord> eventQueue;\n\tstd::list<std::pair<uint16_t, uint16_t>> classixDirectMenuSelections;"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      "\tclassixMenuSelectPending = YES;"
      [=[	if (!classixDirectMenuSelections.empty()) {
		const auto selection = classixDirectMenuSelections.front();
		classixDirectMenuSelections.pop_front();
		channel->Write(selection.first);
		channel->Write(selection.second);
		[self sendDone:_cmd];
		return;
	}
		classixMenuSelectPending = YES;
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace && *trace != '0')
			std::fprintf(stderr, "CLASSIX_MENU_SELECTION_TRACE begin point=(%d,%d)\n",
				static_cast<int>(point.h.Get()), static_cast<int>(point.v.Get()));]=]
      classix_head_application_text "${classix_head_application_text}")
    classix_replace(
      [=[		menuGate.ignoresMouseEvents = NO;
	}
}

-(void)enqueueUpdateEvent:]=]
      [=[		menuGate.ignoresMouseEvents = NO;
	}
	else if (sender != nil) {
		NSMenuItem* parent = sender.parentItem;
		const NSInteger itemIndex = [parent.submenu indexOfItem:sender];
		if (!parent || itemIndex == NSNotFound)
			[NSException raise:NSInternalInconsistencyException
				format:@"Classix menu selection has no parent"];
		classixDirectMenuSelections.emplace_front(
			static_cast<uint16_t>(parent.tag), static_cast<uint16_t>(itemIndex));
		InterfaceLib::Point location = [self xPointToClassicPoint:NSEvent.mouseLocation];
		location.v = 0;
		EventRecord event = {
			.what = Common::UInt16(static_cast<uint16_t>(EventCode::mouseDown)),
			.when = Common::UInt32(CXILClassicTimeStamp()),
			.where = location,
			.modifiers = Common::UInt16(static_cast<uint16_t>(EventModifierFlags::mouseButtonState)),
			.message = Common::UInt32(0),
		};
		eventQueue.push_front(event);
		[self suggestEventRecord:event];
	}
}

-(void)enqueueUpdateEvent:]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "classixDirectMenuSelections.emplace_front" OR
     NOT classix_head_application_text MATCHES "classixDirectMenuSelections.pop_front")
    message(FATAL_ERROR "Could not bridge direct Classix native menu selections")
  endif()
  if(NOT classix_head_application_text MATCHES "CLASSIX_MENU_SELECTION_TRACE")
    classix_replace(
      [=[-(void)pickMenuItem:(NSMenuItem*)sender
{
	if (menuGate.ignoresMouseEvents)]=]
      [=[-(void)pickMenuItem:(NSMenuItem*)sender
{
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace && *trace != '0')
		std::fprintf(stderr, "CLASSIX_MENU_SELECTION_TRACE result title=%s parent=%ld item=%ld pending=%d gate=%d\n",
			sender.title.UTF8String ?: "<none>", static_cast<long>(sender.parentItem.tag),
			static_cast<long>([sender.parentItem.submenu indexOfItem:sender]),
			classixMenuSelectPending, menuGate.ignoresMouseEvents);
	if (menuGate.ignoresMouseEvents)]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixSaveFileUI.cmake")
  foreach(classix_menu_definitions IN ITEMS
      "${classix_compat_dir}/InterfaceLib/CommonDefinitions.h"
      "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
    file(READ "${classix_menu_definitions}" classix_menu_definitions_text)
    if(NOT classix_menu_definitions_text MATCHES "SetMenuBarHidden,")
      classix_replace( "\t\tChooseSaveFile,\n\t};"
        "\t\tChooseSaveFile,\n\t\tSetMenuBarHidden,\n\t};"
        classix_menu_definitions_text "${classix_menu_definitions_text}")
    endif()
    if(NOT classix_menu_definitions_text MATCHES "SetMenuBarHidden,")
      message(FATAL_ERROR "Could not add Classix menu bar visibility IPC")
    endif()
    file(WRITE "${classix_menu_definitions}" "${classix_menu_definitions_text}")
  endforeach()
  file(READ "${classix_interface_cpp}" classix_menu_interface_text)
  if(NOT classix_menu_interface_text MATCHES "IPC_NAME\\(SetMenuBarHidden\\)")
    classix_replace( "IPC_NAME(ChooseSaveFile),"
      "IPC_NAME(ChooseSaveFile),\n\t\tIPC_NAME(SetMenuBarHidden),"
      classix_menu_interface_text "${classix_menu_interface_text}")
  endif()
  if(NOT classix_menu_interface_text MATCHES "IPC_NAME\\(SetMenuBarHidden\\)")
    message(FATAL_ERROR "Could not name Classix menu bar visibility IPC")
  endif()
  file(WRITE "${classix_interface_cpp}" "${classix_menu_interface_text}")
  if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(SetMenuBarHidden\\)")
    classix_replace( "IPC_INDEX(ChooseSaveFile) = @selector(chooseSaveFile),"
      "IPC_INDEX(ChooseSaveFile) = @selector(chooseSaveFile),\n\tIPC_INDEX(SetMenuBarHidden) = @selector(setMenuBarHidden),"
      classix_head_application_text "${classix_head_application_text}")
    classix_replace( "-(void)setCursorVisibility\n{"
      [=[-(void)setMenuBarHidden
{
	IPC_PARAM(hidden, bool);
	[self expectDone];
	windowDelegate.classixMenuBarHidden = hidden;
	[windowDelegate updateDockPresentation];
	[self sendDone:_cmd];
}

-(void)setCursorVisibility
{]=]
      classix_head_application_text "${classix_head_application_text}")
  endif()
  if(NOT classix_head_application_text MATCHES "windowDelegate.classixMenuBarHidden = hidden")
    message(FATAL_ERROR "Could not connect Classix menu bar visibility IPC")
  endif()
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixNativeFileUI.cmake")
  classix_replace(
    "if (((1 << theEvent.type) & eventMask) == 0)\n\t{"
    "if (((1 << theEvent.type) & eventMask) == 0 &&\n\t\t\t!classixButtonEvent)\n\t{"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace(
    "CGFloat x = point.h;\n\tCGFloat y = screenBounds.size.height - point.v;"
    "CGFloat x = NSMinX(screenBounds) + point.h;\n\tCGFloat y = NSMaxY(screenBounds) - point.v;"
    classix_head_application_text "${classix_head_application_text}")
  if(NOT classix_head_application_text MATCHES "ClassixSnapGuestCoordinate\\(")
    classix_replace(
      "outPoint.h = static_cast<int16_t>(pt.x);\n\toutPoint.v = static_cast<int16_t>(screenBounds.size.height - pt.y);"
      "outPoint.h = static_cast<int16_t>(pt.x - NSMinX(screenBounds));\n\toutPoint.v = static_cast<int16_t>(NSMaxY(screenBounds) - pt.y);"
      classix_head_application_text "${classix_head_application_text}")
  endif()
  file(WRITE "${classix_head_application}" "${classix_head_application_text}")
  file(READ "${classix_head_window_delegate_header}" classix_menu_delegate_header)
  if(NOT classix_menu_delegate_header MATCHES "classixMenuBarHidden")
    classix_replace( "-(void)updateDockPresentation;"
      "@property(nonatomic, assign) BOOL classixMenuBarHidden;\n-(void)updateDockPresentation;"
      classix_menu_delegate_header "${classix_menu_delegate_header}")
  endif()
  file(WRITE "${classix_head_window_delegate_header}" "${classix_menu_delegate_header}")
  file(READ "${classix_head_window_delegate}" classix_head_window_delegate_text)
  if(NOT classix_head_window_delegate_text MATCHES "classixMenuBarHidden, shouldHideDock")
  classix_replace(
    [=[	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	if (shouldHideDock)
		options |= NSApplicationPresentationHideDock;
	else
		options &= ~NSApplicationPresentationHideDock;]=]
    [=[	NSApplicationPresentationOptions options = NSApp.presentationOptions;
	options &= ~(NSApplicationPresentationHideMenuBar | NSApplicationPresentationAutoHideMenuBar |
		NSApplicationPresentationHideDock | NSApplicationPresentationAutoHideDock);
	if (self.classixMenuBarHidden) {
		options |= NSApplicationPresentationHideMenuBar | NSApplicationPresentationHideDock;
	} else if (shouldHideDock) {
		options |= NSApplicationPresentationHideDock;
	}]=]
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  classix_replace(
    "options |= shouldHideDock ? NSApplicationPresentationHideDock : NSApplicationPresentationAutoHideDock;"
    "options |= NSApplicationPresentationHideDock;"
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  endif()
  if(NOT classix_head_window_delegate_text MATCHES "self.classixMenuBarHidden")
    message(FATAL_ERROR "Could not apply Classix menu bar presentation")
  endif()
  classix_replace( "NSPoint location = NSEvent.mouseLocation;"
    "NSPoint location = event.window ? [event.window convertPointToScreen:event.locationInWindow] : event.locationInWindow;"
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  classix_replace(
    [=[		if (NSMinX(newWindowRect) < NSMinX(dragBounds))
			newWindowRect.origin.x = NSMinX(dragBounds);
		if (NSMinY(newWindowRect) < NSMinY(dragBounds))
			newWindowRect.origin.y = NSMinY(dragBounds);
		
		if (NSMaxX(newWindowRect) > NSMaxX(dragBounds))
			newWindowRect.origin.x = NSMaxX(dragBounds) - newWindowRect.size.width;
		if (NSMaxY(newWindowRect) > NSMaxY(dragBounds))
			newWindowRect.origin.y = NSMaxY(dragBounds) - newWindowRect.size.height;]=]
    "\t\tnewWindowRect = ClassixConstrainDragFrame(newWindowRect, dragBounds);"
    classix_head_window_delegate_text "${classix_head_window_delegate_text}")
  if(NOT classix_head_window_delegate_text MATCHES "ClassixConstrainDragFrame")
    message(FATAL_ERROR "Could not constrain oversized Classic window dragging")
  endif()
  file(WRITE "${classix_head_window_delegate}" "${classix_head_window_delegate_text}")
  file(GLOB classix_head_sources CONFIGURE_DEPENDS
    "${classix_SOURCE_DIR}/InterfaceLibHead/*"
    "${classix_SOURCE_DIR}/InterfaceLibHead/en.lproj/*")
  add_custom_command(
    OUTPUT "${classix_head_app}/Contents/MacOS/InterfaceLibHead"
    COMMAND "${classix_xcodebuild}"
      -project "${classix_SOURCE_DIR}/Classix.xcodeproj"
      -scheme InterfaceLibHead -configuration Release
      -derivedDataPath "${classix_head_derived}"
      CODE_SIGNING_ALLOWED=NO MACOSX_DEPLOYMENT_TARGET=14.0 ARCHS=arm64
      CLANG_CXX_LANGUAGE_STANDARD=c++17 build
    DEPENDS ${classix_head_sources} "${CMAKE_SOURCE_DIR}/cmake/ClassixEventQueue.h"
      "${CMAKE_SOURCE_DIR}/cmake/ClassixDialogText.h"
      "${CMAKE_SOURCE_DIR}/src/kernel/classix_dialog_text.h"
      "${classix_SOURCE_DIR}/Classix.xcodeproj/project.pbxproj"
    VERBATIM)
  add_custom_target(classix-interfacelib-head
    DEPENDS "${classix_head_app}/Contents/MacOS/InterfaceLibHead")
