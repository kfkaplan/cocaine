# Corrects Classix's PowerPC integer instructions. Read from the fetched
# source each configure and written to classix-compat, so it is idempotent.
#   cmpi       compared by subtraction, wrong once the difference overflows
#   cmp, cmpl  panicked when XER[SO] was set instead of copying it to the CR
#   srawx      set CA for every negative value, not only when 1-bits are lost
#   addmex, subfmex  lost the carry when CA was already set
#   RotateLeft/Right by 0 shifted a 32-bit value by 32
set(classix_integer_source
  ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/IntegerInstructions.cpp)
file(READ ${classix_integer_source} classix_integer_text)

function(classix_integer_replace from to)
  string(FIND "${classix_integer_text}" "${from}" found)
  if(found LESS 0)
    message(FATAL_ERROR "Could not patch Classix integer instructions: ${from}")
  endif()
  classix_replace( "${from}" "${to}" classix_integer_text "${classix_integer_text}")
  set(classix_integer_text "${classix_integer_text}" PARENT_SCOPE)
endfunction()

# Replaces a whole function, from its definition up to the next one.
function(classix_integer_function name next body)
  string(FIND "${classix_integer_text}" "\t\tvoid Interpreter::${name}(" begin)
  string(FIND "${classix_integer_text}" "\t\tvoid Interpreter::${next}(" end)
  if(begin LESS 0 OR end LESS begin)
    message(FATAL_ERROR "Could not locate Classix integer instruction ${name}")
  endif()
  string(SUBSTRING "${classix_integer_text}" 0 ${begin} prefix)
  string(SUBSTRING "${classix_integer_text}" ${end} -1 suffix)
  set(classix_integer_text "${prefix}${body}\n\n${suffix}" PARENT_SCOPE)
endfunction()

classix_integer_replace(
  "return (base << offset) | (base >> (bitCount - offset));"
  "return offset == 0 ? base : (IntType)((base << offset) | (base >> (bitCount - offset)));")
classix_integer_replace(
  "return (base >> offset) | (base << (bitCount - offset));"
  "return offset == 0 ? base : (IntType)((base >> offset) | (base << (bitCount - offset)));")
classix_integer_replace(
  "state.xer_ca = Carry(a, carry - 1);"
  "state.xer_ca = carry != 0 || (uint32_t)a != 0;")
classix_integer_replace(
  "state.xer_ca = Carry(~a, carry - 1);"
  "state.xer_ca = carry != 0 || ~a != 0;")
classix_integer_replace(
  "if (state.xer_so) Panic(\"cmp getting overflow flag\"); // fTemp |= 0x1"
  "if (state.xer_so) fTemp |= 0x1; // cmp")
classix_integer_replace(
  "if (state.xer_so) Panic(\"cmpl getting overflow flag\"); // fTemp |= 0x1;"
  "if (state.xer_so) fTemp |= 0x1; // cmpl")

classix_integer_function(cmpi cmpl [=[		void Interpreter::cmpi(Instruction inst)
		{
			int32_t a = (int32_t)state.gpr[inst.RA];
			int32_t b = inst.SIMM_16;
			uint8_t f = a < b ? 0x8 : a > b ? 0x4 : 0x2;
			if (state.xer_so) f |= 0x1;
			state.cr[inst.CRFD] = f;
		}]=])

classix_integer_function(srawx srwx [=[		void Interpreter::srawx(Instruction inst)
		{
			uint32_t rs = state.gpr[inst.RS];
			uint32_t rb = state.gpr[inst.RB];
			bool negative = (rs & 0x80000000) != 0;
			if (rb & 0x20)
			{
				state.gpr[inst.RA] = negative ? 0xFFFFFFFF : 0;
				state.xer_ca = negative;
			}
			else
			{
				uint32_t amount = rb & 0x1f;
				state.gpr[inst.RA] = (uint32_t)((int32_t)rs >> amount);
				state.xer_ca = negative && amount != 0 && (rs << (32 - amount)) != 0;
			}

			if (inst.Rc) UpdateCR0(state, state.gpr[inst.RA]);
		}]=])

file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/classix-compat)
set(classix_integer_patch
  ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/IntegerInstructions.cpp)
file(WRITE ${classix_integer_patch} "${classix_integer_text}")
list(REMOVE_ITEM classix_interpreter_sources ${classix_integer_source})
list(APPEND classix_interpreter_sources ${classix_integer_patch})
