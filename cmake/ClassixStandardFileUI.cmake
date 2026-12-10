foreach(classix_sf_definitions IN ITEMS
    "${classix_compat_dir}/InterfaceLib/CommonDefinitions.h"
    "${classix_SOURCE_DIR}/InterfaceLib/CommonDefinitions.h")
  file(READ "${classix_sf_definitions}" classix_sf_definitions_text)
  if(NOT classix_sf_definitions_text MATCHES "ChooseFile,")
    classix_replace( "\t\tDialogTextEdit,\n\t};"
      "\t\tDialogTextEdit,\n\t\tChooseFile,\n\t};"
      classix_sf_definitions_text "${classix_sf_definitions_text}")
  endif()
  if(NOT classix_sf_definitions_text MATCHES "ChooseFile,")
    message(FATAL_ERROR "Could not add Classix Standard File IPC")
  endif()
  file(WRITE "${classix_sf_definitions}" "${classix_sf_definitions_text}")
endforeach()
file(READ "${classix_interface_cpp}" classix_sf_interface)
if(NOT classix_sf_interface MATCHES "IPC_NAME\\(ChooseFile\\)")
  classix_replace( "IPC_NAME(DialogTextEdit),"
    "IPC_NAME(DialogTextEdit),\n\t\tIPC_NAME(ChooseFile),"
    classix_sf_interface "${classix_sf_interface}")
endif()
file(WRITE "${classix_interface_cpp}" "${classix_sf_interface}")
configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixStandardFile.h"
  "${classix_SOURCE_DIR}/InterfaceLibHead/ClassixStandardFile.h" COPYONLY)
if(NOT classix_head_application_text MATCHES "IPC_INDEX\\(ChooseFile\\)")
  classix_prepend_once(classix_head_application_text "${classix_head_application_text}" "#include \"ClassixStandardFile.h\"\n")
  classix_replace( "IPC_INDEX(ChooseColor) = @selector(chooseColor),"
    "IPC_INDEX(ChooseColor) = @selector(chooseColor),\n\tIPC_INDEX(ChooseFile) = @selector(chooseFile),"
    classix_head_application_text "${classix_head_application_text}")
  classix_replace( "-(void)chooseColor\n{"
    [=[-(void)chooseFile
{
	IPC_PARAM(point, uint32_t);
	IPC_PARAM(prompt, std::string);
	IPC_PARAM(folder, std::string);
	IPC_PARAM(count, uint32_t);
	if (count > 10000) { [self terminate:self]; return; }
	std::vector<std::string> labels;
	labels.reserve(count);
	for (uint32_t index = 0; index < count; ++index) {
		IPC_PARAM(label, std::string);
		if (label.size() > 32) { [self terminate:self]; return; }
		labels.push_back(std::move(label));
	}
	[self expectDone];
	int32_t result = 0;
	classixColorPickerActive = YES;
	@try {
		result = ClassixShowStandardFile(point, prompt, folder, labels, screenBounds);
	} @finally {
		classixColorPickerActive = NO;
	}
	channel->Write(result);
	[self sendDone:_cmd];
}

-(void)chooseColor
{]=]
    classix_head_application_text "${classix_head_application_text}")
endif()
classix_replace( "\tIPC_PARAM(labels, std::vector<std::string>);"
  [=[	IPC_PARAM(count, uint32_t);
	if (count > 10000) { [self terminate:self]; return; }
	std::vector<std::string> labels;
	labels.reserve(count);
	for (uint32_t index = 0; index < count; ++index) {
		IPC_PARAM(label, std::string);
		if (label.size() > 32) { [self terminate:self]; return; }
		labels.push_back(std::move(label));
	}]=]
  classix_head_application_text "${classix_head_application_text}")
classix_replace( "::read(fd, into, size - dataRead)"
  "::read(fd, static_cast<uint8_t*>(into) + dataRead, size - dataRead)"
  classix_head_application_text "${classix_head_application_text}")
if(NOT classix_head_application_text MATCHES "ClassixShowStandardFile\\(point")
  message(FATAL_ERROR "Could not connect Classix Standard File UI")
endif()
