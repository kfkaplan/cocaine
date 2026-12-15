# ClassixPPCMath patches; included in Classix execution order.

  add_executable(m68kmake ${musashi_SOURCE_DIR}/m68kmake.c)
  set(m68k_generated "${CMAKE_CURRENT_BINARY_DIR}/musashi-generated")
  file(MAKE_DIRECTORY "${m68k_generated}")
  add_custom_command(
    OUTPUT "${m68k_generated}/m68kops.c" "${m68k_generated}/m68kops.h"
    COMMAND m68kmake "${m68k_generated}" "${musashi_SOURCE_DIR}/m68k_in.c"
    DEPENDS m68kmake "${musashi_SOURCE_DIR}/m68k_in.c"
    VERBATIM)
  # A copy of the CPU loop, patched (the fetched tree stays as fetched): a
  # hook before each instruction may end m68k_execute without running it, so
  # the 68k runtime can hand Musashi a batch of instructions and still stop
  # exactly where it steps in (A-line traps, low-memory stubs). Calling
  # m68k_execute once per instruction spent five times as long as the
  # instructions themselves. While the runtime's own memory serves the batch
  # (cocaine_m68k_quick), the stop test is made in the loop, and reads and
  # writes of that memory (instruction fetches included) are made in Musashi's
  # inline access functions, in a patched copy of m68kcpu.h; both are the same
  # tests src/kernel/classic68k.cpp makes (batch_stop, read_memory,
  # write_memory), which still handle everything else.
  file(READ "${musashi_SOURCE_DIR}/m68kcpu.c" musashi_cpu_text)
  set(musashi_hook_old "m68ki_instr_hook(REG_PC); /* auto-disable (see m68kcpu.h) */")
  string(FIND "${musashi_cpu_text}" "${musashi_hook_old}" musashi_hook_at)
  if(musashi_hook_at EQUAL -1)
    message(FATAL_ERROR "Could not patch Musashi's execute loop")
  endif()
  string(REPLACE "${musashi_hook_old}" [=[m68ki_instr_hook(REG_PC); /* auto-disable (see m68kcpu.h) */
			if (cocaine_m68k_batch.left)
			{
				const uint pc = REG_PC;
				if (cocaine_m68k_batch.ran)
				{
					if (*cocaine_m68k_batch.fault || cocaine_m68k_batch.ran == cocaine_m68k_batch.left ||
						(pc & 1) || pc < cocaine_m68k_batch.lowest)
						break;
					if (cocaine_m68k_quick.memory)
					{
						if ((unsigned long long)pc + 2 > cocaine_m68k_quick.size ||
							(cocaine_m68k_quick.memory[pc] & 0xf0) == 0xa0)
							break;
					}
					else if (cocaine_m68k_before(pc))
						break;
				}
				cocaine_m68k_batch.ran++;
			}]=]
    musashi_cpu_text "${musashi_cpu_text}")
  # cocaine never raises bus errors (m68k_pulse_bus_error), the only reader
  # of the registers saved before each instruction.
  set(musashi_save_old "\t\t\tfor (i = 15; i >= 0; i--){\n\t\t\t\tREG_DA_SAVE[i] = REG_DA[i];\n\t\t\t}")
  string(FIND "${musashi_cpu_text}" "${musashi_save_old}" musashi_save_at)
  if(musashi_save_at EQUAL -1)
    message(FATAL_ERROR "Could not patch Musashi's register save")
  endif()
  string(REPLACE "${musashi_save_old}"
    "\t\t\tif (!cocaine_m68k_batch.left)\n\t\t\t\tfor (i = 15; i >= 0; i--){\n\t\t\t\t\tREG_DA_SAVE[i] = REG_DA[i];\n\t\t\t\t}"
    musashi_cpu_text "${musashi_cpu_text}")
  string(REPLACE "int m68k_execute(int num_cycles)"
    "int (*cocaine_m68k_before)(unsigned int pc) = 0;\nstruct cocaine_m68k_quick cocaine_m68k_quick;\nstruct cocaine_m68k_batch cocaine_m68k_batch;\n\nint m68k_execute(int num_cycles)"
    musashi_cpu_text "${musashi_cpu_text}")
  file(WRITE "${m68k_generated}/m68kcpu.c.new" "${musashi_cpu_text}")
  file(COPY_FILE "${m68k_generated}/m68kcpu.c.new" "${m68k_generated}/m68kcpu.c" ONLY_IF_DIFFERENT)
  file(READ "${musashi_SOURCE_DIR}/m68kcpu.h" musashi_header_text)
  set(musashi_header_anchor "static inline uint m68ki_read_imm_16(void)\n")
  string(FIND "${musashi_header_text}" "${musashi_header_anchor}" musashi_header_at)
  if(musashi_header_at EQUAL -1)
    message(FATAL_ERROR "Could not patch Musashi's memory access functions")
  endif()
  string(REPLACE "${musashi_header_anchor}" [=[/* cocaine: see cmake/ClassixPPCMath.cmake and src/kernel/classic68k.cpp. */
struct cocaine_m68k_quick
{
	unsigned char* memory;  /* null: no batch, or the quick paths do not apply */
	unsigned int size;
	int write;
};
extern struct cocaine_m68k_quick cocaine_m68k_quick;
struct cocaine_m68k_batch
{
	const unsigned char* fault;
	unsigned long long left, ran;  /* left is 0 outside a batch */
	unsigned int lowest;
};
extern struct cocaine_m68k_batch cocaine_m68k_batch;
extern int (*cocaine_m68k_before)(unsigned int pc);

static inline unsigned int cocaine_m68k_quick_address(unsigned int address, unsigned int size)
{
	if (!cocaine_m68k_quick.memory[0xcb2]) address &= 0x00ffffff;  /* 24-bit addressing */
	return (unsigned long long)address + size <= cocaine_m68k_quick.size ? address : 0xffffffffu;
}
static inline uint cocaine_m68k_read_8(uint address)
{
	if (cocaine_m68k_quick.memory)
	{
		const unsigned int at = cocaine_m68k_quick_address(address, 1);
		if (at != 0xffffffffu) return cocaine_m68k_quick.memory[at];
	}
	return m68k_read_memory_8(address);
}
static inline uint cocaine_m68k_read_16(uint address)
{
	if (cocaine_m68k_quick.memory)
	{
		const unsigned int at = cocaine_m68k_quick_address(address, 2);
		if (at != 0xffffffffu)
		{
			const unsigned char* p = cocaine_m68k_quick.memory + at;
			return (uint)p[0] << 8 | p[1];
		}
	}
	return m68k_read_memory_16(address);
}
static inline uint cocaine_m68k_read_32(uint address)
{
	if (cocaine_m68k_quick.memory)
	{
		const unsigned int at = cocaine_m68k_quick_address(address, 4);
		if (at != 0xffffffffu)
		{
			const unsigned char* p = cocaine_m68k_quick.memory + at;
			return (uint)p[0] << 24 | (uint)p[1] << 16 | (uint)p[2] << 8 | p[3];
		}
	}
	return m68k_read_memory_32(address);
}
static inline void cocaine_m68k_write_8(uint address, uint value)
{
	if (cocaine_m68k_quick.write)
	{
		const unsigned int at = cocaine_m68k_quick_address(address, 1);
		if (at != 0xffffffffu)
		{
			cocaine_m68k_quick.memory[at] = (unsigned char)value;
			return;
		}
	}
	m68k_write_memory_8(address, value);
}
static inline void cocaine_m68k_write_16(uint address, uint value)
{
	if (cocaine_m68k_quick.write)
	{
		const unsigned int at = cocaine_m68k_quick_address(address, 2);
		if (at != 0xffffffffu)
		{
			unsigned char* p = cocaine_m68k_quick.memory + at;
			p[0] = (unsigned char)(value >> 8);
			p[1] = (unsigned char)value;
			return;
		}
	}
	m68k_write_memory_16(address, value);
}
static inline void cocaine_m68k_write_32(uint address, uint value)
{
	if (cocaine_m68k_quick.write)
	{
		const unsigned int at = cocaine_m68k_quick_address(address, 4);
		if (at != 0xffffffffu)
		{
			unsigned char* p = cocaine_m68k_quick.memory + at;
			p[0] = (unsigned char)(value >> 24);
			p[1] = (unsigned char)(value >> 16);
			p[2] = (unsigned char)(value >> 8);
			p[3] = (unsigned char)value;
			return;
		}
	}
	m68k_write_memory_32(address, value);
}

static inline uint m68ki_read_imm_16(void)
]=] musashi_header_text "${musashi_header_text}")
  foreach(musashi_access IN ITEMS "return m68k_read_memory_8(" "return m68k_read_memory_16("
      "return m68k_read_memory_32(" "\tm68k_write_memory_8(" "\tm68k_write_memory_16("
      "\tm68k_write_memory_32(")
    string(FIND "${musashi_header_text}" "${musashi_access}ADDRESS_68K(address)" musashi_access_at)
    if(musashi_access_at EQUAL -1)
      message(FATAL_ERROR "Could not patch Musashi's ${musashi_access}")
    endif()
    string(REPLACE "m68k_" "cocaine_m68k_" musashi_access_new "${musashi_access}")
    string(REPLACE "_memory" "" musashi_access_new "${musashi_access_new}")
    string(REPLACE "${musashi_access}ADDRESS_68K(address)" "${musashi_access_new}ADDRESS_68K(address)"
      musashi_header_text "${musashi_header_text}")
  endforeach()
  file(WRITE "${m68k_generated}/m68kcpu.h.new" "${musashi_header_text}")
  file(COPY_FILE "${m68k_generated}/m68kcpu.h.new" "${m68k_generated}/m68kcpu.h" ONLY_IF_DIFFERENT)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${musashi_SOURCE_DIR}/m68kcpu.c"
    "${musashi_SOURCE_DIR}/m68kcpu.h")
  add_library(musashi STATIC "${m68k_generated}/m68kcpu.c"
    ${musashi_SOURCE_DIR}/softfloat/softfloat.c "${m68k_generated}/m68kops.c")
  target_include_directories(musashi PUBLIC "${musashi_SOURCE_DIR}" PRIVATE "${m68k_generated}")
  # m68k_execute arms its bus-error trap with setjmp on every call, and the
  # 68k runtime calls it once per instruction. Darwin's setjmp also saves the
  # signal mask and alternate stack with two system calls; Musashi never jumps
  # out of a signal handler, so the plain variants are equivalent and far faster.
  if(APPLE)
    target_compile_definitions(musashi PRIVATE setjmp=_setjmp longjmp=_longjmp)
  endif()

  set(classix_mathlib_cpp "${CMAKE_CURRENT_BINARY_DIR}/classix-compat/MathLib/MathLib.cpp")
  file(READ "${classix_SOURCE_DIR}/MathLib/MathLib.cpp" classix_mathlib_text)
  classix_replace( "using namespace MathLib;"
    "using namespace MathLib;\n#include \"ClassixMathLib.h\"\n#include \"ClassixMathDecimal.h\""
    classix_mathlib_text "${classix_mathlib_text}")
  set(classix_mathlib_index 0)
  foreach(classix_mathlib_name IN ITEMS sin __inf __fpclassifyd __fpclassifyf
      __isfinited __isfinitef __isnand __isnanf __isnormald __isnormalf
      __signbitd __signbitf nextafterd nextafterf gamma compound annuity relation
      modf modff randomx frexp remquo nan nanf rinttol roundtol rint nearbyint)
    if(classix_mathlib_name STREQUAL "frexp")
      set(classix_mathlib_old "int intpart;\n\t\tstate->fpr[1] = frexp(state->fpr[1], &intpart);\n\t\t*globals->allocator.ToPointer<Common::SInt32>(state->r4) = intpart;")
    elseif(classix_mathlib_name STREQUAL "remquo")
      set(classix_mathlib_old "int remquoOut;\n\t\tstate->fpr[1] = remquo(state->fpr[1], state->fpr[2], &remquoOut);\n\t\tCommon::UInt32* out = globals->allocator.ToPointer<Common::UInt32>(state->r5);\n\t\t*out = remquoOut;")
    elseif(classix_mathlib_name STREQUAL "rint" OR classix_mathlib_name STREQUAL "nearbyint")
      set(classix_mathlib_old "state->fpr[1] = ${classix_mathlib_name}(state->fpr[1]);")
    else()
      set(classix_mathlib_old "throw PPCVM::NotImplementedException(__func__);")
    endif()
    set(classix_mathlib_call "classix_mathlib_extra(globals, state, ${classix_mathlib_index});")
    classix_replace(
      "void MathLib_${classix_mathlib_name}(Globals* globals, MachineState* state)\n\t{\n\t\t${classix_mathlib_old}\n\t}"
      "void MathLib_${classix_mathlib_name}(Globals* globals, MachineState* state)\n\t{\n\t\t${classix_mathlib_call}\n\t}"
      classix_mathlib_text "${classix_mathlib_text}")
    string(FIND "${classix_mathlib_text}" "${classix_mathlib_call}" classix_mathlib_position)
    if(classix_mathlib_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix MathLib ${classix_mathlib_name}")
    endif()
    math(EXPR classix_mathlib_index "${classix_mathlib_index} + 1")
  endforeach()
  set(classix_mathlib_index 0)
  foreach(classix_mathlib_name IN ITEMS num2dec dec2num dec2f dec2s dec2l
      dec2str str2dec dtox80 x80tod)
    set(classix_mathlib_call "classix_mathlib_decimal(globals, state, ${classix_mathlib_index});")
    classix_replace(
      "void MathLib_${classix_mathlib_name}(Globals* globals, MachineState* state)\n\t{\n\t\tthrow PPCVM::NotImplementedException(__func__);\n\t}"
      "void MathLib_${classix_mathlib_name}(Globals* globals, MachineState* state)\n\t{\n\t\t${classix_mathlib_call}\n\t}"
      classix_mathlib_text "${classix_mathlib_text}")
    string(FIND "${classix_mathlib_text}" "${classix_mathlib_call}" classix_mathlib_position)
    if(classix_mathlib_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix MathLib ${classix_mathlib_name}")
    endif()
    math(EXPR classix_mathlib_index "${classix_mathlib_index} + 1")
  endforeach()
  classix_replace( "state->fpr[1] = ldexp(state->fpr[1], state->r4);"
    "state->fpr[1] = ldexp(state->fpr[1], static_cast<int32_t>(state->r5));"
    classix_mathlib_text "${classix_mathlib_text}")
  if(NOT classix_mathlib_text MATCHES "ldexp\\(state->fpr\\[1\\], static_cast<int32_t>\\(state->r5\\)\\)")
    message(FATAL_ERROR "Could not patch Classix MathLib ldexp")
  endif()
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/classix-compat/MathLib")
  file(CONFIGURE OUTPUT "${classix_mathlib_cpp}" CONTENT "${classix_mathlib_text}" @ONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixMathLib.h"
    "${CMAKE_CURRENT_BINARY_DIR}/classix-compat/MathLib/ClassixMathLib.h" COPYONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/ClassixMathDecimal.h"
    "${CMAKE_CURRENT_BINARY_DIR}/classix-compat/MathLib/ClassixMathDecimal.h" COPYONLY)
  add_library(classix-mathlib STATIC
    ${classix_mathlib_cpp}
    ${classix_SOURCE_DIR}/ClassixCore/Common/Allocator.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/AllocationDetails.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/MachineState.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/NotImplementedException.cpp)
  target_include_directories(classix-mathlib PUBLIC
    ${classix_SOURCE_DIR}/MathLib
    ${classix_SOURCE_DIR}/ClassixCore
    ${classix_SOURCE_DIR}/ClassixCore/Common
    ${classix_SOURCE_DIR}/ClassixCore/Libraries
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM)
  target_link_libraries(classix-mathlib PUBLIC "-framework CoreServices")
  file(GLOB classix_interpreter_sources CONFIGURE_DEPENDS
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/*.cpp)
