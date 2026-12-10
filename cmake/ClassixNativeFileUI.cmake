foreach(classix_native_definitions IN ITEMS
    "${classix_compat_dir}/InterfaceLib/CommonDefinitions.h"
    "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
  file(READ "${classix_native_definitions}" classix_native_definitions_text)
  if(NOT classix_native_definitions_text MATCHES "ChooseNativeFile,")
    classix_replace( "\t\tSetMenuBarHidden,\n\t};"
      "\t\tSetMenuBarHidden,\n\t\tChooseNativeFile,\n\t};"
      classix_native_definitions_text "${classix_native_definitions_text}")
  endif()
  if(NOT classix_native_definitions_text MATCHES "ChooseNativeFile,")
    message(FATAL_ERROR "Could not add native Classic file panel IPC")
  endif()
  file(WRITE "${classix_native_definitions}" "${classix_native_definitions_text}")
endforeach()
file(READ "${classix_interface_cpp}" classix_native_interface)
if(NOT classix_native_interface MATCHES "IPC_NAME\\(ChooseNativeFile\\)")
  classix_replace( "IPC_NAME(SetMenuBarHidden),"
    "IPC_NAME(SetMenuBarHidden),\n\t\tIPC_NAME(ChooseNativeFile),"
    classix_native_interface "${classix_native_interface}")
endif()
if(NOT classix_native_interface MATCHES "IPC_NAME\\(ChooseNativeFile\\)")
  message(FATAL_ERROR "Could not name native Classic file panel IPC")
endif()
file(WRITE "${classix_interface_cpp}" "${classix_native_interface}")
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixNativeFile.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixNativeFile.h" COPYONLY)
if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(ChooseNativeFile\\)")
  classix_prepend_once(classix_head_application_text "${classix_head_application_text}" "#include \"ClassixNativeFile.h\"\n")
  classix_replace( "IPC_INDEX(SetMenuBarHidden) = @selector(setMenuBarHidden),"
    "IPC_INDEX(SetMenuBarHidden) = @selector(setMenuBarHidden),\n\tIPC_INDEX(ChooseNativeFile) = @selector(chooseNativeFile),"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace( "-(void)chooseSaveFile\n{"
    [=[-(void)chooseNativeFile
{
	IPC_PARAM(save, bool);
	IPC_PARAM(prompt, std::string);
	IPC_PARAM(directory, std::string);
	IPC_PARAM(suggested, std::string);
	IPC_PARAM(error, std::string);
	if (prompt.size() > 255 || directory.size() >= 4096 ||
	    suggested.size() > 255 || error.size() > 1024) { [self terminate:self]; return; }
	[self expectDone];
	ClassixNativeFileReply result{};
	classixColorPickerActive = YES;
	@try {
		result = ClassixShowNativeFile(save, prompt, directory, suggested, error, 31);
	} @finally {
		classixColorPickerActive = NO;
	}
	channel->Write(result);
	[self sendDone:_cmd];
}

-(void)chooseSaveFile
{]=]
    classix_head_application_text "${classix_head_application_text}")
endif()
if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(ChooseNativeFile\\)" OR
   NOT classix_head_application_text MATCHES "ClassixShowNativeFile\\(save")
  message(FATAL_ERROR "Could not connect native Classic file panel")
endif()
