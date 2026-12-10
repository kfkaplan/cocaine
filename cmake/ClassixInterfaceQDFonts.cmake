# ClassixInterfaceQDFonts patches; included in Classix execution order.
  set(classix_fonts_cpp "${classix_compat_dir}/InterfaceLib/Fonts.cpp")
  file(READ "${classix_SOURCE_DIR}/InterfaceLib/Fonts.cpp" classix_fonts_text)
  classix_replace( "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include \"InterfaceLib.h\"\n#include \"kernel/classix_text_font.h\"\n#include <stdexcept>\n#include <string_view>"
    classix_fonts_text "${classix_fonts_text}")
  classix_replace(
    "void InterfaceLib_GetFNum(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetFNum(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0 || state->r4 == 0)
		throw std::invalid_argument("GetFNum requires a name and family ID output");
	const uint8_t* name = globals->allocator.ToPointer<const uint8_t>(state->r3);
	auto* familyID = globals->allocator.ToPointer<Common::SInt16>(state->r4);
	const std::string_view requested(
		reinterpret_cast<const char*>(name + 1), name[0]);
	familyID->Set(classix_text_font_id(requested));
}]=]
    classix_fonts_text "${classix_fonts_text}")
  file(WRITE ${classix_fonts_cpp} "${classix_fonts_text}")
