set(classix_maxmem_file "${classix_compat_dir}/InterfaceLib/MacMemory.cpp")
file(READ "${classix_maxmem_file}" classix_maxmem_text)
set(classix_maxmem_old [=[void InterfaceLib_MaxMem(InterfaceLib::Globals* globals, MachineState* state)
{
	throw PPCVM::NotImplementedException(__func__);
}]=])
set(classix_maxmem_new [=[void InterfaceLib_MaxMem(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint8_t zero[4] = {};
	if (!globals->allocator.WriteGuestMemory(state->r3, zero, sizeof(zero)))
		throw std::invalid_argument("MaxMem requires a writable grow pointer");
	state->r3 = globals->allocator.LargestClassixHandlePayload();
}]=])
string(FIND "${classix_maxmem_text}" "${classix_maxmem_old}" classix_maxmem_found)
if(classix_maxmem_found EQUAL -1)
  message(FATAL_ERROR "Could not locate Classix MaxMem")
endif()
classix_replace( "${classix_maxmem_old}" "${classix_maxmem_new}"
  classix_maxmem_text "${classix_maxmem_text}")
file(WRITE "${classix_maxmem_file}" "${classix_maxmem_text}")
