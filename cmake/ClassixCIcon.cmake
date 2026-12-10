set(classix_icons_cpp "${classix_compat_dir}/InterfaceLib/Icons.cpp")
file(READ "${classix_icons_cpp}" classix_icons_text)
classix_replace( "#include \"Prototypes.h\""
  "#include \"Prototypes.h\"\n#include \"kernel/classix_cicon.h\""
  classix_icons_text "${classix_icons_text}")
foreach(entry IN ITEMS "GetCIcon:get_cicon" "DisposeCIcon:dispose_cicon"
    "PlotCIcon:plot_cicon" "PlotCIconHandle:plot_cicon_handle")
  classix_replace( ":" ";" parts "${entry}")
  list(GET parts 0 name)
  list(GET parts 1 handler)
  classix_replace(
    "void InterfaceLib_${name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_${name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_${handler}(globals, state);\n}"
    classix_icons_text "${classix_icons_text}")
  if(NOT classix_icons_text MATCHES "classix_${handler}\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix ${name}")
  endif()
endforeach()
file(WRITE "${classix_icons_cpp}" "${classix_icons_text}")
