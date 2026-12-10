# Adds a confined Save panel to the Classix UI head (the ChooseSaveFile IPC),
# used by StandardPutFile/SFPutFile and their custom variants.
foreach(classix_save_definitions IN ITEMS
    "${classix_compat_dir}/InterfaceLib/CommonDefinitions.h"
    "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
  file(READ "${classix_save_definitions}" classix_save_definitions_text)
  if(NOT classix_save_definitions_text MATCHES "ChooseSaveFile,")
    classix_replace( "\t\tGetKeyMap,\n\t};" "\t\tGetKeyMap,\n\t\tChooseSaveFile,\n\t};"
      classix_save_definitions_text "${classix_save_definitions_text}")
  endif()
  if(NOT classix_save_definitions_text MATCHES "ChooseSaveFile,")
    message(FATAL_ERROR "Could not add the Classix Save panel IPC")
  endif()
  file(WRITE "${classix_save_definitions}" "${classix_save_definitions_text}")
endforeach()
file(READ "${classix_interface_cpp}" classix_save_interface)
if(NOT classix_save_interface MATCHES "IPC_NAME\\(ChooseSaveFile\\)")
  classix_replace( "IPC_NAME(GetKeyMap),"
    "IPC_NAME(GetKeyMap),\n\t\tIPC_NAME(ChooseSaveFile),"
    classix_save_interface "${classix_save_interface}")
endif()
if(NOT classix_save_interface MATCHES "IPC_NAME\\(ChooseSaveFile\\)")
  message(FATAL_ERROR "Could not name the Classix Save panel IPC")
endif()
file(WRITE "${classix_interface_cpp}" "${classix_save_interface}")
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixSaveFile.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixSaveFile.h" COPYONLY)
if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(ChooseSaveFile\\)")
  classix_replace( "#include \"ClassixStandardFile.h\"\n"
    "#include \"ClassixStandardFile.h\"\n#include \"ClassixSaveFile.h\"\n"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace( "IPC_INDEX(GetKeyMap) = @selector(getKeyMap),"
    "IPC_INDEX(GetKeyMap) = @selector(getKeyMap),\n\tIPC_INDEX(ChooseSaveFile) = @selector(chooseSaveFile),"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace( "-(void)chooseFile\n{"
    [=[-(void)chooseSaveFile
{
	IPC_PARAM(point, uint32_t);
	IPC_PARAM(prompt, std::string);
	IPC_PARAM(folder, std::string);
	IPC_PARAM(suggested, std::string);
	IPC_PARAM(count, uint32_t);
	if (count > 10000 || suggested.size() > 255) { [self terminate:self]; return; }
	std::vector<std::string> labels;
	labels.reserve(count);
	for (uint32_t index = 0; index < count; ++index) {
		IPC_PARAM(label, std::string);
		if (label.size() > 32) { [self terminate:self]; return; }
		labels.push_back(std::move(label));
	}
	[self expectDone];
	ClassixSaveFileReply result{};
	classixColorPickerActive = YES;
	@try {
		result = ClassixShowSaveFile(point, prompt, folder, suggested, labels, screenBounds);
	} @finally {
		classixColorPickerActive = NO;
	}
	channel->Write(result);
	[self sendDone:_cmd];
}

-(void)chooseFile
{]=]
    classix_head_application_text "${classix_head_application_text}")
endif()
if(NOT classix_head_application_text MATCHES "ClassixShowSaveFile\\(point" OR
   NOT classix_head_application_text MATCHES "#include \"ClassixSaveFile.h\"" OR
   NOT classix_head_application_text MATCHES "IPC_INDEX\\(ChooseSaveFile\\)")
  message(FATAL_ERROR "Could not connect the Classix Save panel")
endif()
