# ClassixPPCTargets patches; included in Classix execution order.
  add_library(classix-pef STATIC
    ${classix_SOURCE_DIR}/Classix/VirtualMachine.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/FragmentManager.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/LibraryResolutionException.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/LibraryResolver.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/PEFLibraryResolver.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/PEFRelocator.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/PEFSymbolResolver.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/SymbolResolutionException.cpp
    ${classix_SOURCE_DIR}/ClassixCore/CFM/SymbolResolver.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/AccessViolationException.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/FourCharCode.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/FileMapping.cpp
    ${CMAKE_SOURCE_DIR}/src/kernel/classix_memory_mapping.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/StackPreparator.cpp
    ${classix_native_symbol_patch}
    ${classix_gestalt_patch}
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/Managers.cpp
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ResourceManager.cpp
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ThreadManager.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PEF/Container.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PEF/Export.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PEF/ImportedLibrary.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PEF/ImportedSymbol.cpp
    ${classix_pef_section_patch}
    ${classix_SOURCE_DIR}/ClassixCore/PEF/LoaderSection.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PEF/Relocation.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PEF/Structures.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/InstructionDispatcher.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/NativeCall.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/TrapException.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Disassembler/DisassembledOpcode.cpp
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Disassembler/InstructionDecoder.cpp
    ${classix_interpreter_sources})
  target_include_directories(classix-pef PUBLIC
    src
    ${classix_SOURCE_DIR}
    ${classix_SOURCE_DIR}/ClassixCore
    ${classix_SOURCE_DIR}/Classix
    ${classix_SOURCE_DIR}/ClassixCore/CFM
    ${classix_SOURCE_DIR}/ClassixCore/Common
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter
    ${classix_SOURCE_DIR}/ClassixCore/Libraries
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment
    ${classix_SOURCE_DIR}/ClassixCore/PEF
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Disassembler
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM)
  target_compile_options(classix-pef PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-pef PUBLIC classix-mathlib)
