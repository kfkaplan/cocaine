# ClassixInterfaceBundle patches; included in Classix execution order.
  set(classix_interface_bundle "${CMAKE_CURRENT_BINARY_DIR}/ClassixInterfaceLib.bundle")
  file(MAKE_DIRECTORY "${classix_interface_bundle}/Contents")
  configure_file(cmake/ClassixInterfaceLib-Info.plist
    "${classix_interface_bundle}/Contents/Info.plist" COPYONLY)
  add_custom_target(classix-interfacelib-bundle
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${classix_interface_bundle}/Contents/MacOS"
      "${classix_interface_bundle}/Contents/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "$<TARGET_FILE:classix-interfacelib>"
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
      "${classix_head_app}"
      "${classix_interface_bundle}/Contents/Resources/InterfaceLibHead.app"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${classix_interface_bundle}/Contents/Resources/InterfaceLibHead.app/Contents/Frameworks"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "$<TARGET_FILE:classix-host-identity>"
      "${classix_interface_bundle}/Contents/Resources/InterfaceLibHead.app/Contents/Frameworks/"
    DEPENDS classix-interfacelib classix-interfacelib-head classix-host-identity
    VERBATIM)
  target_sources(cocaine PRIVATE src/kernel/classix.cpp src/kernel/classix_allocator.cpp
    src/kernel/classix_pef.cpp src/kernel/classic68k.cpp src/kernel/classic68k_traps.cpp
    src/kernel/classic_region.cpp src/kernel/classic68k_vbl.cpp src/kernel/classic68k_sane.cpp
    src/kernel/classic_qd.cpp src/kernel/classic_fs.cpp src/kernel/classix_filesystem_client.cpp
    src/kernel/classic_integrated.cpp
    src/kernel/classic_integrated.mm
    src/audio/classic_sound.cpp
    src/audio/classic_sound_file.cpp
    ${classix_SOURCE_DIR}/MathLib/MathLibSymbols.cpp
    src/kernel/classix_stdclib.cpp
    src/kernel/classix_stub_libs.cpp
    src/kernel/classix_threads.cpp)
  # cocaine's own StdCLib and cooperative Thread Manager (Classix's StdCLib is
  # 32-bit-only and its ThreadsLib mostly unimplemented).
  set_source_files_properties(src/kernel/classix_stdclib.cpp src/kernel/classix_threads.cpp
    PROPERTIES COMPILE_OPTIONS "-fexceptions;-frtti")
  target_include_directories(cocaine PRIVATE
    ${classix_SOURCE_DIR}/ClassixCore
    ${classix_SOURCE_DIR}/ClassixCore/PEF
    ${classix_SOURCE_DIR}/ClassixCore/CFM
    ${classix_SOURCE_DIR}/ClassixCore/Libraries
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment)
  target_include_directories(cocaine PRIVATE
    ${classix_SOURCE_DIR}/ClassixCore/Common
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM)
  set_source_files_properties(src/kernel/classix_allocator.cpp src/kernel/classix_pef.cpp
    src/kernel/classic_fs.cpp src/kernel/classix_filesystem_client.cpp
    PROPERTIES
    COMPILE_OPTIONS "-fexceptions;-frtti")
  target_compile_definitions(cocaine PRIVATE COCAINE_CLASSIX_EXPERIMENT)
  target_compile_definitions(cocaine PRIVATE
    COCAINE_CLASSIX_INTERFACE_LIB_PATH="${classix_interface_bundle}")
  add_dependencies(cocaine classix-interfacelib-bundle)
  target_link_libraries(cocaine PRIVATE classix-pef musashi "-framework CoreText" "-framework CoreServices")
