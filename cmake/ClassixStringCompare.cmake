set(classix_string_compare_cpp "${classix_compat_dir}/InterfaceLib/StringCompare.cpp")
file(READ "${classix_string_compare_cpp}" classix_string_compare_text)
if(NOT classix_string_compare_text MATCHES "kernel/classix_string_compare.h")
  classix_replace( "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"kernel/classix_string_compare.h\""
    classix_string_compare_text "${classix_string_compare_text}")
endif()
classix_replace(
  "void InterfaceLib_EqualString(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
  "void InterfaceLib_EqualString(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_equal_string(globals, state);\n}"
  classix_string_compare_text "${classix_string_compare_text}")
if(NOT classix_string_compare_text MATCHES "classix_equal_string\\(globals, state\\)")
  message(FATAL_ERROR "Could not patch Classix EqualString")
endif()
file(WRITE "${classix_string_compare_cpp}" "${classix_string_compare_text}")
target_sources(classix-interfacelib PRIVATE
  "${CMAKE_SOURCE_DIR}/src/kernel/classix_string_compare.cpp")

add_executable(classix-string-compare-test
  "${CMAKE_SOURCE_DIR}/tests/classix-string-compare.cpp"
  "${CMAKE_SOURCE_DIR}/src/kernel/classix_allocator.cpp"
  "${CMAKE_SOURCE_DIR}/src/mem/guest_memory.cpp")
target_include_directories(classix-string-compare-test PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${classix_compat_dir}/InterfaceLib")
target_compile_options(classix-string-compare-test PRIVATE -fexceptions -frtti -UNDEBUG)
target_link_libraries(classix-string-compare-test PRIVATE classix-pef "-framework CoreFoundation")
add_dependencies(classix-string-compare-test classix-interfacelib cocaine)
add_test(NAME classix-string-compare COMMAND classix-string-compare-test
  "$<TARGET_FILE:classix-interfacelib>" "$<TARGET_FILE:cocaine>"
  "${CMAKE_SOURCE_DIR}/sysroots/10.5")
set_tests_properties(classix-string-compare PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
