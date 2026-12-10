set(classix_fneg_original [=[		void Interpreter::fnegx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=])
set(classix_fneg_replacement [=[		void Interpreter::fnegx(Instruction inst)
		{
			std::uint64_t bits;
			std::memcpy(&bits, &state.fpr[inst.FB], sizeof(bits));
			bits ^= UINT64_C(0x8000000000000000);
			std::memcpy(&state.fpr[inst.FS], &bits, sizeof(bits));
			if (inst.Rc)
				state.cr[1] = static_cast<std::uint8_t>(state.fpscr.hex >> 28);
		}]=])
string(FIND "${classix_floating_point_text}" "${classix_fneg_original}" classix_fneg_position)
if(classix_fneg_position EQUAL -1)
  message(FATAL_ERROR "Could not locate Classix PPC fneg")
endif()
classix_replace( "${classix_fneg_original}" "${classix_fneg_replacement}"
  classix_floating_point_text "${classix_floating_point_text}")
