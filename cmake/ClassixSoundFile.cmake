file(READ "${classix_sound_cpp}" classix_sound_file_text)
foreach(pair IN ITEMS
    "SndStartFilePlay|classix_snd_start_file_play"
    "SndPauseFilePlay|classix_snd_pause_file_play"
    "SndStopFilePlay|classix_snd_stop_file_play")
  classix_replace( "|" ";" names "${pair}")
  list(GET names 0 entry)
  list(GET names 1 handler)
  set(signature "void InterfaceLib_${entry}(InterfaceLib::Globals* globals, MachineState* state)")
  classix_replace(
    "${signature}\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "${signature}\n{\n\t${handler}(globals, state);\n}"
    classix_sound_file_text "${classix_sound_file_text}")
  string(FIND "${classix_sound_file_text}" "${handler}(globals, state);" patched)
  if(patched EQUAL -1)
    message(FATAL_ERROR "Could not patch Classix ${entry}")
  endif()
endforeach()
file(WRITE "${classix_sound_cpp}" "${classix_sound_file_text}")

function(classix_patch_sound_file_opens source)
  file(READ "${source}" text)
  set(fsspec [=[
	std::string name;
	uint32_t directory = 0;
	int16_t error = ClassixReadFSSpec(globals, state->r3, name, directory);
	if (!error)
		error = classix_open_data_fork(globals, directory, name,
			state->r4 & 0xff, state->r5, ClassixOpenGuestRoot);
	ClassixSetOSErr(state, error);]=])
  set(hopen [=[
	const int16_t volume = static_cast<int16_t>(state->r3);
	std::string name;
	int16_t error = (volume != 0 && volume != -100) ? -35 : 0;
	if (!error && ClassixReadFileName(globals, state->r5, name, error)) {
		name = classix_mac_filename(name);
		error = classix_open_data_fork(globals, state->r4, name,
			state->r6 & 0xff, state->r7, ClassixOpenGuestRoot);
	}
	ClassixSetOSErr(state, error);]=])
  set(fsopen [=[
	const int16_t volume = static_cast<int16_t>(state->r4);
	std::string name;
	int16_t error = (volume != 0 && volume != -100) ? -35 : 0;
	if (!error && ClassixReadFileName(globals, state->r3, name, error)) {
		name = classix_mac_filename(name);
		error = classix_open_data_fork(globals, 0, name, 0,
			state->r5, ClassixOpenGuestRoot);
	}
	ClassixSetOSErr(state, error);]=])
  set(close [=[
	ClassixSetOSErr(state, classix_close_data_fork(globals,
		static_cast<int16_t>(state->r3)));]=])
  foreach(entry IN ITEMS FSpOpenDF HOpen HOpenDF FSOpen FSClose)
    if(entry STREQUAL "FSpOpenDF")
      set(body "${fsspec}")
    elseif(entry STREQUAL "FSOpen")
      set(body "${fsopen}")
    elseif(entry STREQUAL "FSClose")
      set(body "${close}")
    else()
      set(body "${hopen}")
    endif()
    set(signature "void InterfaceLib_${entry}(InterfaceLib::Globals* globals, MachineState* state)")
    classix_replace(
      "${signature}\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "${signature}\n{\n${body}\n}" text "${text}")
    string(FIND "${text}" "${signature}\n{\n${body}\n}" patched)
    if(patched EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix sound file ${entry}")
    endif()
  endforeach()
  file(WRITE "${source}" "${text}")
endfunction()
