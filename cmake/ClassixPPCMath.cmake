# ClassixPPCMath patches; included in Classix execution order.

  add_executable(m68kmake ${musashi_SOURCE_DIR}/m68kmake.c)
  set(m68k_generated "${CMAKE_CURRENT_BINARY_DIR}/musashi-generated")
  file(MAKE_DIRECTORY "${m68k_generated}")
  add_custom_command(
    OUTPUT "${m68k_generated}/m68kops.c" "${m68k_generated}/m68kops.h"
    COMMAND m68kmake "${m68k_generated}" "${musashi_SOURCE_DIR}/m68k_in.c"
    DEPENDS m68kmake "${musashi_SOURCE_DIR}/m68k_in.c"
    VERBATIM)
  add_library(musashi STATIC ${musashi_SOURCE_DIR}/m68kcpu.c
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
