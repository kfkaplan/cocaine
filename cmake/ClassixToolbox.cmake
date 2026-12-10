# Routes every InterfaceLib export that is still a "not implemented" stub to
# classix_toolbox (src/kernel/classix_toolbox.cpp): an implementation
# registered with CLASSIX_TOOLBOX if there is one, else the answer a Mac
# without that manager gives. Runs after every other Classix patch, since
# those match the original stub text.
set(classix_toolbox_stub [=[(InterfaceLib::Globals* globals, MachineState* state)
{
	throw PPCVM::NotImplementedException(__func__);
}]=])
set(classix_toolbox_dispatch [=[(InterfaceLib::Globals* globals, MachineState* state)
{
	static const ClassixToolboxHandler classixHandler = classix_toolbox_handler(__func__);
	if (classixHandler) classixHandler(globals, state);
	else classix_toolbox_unavailable(globals, state, __func__);
}]=])
# Stubs that trace before throwing keep their trace and then dispatch.
set(classix_toolbox_throw "\tthrow PPCVM::NotImplementedException(__func__);")
set(classix_toolbox_throw_dispatch [=[	{
		static const ClassixToolboxHandler classixHandler = classix_toolbox_handler(__func__);
		if (classixHandler) classixHandler(globals, state);
		else classix_toolbox_unavailable(globals, state, __func__);
	}]=])
# Classix's own StopAlert shows the alert and then throws; send it through the
# dispatcher with the other alert kinds.
set(classix_toolbox_dialogs "${classix_compat_dir}/InterfaceLib/Dialogs.cpp")
file(READ "${classix_toolbox_dialogs}" classix_toolbox_text)
string(FIND "${classix_toolbox_text}" "void InterfaceLib_StopAlert(" classix_toolbox_begin)
string(FIND "${classix_toolbox_text}" "Alerts not really implemented\");\n}" classix_toolbox_end)
if(NOT classix_toolbox_begin EQUAL -1 AND NOT classix_toolbox_end EQUAL -1)
  math(EXPR classix_toolbox_end "${classix_toolbox_end} + 34")
  string(SUBSTRING "${classix_toolbox_text}" 0 ${classix_toolbox_begin} classix_toolbox_head)
  string(SUBSTRING "${classix_toolbox_text}" ${classix_toolbox_end} -1 classix_toolbox_tail)
  file(WRITE "${classix_toolbox_dialogs}"
    "${classix_toolbox_head}void InterfaceLib_StopAlert${classix_toolbox_stub}${classix_toolbox_tail}")
endif()
file(GLOB classix_toolbox_files "${classix_compat_dir}/InterfaceLib/*.cpp")
set(classix_toolbox_routed 0)
foreach(classix_toolbox_file IN LISTS classix_toolbox_files)
  file(READ "${classix_toolbox_file}" classix_toolbox_text)
  string(FIND "${classix_toolbox_text}" "${classix_toolbox_stub}" classix_toolbox_found)
  string(FIND "${classix_toolbox_text}" "${classix_toolbox_throw}" classix_toolbox_throw_found)
  if(classix_toolbox_found EQUAL -1 AND classix_toolbox_throw_found EQUAL -1)
    string(FIND "${classix_toolbox_text}" "classix_toolbox_handler(__func__)" classix_toolbox_done)
    if(NOT classix_toolbox_done EQUAL -1)
      math(EXPR classix_toolbox_routed "${classix_toolbox_routed} + 1")
    endif()
    continue()
  endif()
  if(NOT classix_toolbox_found EQUAL -1)
    classix_replace( "${classix_toolbox_stub}" "${classix_toolbox_dispatch}"
      classix_toolbox_text "${classix_toolbox_text}" ALL)
  endif()
  string(FIND "${classix_toolbox_text}" "${classix_toolbox_throw}"
    classix_toolbox_throw_found)
  if(NOT classix_toolbox_throw_found EQUAL -1)
    classix_replace( "${classix_toolbox_throw}" "${classix_toolbox_throw_dispatch}"
      classix_toolbox_text "${classix_toolbox_text}" ALL)
  endif()
  string(FIND "${classix_toolbox_text}" "#include \"kernel/classix_toolbox.h\"" classix_toolbox_included)
  if(classix_toolbox_included EQUAL -1)
    set(classix_toolbox_text "#include \"kernel/classix_toolbox.h\"\n${classix_toolbox_text}")
  endif()
  file(WRITE "${classix_toolbox_file}" "${classix_toolbox_text}")
  math(EXPR classix_toolbox_routed "${classix_toolbox_routed} + 1")
endforeach()
if(classix_toolbox_routed EQUAL 0)
  message(FATAL_ERROR "Could not locate any Classix InterfaceLib stubs to route")
endif()
