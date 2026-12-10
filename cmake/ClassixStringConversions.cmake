set(classix_string_conversion_cpp
  "${classix_compat_dir}/InterfaceLib/Unknown.cpp")
set(classix_string_conversion_allocator_header
  "${classix_SOURCE_DIR}/ClassixCore/Common/Allocator.h")
file(READ "${classix_string_conversion_allocator_header}"
  classix_string_conversion_allocator_text)
if(NOT classix_string_conversion_allocator_text MATCHES
    "GetContiguousAccessibleSize")
  classix_replace(
    "\t\tvirtual void* GetInstructionReadPointer"
    "\t\tvirtual size_t GetContiguousAccessibleSize(uint32_t address, size_t maximum) const\n\t\t{\n\t\t\tif (!address) return 0;\n\t\t\tconst auto details = GetDetails(address);\n\t\t\tif (!details || !IsGuestMemoryAccessible(address, 1)) return 0;\n\t\t\tconst size_t offset = GetAllocationOffset(address);\n\t\t\tif (offset > details->Size()) return 0;\n\t\t\tconst size_t available = details->Size() - offset;\n\t\t\treturn maximum < available ? maximum : available;\n\t\t}\n\t\tvirtual void* GetInstructionReadPointer"
    classix_string_conversion_allocator_text
    "${classix_string_conversion_allocator_text}")
endif()
if(NOT classix_string_conversion_allocator_text MATCHES
    "GetContiguousAccessibleSize")
  message(FATAL_ERROR "Could not add bounded guest-memory query to Classix allocator")
endif()
classix_replace(
  "GetContiguousAccessibleSize(uint32_t address, size_t maximum) const"
  "GetContiguousAccessibleSize(uint32_t address, size_t maximum, bool writable = true) const"
  classix_string_conversion_allocator_text "${classix_string_conversion_allocator_text}")
file(WRITE "${classix_string_conversion_allocator_header}"
  "${classix_string_conversion_allocator_text}")

file(READ "${classix_string_conversion_cpp}" classix_string_conversion_text)
if(NOT classix_string_conversion_text MATCHES "classix_p2cstr\\(globals, state\\)")
  classix_replace( "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"kernel/classix_string_conversion.h\""
    classix_string_conversion_text "${classix_string_conversion_text}")
  foreach(entry IN ITEMS "p2cstr:classix_p2cstr" "c2pstr:classix_c2pstr")
    classix_replace( ":" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 handler)
    classix_replace(
      "void InterfaceLib_${name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${handler}(globals, state);\n}"
      classix_string_conversion_text "${classix_string_conversion_text}")
  endforeach()
endif()
if(NOT classix_string_conversion_text MATCHES
    "classix_p2cstr\\(globals, state\\)" OR
   NOT classix_string_conversion_text MATCHES
    "classix_c2pstr\\(globals, state\\)")
  message(FATAL_ERROR "Could not patch Classix Pascal/C string conversions")
endif()
file(WRITE "${classix_string_conversion_cpp}" "${classix_string_conversion_text}")

target_sources(classix-interfacelib PRIVATE
  "${CMAKE_SOURCE_DIR}/src/kernel/classix_string_conversion.cpp")

add_executable(classix-string-conversions-test
  "${CMAKE_SOURCE_DIR}/tests/classix-string-conversions.cpp"
  "${CMAKE_SOURCE_DIR}/src/kernel/classix_allocator.cpp"
  "${CMAKE_SOURCE_DIR}/src/mem/guest_memory.cpp")
target_include_directories(classix-string-conversions-test PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${classix_compat_dir}/InterfaceLib")
target_compile_options(classix-string-conversions-test PRIVATE
  -fexceptions -frtti -UNDEBUG)
target_link_libraries(classix-string-conversions-test PRIVATE classix-pef
  "-framework CoreFoundation")
add_dependencies(classix-string-conversions-test classix-interfacelib)
add_test(NAME classix-string-conversions
  COMMAND classix-string-conversions-test "$<TARGET_FILE:classix-interfacelib>")
