function(classix_patch_file_io source)
  file(READ "${source}" text)
  foreach(entry IN ITEMS FSRead FSWrite SetEOF GetFPos SetFPos FSpDelete)
    if(entry STREQUAL "SetEOF")
      set(body "classix_set_eof(globals, state);")
    elseif(entry STREQUAL "GetFPos")
      set(body "classix_get_fpos(globals, state);")
    elseif(entry STREQUAL "SetFPos")
      set(body "classix_set_fpos(globals, state);")
    elseif(entry STREQUAL "FSpDelete")
      set(body [=[uint8_t spec[7];
	if (!globals->allocator.ReadGuestMemory(state->r3, spec, sizeof(spec))) {
		ClassixSetOSErr(state, -50);
		return;
	}
	std::string name;
	uint32_t directory = 0;
	int16_t error = 0;
	if (spec[6] == 0) {
		const int16_t volume = static_cast<int16_t>(uint16_t(spec[0]) << 8 | spec[1]);
		if (volume != 0 && volume != -100)
			error = -35;
		directory = uint32_t(spec[2]) << 24 | uint32_t(spec[3]) << 16 |
			uint32_t(spec[4]) << 8 | spec[5];
	} else {
		error = ClassixReadFSSpec(globals, state->r3, name, directory);
	}
	if (!error)
		error = classix_delete_file(globals, directory, name, ClassixOpenGuestRoot);
	ClassixSetOSErr(state, error);]=])
    elseif(entry STREQUAL "FSWrite")
      set(body "classix_file_io(globals, state, true);")
    else()
      set(body "classix_file_io(globals, state, false);")
    endif()
    set(signature "void InterfaceLib_${entry}(InterfaceLib::Globals* globals, MachineState* state)")
    classix_replace(
      "${signature}\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "${signature}\n{\n\t${body}\n}" text "${text}")
    string(FIND "${text}" "${signature}\n{\n\t${body}\n}" patched)
    if(patched EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${entry}")
    endif()
  endforeach()
  file(WRITE "${source}" "${text}")
endfunction()
