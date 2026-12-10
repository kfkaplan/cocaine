file(READ "${classix_interface_header}" classix_sf_globals)
classix_replace( "uint32_t classixDefaultDirectory = 2;"
  "uint32_t classixDefaultDirectory = 2;\n\t\tuint32_t classixStandardFileDirectory = 0;\n\t\tstd::unordered_map<int16_t, uint32_t> classixWorkingDirectories;"
  classix_sf_globals "${classix_sf_globals}")
if(NOT classix_sf_globals MATCHES "classixWorkingDirectories")
  message(FATAL_ERROR "Could not add Classix Standard File directory state")
endif()
file(WRITE "${classix_interface_header}" "${classix_sf_globals}")

file(READ "${classix_compat_dir}/InterfaceLib/StandardFile.cpp" classix_sf_text)
classix_prepend_once(classix_sf_text "${classix_sf_text}" "#include \"kernel/classix_standard_file.h\"\n")
foreach(classix_sf_name IN ITEMS SFGetFile StandardGetFile)
  if(classix_sf_name STREQUAL StandardGetFile)
    set(classix_sf_standard true)
  else()
    set(classix_sf_standard false)
  endif()
  classix_replace(
    "void InterfaceLib_${classix_sf_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_${classix_sf_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_standard_file(globals, state, ${classix_sf_standard}, classix_open_guest_root);\n}"
    classix_sf_text "${classix_sf_text}")
endforeach()
if(NOT classix_sf_text MATCHES "classix_standard_file\\(globals, state, false" OR
   NOT classix_sf_text MATCHES "classix_standard_file\\(globals, state, true")
  message(FATAL_ERROR "Could not connect Classix Standard File")
endif()
file(WRITE "${classix_compat_dir}/InterfaceLib/StandardFile.cpp" "${classix_sf_text}")

file(READ "${classix_files_cpp}" classix_sf_files)
classix_replace(
  "void InterfaceLib_PBGetWDInfoSync(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
  "void InterfaceLib_PBGetWDInfoSync(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_working_directory_info(globals, state);\n}"
  classix_sf_files "${classix_sf_files}")
classix_append_once(classix_sf_files "${classix_sf_files}"
  "\nint classix_open_guest_root() { return ClassixOpenGuestRoot(); }\n")
classix_replace(
  "if (volume != 0 && volume != -100)\n\t\t\treturn -35;"
  "if (!classix_resolve_file_volume(globals, volume, directory))\n\t\t\treturn -35;"
  classix_sf_files "${classix_sf_files}")
# The old, flat Open APIs take a working-directory reference, not a volume ID.
classix_replace(
  "int16_t error = (volume != 0 && volume != -100) ? -35 : 0;"
  "uint32_t directory = 0;\n\tint16_t error = classix_resolve_file_volume(globals, volume, directory) ? 0 : -35;"
  classix_sf_files "${classix_sf_files}" 3)
classix_replace( "classix_open_data_fork(globals, 0, name, 0,"
  "classix_open_data_fork(globals, directory, name, 0,"
  classix_sf_files "${classix_sf_files}")
# HOpen's explicit directory takes precedence over a WD's directory.
classix_replace( "classix_open_data_fork(globals, state->r4, name,"
  "classix_open_data_fork(globals, state->r4 ? state->r4 : directory, name,"
  classix_sf_files "${classix_sf_files}" 2)
foreach(classix_sf_name IN ITEMS SetVol HSetVol)
  if(classix_sf_name STREQUAL SetVol)
    set(classix_sf_dir "0")
  else()
    set(classix_sf_dir "state->r5")
  endif()
  classix_replace(
    "void InterfaceLib_${classix_sf_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_${classix_sf_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tif (state->r3) { state->r3 = static_cast<uint32_t>(-4); return; }\n\tuint32_t directory = ${classix_sf_dir};\n\tif (!classix_resolve_file_volume(globals, static_cast<int16_t>(state->r4), directory)) { state->r3 = static_cast<uint32_t>(-35); return; }\n\tif (!directory) directory = globals->classixDefaultDirectory;\n\tconst int fd = classix_open_directory(globals, directory, ClassixOpenGuestRoot);\n\tif (fd < 0) { state->r3 = static_cast<uint32_t>(-120); return; }\n\t::close(fd);\n\tglobals->classixDefaultDirectory = directory;\n\tstate->r3 = 0;\n}"
    classix_sf_files "${classix_sf_files}")
endforeach()
classix_replace( "static_cast<uint16_t>(-100));\n\tstate->r3 = 0;"
  "static_cast<uint16_t>(classix_working_directory(globals, 0)));\n\tstate->r3 = 0;"
  classix_sf_files "${classix_sf_files}")
file(WRITE "${classix_files_cpp}" "${classix_sf_files}")

