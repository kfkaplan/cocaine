cmake_minimum_required(VERSION 3.20)
project(cocaine LANGUAGES CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/src/viewer/clipboard_guest.py")
file(READ "${CMAKE_SOURCE_DIR}/src/viewer/clipboard_guest.py" clipboard_guest)
file(WRITE "${CMAKE_BINARY_DIR}/clipboard_guest.inc"
  "R\"COCAINE_GUEST(${clipboard_guest})COCAINE_GUEST\"")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/src/viewer/windows_guest.py")
file(READ "${CMAKE_SOURCE_DIR}/src/viewer/windows_guest.py" windows_guest)
file(WRITE "${CMAKE_BINARY_DIR}/windows_guest.inc"
  "R\"COCAINE_GUEST(${windows_guest})COCAINE_GUEST\"")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/src/kernel/classix_color_guest.py")
file(READ "${CMAKE_SOURCE_DIR}/src/kernel/classix_color_guest.py" classix_color_guest)
file(WRITE "${CMAKE_BINARY_DIR}/classix_color_guest.inc"
  "R\"COCAINE_GUEST(${classix_color_guest})COCAINE_GUEST\"")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/src/kernel/classic_filesystem_guest.py"
  "${CMAKE_SOURCE_DIR}/src/kernel/classix_quicktime_guest.py")
file(READ "${CMAKE_SOURCE_DIR}/src/kernel/classic_filesystem_guest.py" classic_filesystem_guest)
file(READ "${CMAKE_SOURCE_DIR}/src/kernel/classix_quicktime_guest.py" classix_quicktime_guest)
string(REPLACE "# CLASSIX_QUICKTIME_SERVICE" "${classix_quicktime_guest}"
  classic_filesystem_guest "${classic_filesystem_guest}")
file(WRITE "${CMAKE_BINARY_DIR}/classic_filesystem_guest.inc"
  "R\"COCAINE_GUEST(${classic_filesystem_guest})COCAINE_GUEST\"")

add_executable(cocaine
  src/main.cpp
  src/log.cpp
  src/mem/guest_memory.cpp
  src/macho/macho.cpp
  src/macho/classic.cpp
  src/cpu/ppc/ppc_interp.cpp
  src/cpu/ppc/ppc_jit.cpp
  src/cpu/ppc/altivec.cpp
  src/cpu/x86/x86_interp.cpp
  src/cpu/x86/x86_jit.cpp
  src/cpu/x86/f80.cpp
  src/cpu/x86/x87.cpp
  src/cpu/x86/sse.cpp
  src/kernel/process.cpp
  src/kernel/bluebox.cpp
  src/kernel/syscalls.cpp
  src/kernel/aio.cpp
  src/kernel/sysctl.cpp
  src/kernel/mach.cpp
  src/kernel/commpage.cpp
  src/kernel/paths.cpp
  src/kernel/files.cpp
  src/kernel/sockets.cpp
  src/kernel/ipc.cpp
  src/kernel/iokit.cpp
  src/session/session.cpp
  src/session/pacing.cpp
  src/session/art.cpp
  src/viewer/viewer.mm
  src/viewer/integrate.mm
  src/viewer/integrate_records.cpp
  src/viewer/host_identity.mm
  src/viewer/picker.mm
  src/viewer/clipboard.mm
  src/kernel/threads.cpp
  src/kernel/processes.cpp
  src/kernel/signals.cpp
  src/kernel/protect.cpp
  src/kernel/hooks.cpp
  src/kernel/menu_bridge.cpp
  src/kernel/window_bridge.cpp
  src/kernel/panels.cpp
  src/kernel/wallpaper.cpp
  src/gl/gl.cpp
  src/al/al.cpp
  src/audio/coreaudio.cpp
  src/audio/midi.cpp
)

target_include_directories(cocaine PRIVATE src "${CMAKE_BINARY_DIR}")
target_compile_options(cocaine PRIVATE
  -Wall -Wextra -Wno-unused-parameter
  -fno-exceptions -fno-rtti -fno-strict-aliasing
)

# The CPU cores do guest floating point with host floating point, so the
# compiler must not fuse multiply-adds or assume the default rounding mode.
set_source_files_properties(
  src/cpu/ppc/ppc_interp.cpp
  src/cpu/ppc/altivec.cpp
  src/cpu/x86/x86_interp.cpp
  src/cpu/x86/x87.cpp
  src/cpu/x86/sse.cpp
  PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-frounding-math")

set_source_files_properties(src/viewer/viewer.mm src/viewer/integrate.mm src/viewer/picker.mm
  src/viewer/clipboard.mm src/viewer/host_identity.mm
  src/kernel/classic_integrated.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(cocaine PRIVATE "-framework MetalKit" "-framework Metal" "-framework CoreFoundation" "-framework IOKit" "-framework Cocoa" "-framework CoreImage" "-framework UniformTypeIdentifiers" "-framework QuartzCore" "-framework CoreGraphics" "-framework ImageIO" "-framework OpenGL" "-framework OpenAL" "-framework AudioToolbox" "-framework AudioUnit" "-framework CoreAudio")

option(COCAINE_CLASSIX_EXPERIMENT "Build the experimental Classix bridge and 68k runtime" OFF)
if(COCAINE_CLASSIX_EXPERIMENT)
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixPPC.cmake")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterface.cmake")
endif()

enable_testing()
add_executable(classic-fork-test tests/classic-fork.cpp src/macho/classic.cpp)
target_include_directories(classic-fork-test PRIVATE src)
add_test(NAME classic-fork COMMAND classic-fork-test)
add_executable(guest-memory-test tests/guest-memory.cpp src/mem/guest_memory.cpp)
target_include_directories(guest-memory-test PRIVATE src)
add_test(NAME guest-memory COMMAND guest-memory-test)
add_executable(mach-message-test tests/mach-message.cpp)
target_include_directories(mach-message-test PRIVATE src)
add_test(NAME mach-message COMMAND mach-message-test)
add_executable(display-pixels-test tests/display-pixels.cpp)
target_include_directories(display-pixels-test PRIVATE src)
add_test(NAME display-pixels COMMAND display-pixels-test)
add_executable(integrate-records-test tests/integrate.cpp src/viewer/integrate_records.cpp)
target_include_directories(integrate-records-test PRIVATE src)
add_test(NAME integrate-records COMMAND integrate-records-test)
find_program(COCAINE_MENU_TEST_PYTHON NAMES python3)
if(COCAINE_MENU_TEST_PYTHON)
  foreach(menu_arch ppc i386)
    add_test(NAME leopard-menu-${menu_arch}
      COMMAND "${COCAINE_MENU_TEST_PYTHON}" "${CMAKE_SOURCE_DIR}/tests/leopard-menu.py"
        "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5" "${menu_arch}")
    set_tests_properties(leopard-menu-${menu_arch} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
    add_test(NAME leopard-menu-carbon-${menu_arch}
      COMMAND "${COCAINE_MENU_TEST_PYTHON}" "${CMAKE_SOURCE_DIR}/tests/leopard-menu.py"
        "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5" "${menu_arch}" carbon)
    set_tests_properties(leopard-menu-carbon-${menu_arch} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
    add_test(NAME leopard-window-${menu_arch}
      COMMAND "${COCAINE_MENU_TEST_PYTHON}" "${CMAKE_SOURCE_DIR}/tests/leopard-menu.py"
        "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5" "${menu_arch}" window)
    set_tests_properties(leopard-window-${menu_arch} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
  endforeach()
endif()
add_executable(ui-scale-test tests/ui-scale.cpp)
target_include_directories(ui-scale-test PRIVATE src)
add_test(NAME ui-scale COMMAND ui-scale-test)
add_executable(input-notify-test tests/input-notify.cpp)
target_include_directories(input-notify-test PRIVATE src)
add_test(NAME input-notify COMMAND input-notify-test)
add_executable(vertex-copy-test tests/vertex-copy.cpp)
target_include_directories(vertex-copy-test PRIVATE src)
add_test(NAME vertex-copy COMMAND vertex-copy-test)
add_executable(ppc-fpscr-test tests/ppc-fpscr.cpp src/cpu/ppc/ppc_interp.cpp
  src/cpu/ppc/ppc_jit.cpp src/cpu/ppc/altivec.cpp src/log.cpp)
target_include_directories(ppc-fpscr-test PRIVATE src)
add_test(NAME ppc-fpscr COMMAND ppc-fpscr-test)
set_tests_properties(ppc-fpscr PROPERTIES ENVIRONMENT "COCAINE_JIT=1")
add_test(NAME bluebox COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/bluebox.py $<TARGET_FILE:cocaine>)
if(COCAINE_CLASSIX_EXPERIMENT)
  add_executable(classic68k-traps-test tests/classic68k-traps.cpp
    src/kernel/classic68k_traps.cpp)
  target_include_directories(classic68k-traps-test PRIVATE src)
  add_test(NAME classic68k-traps COMMAND classic68k-traps-test)
  add_executable(classic68k-vbl-test tests/classic68k-vbl.cpp
    src/kernel/classic68k_vbl.cpp)
  target_include_directories(classic68k-vbl-test PRIVATE src)
  add_test(NAME classic68k-vbl COMMAND classic68k-vbl-test)
  add_executable(classic68k-sane-test tests/classic68k-sane.cpp
    src/kernel/classic68k_sane.cpp)
  target_include_directories(classic68k-sane-test PRIVATE src)
  target_link_libraries(classic68k-sane-test PRIVATE musashi "-framework CoreServices")
  add_test(NAME classic68k-sane COMMAND classic68k-sane-test)
  add_executable(classic-m68k-test tests/classic-m68k.cpp)
  target_link_libraries(classic-m68k-test PRIVATE musashi)
  add_test(NAME classic-m68k COMMAND classic-m68k-test)
  add_executable(classic-region-test tests/classic-region.cpp src/kernel/classic_region.cpp)
  target_include_directories(classic-region-test PRIVATE src)
  target_compile_options(classic-region-test PRIVATE -UNDEBUG)
  add_test(NAME classic-region COMMAND classic-region-test)
  add_library(classic-runtime-core STATIC src/kernel/classic68k.cpp
    src/kernel/classic68k_vbl.cpp src/kernel/classic68k_sane.cpp
    src/kernel/classic68k_traps.cpp src/kernel/classic_region.cpp src/macho/classic.cpp)
  target_include_directories(classic-runtime-core PUBLIC src)
  target_link_libraries(classic-runtime-core PUBLIC musashi classic-sound-input "-framework CoreText"
    "-framework CoreGraphics" "-framework CoreFoundation" "-framework CoreServices")

  add_executable(classic-runtime-test tests/classic-runtime.cpp
    tests/classic-runtime-sound.cpp tests/classic-runtime-memory.cpp
    tests/classic-runtime-resources.cpp tests/classic-runtime-window-dialog.cpp
    tests/classic-runtime-quickdraw.cpp tests/classic-runtime-file.cpp)
  target_link_libraries(classic-runtime-test PRIVATE classic-runtime-core)
  add_test(NAME classic-runtime COMMAND classic-runtime-test)

  function(add_classic_runtime_manager_test target source definition)
    add_executable(${target} ${source} tests/classic-runtime-manager-main.cpp)
    target_compile_definitions(${target} PRIVATE ${definition})
    target_link_libraries(${target} PRIVATE classic-runtime-core)
  endfunction()
  add_classic_runtime_manager_test(classic-runtime-memory-test
    tests/classic-runtime-memory.cpp COCAINE_TEST_CLASSIC_MEMORY)
  add_classic_runtime_manager_test(classic-runtime-resources-test
    tests/classic-runtime-resources.cpp COCAINE_TEST_CLASSIC_RESOURCES)
  add_classic_runtime_manager_test(classic-runtime-quickdraw-test
    tests/classic-runtime-quickdraw.cpp COCAINE_TEST_CLASSIC_QUICKDRAW)
  add_classic_runtime_manager_test(classic-runtime-window-dialog-test
    tests/classic-runtime-window-dialog.cpp COCAINE_TEST_CLASSIC_WINDOW_DIALOG)
  add_classic_runtime_manager_test(classic-runtime-sound-test
    tests/classic-runtime-sound.cpp COCAINE_TEST_CLASSIC_SOUND)
  add_classic_runtime_manager_test(classic-runtime-file-test
    tests/classic-runtime-file.cpp COCAINE_TEST_CLASSIC_FILE)
  add_test(NAME classic-runtime-memory COMMAND classic-runtime-memory-test)
  add_test(NAME classic-runtime-resources COMMAND classic-runtime-resources-test)
  add_test(NAME classic-runtime-quickdraw COMMAND classic-runtime-quickdraw-test)
  add_test(NAME classic-runtime-window-dialog COMMAND classic-runtime-window-dialog-test)
  add_test(NAME classic-runtime-sound COMMAND classic-runtime-sound-test)
  add_test(NAME classic-standard-file COMMAND classic-runtime-file-test)
  add_test(NAME classic-working-directory
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-working-directory.py
      $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classic-working-directory PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240
    ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
  add_test(NAME classic-resource-create
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-resource-create.py
      $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classic-resource-create PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240
    ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
  add_test(NAME classic-filesystem-service
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-filesystem-service.py
      $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5"
      "${CMAKE_SOURCE_DIR}/src/kernel/classic_filesystem_guest.py")
  set_tests_properties(classic-filesystem-service PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
  add_test(NAME classix-quicktime-helper
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classix-quicktime-helper.py
      $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-quicktime-helper PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
  add_executable(classix-quicktime-bridge-test tests/classix-quicktime-bridge.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp
    src/kernel/classic_region.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-quicktime-bridge-test PRIVATE src
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-quicktime-bridge-test PRIVATE -fexceptions -frtti -UNDEBUG)
  target_link_libraries(classix-quicktime-bridge-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation"
    "-framework IOSurface")
  add_dependencies(classix-quicktime-bridge-test classix-interfacelib)
  add_test(NAME classix-quicktime-bridge COMMAND classix-quicktime-bridge-test
    "$<TARGET_FILE:classix-interfacelib>" "$<TARGET_FILE:cocaine>"
    "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-quicktime-bridge PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
  add_executable(classix-filesystem-client-test tests/classix-filesystem-client.cpp
    src/kernel/classix_filesystem_client.cpp)
  target_include_directories(classix-filesystem-client-test PRIVATE src "${CMAKE_BINARY_DIR}")
  add_test(NAME classix-filesystem-client
    COMMAND classix-filesystem-client-test $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-filesystem-client PROPERTIES TIMEOUT 90)
  add_executable(classic-integrated-test tests/classic-integrated.cpp
    src/kernel/classic_integrated.cpp)
  target_include_directories(classic-integrated-test PRIVATE src)
  add_test(NAME classic-integrated COMMAND classic-integrated-test)
  add_executable(classic-integrated-native-test tests/classic-integrated-native.mm
    src/kernel/classic_integrated.mm src/kernel/classic_integrated.cpp src/viewer/host_identity.mm
    src/kernel/classic68k.cpp src/kernel/classic68k_vbl.cpp src/kernel/classic68k_sane.cpp
    src/kernel/classic68k_traps.cpp src/kernel/classic_region.cpp
    src/macho/classic.cpp)
  target_include_directories(classic-integrated-native-test PRIVATE src)
  target_compile_options(classic-integrated-native-test PRIVATE -fobjc-arc)
  target_link_libraries(classic-integrated-native-test PRIVATE musashi classic-sound-input "-framework MetalKit" "-framework Metal" "-framework QuartzCore" "-framework Cocoa"
    "-framework CoreText" "-framework CoreGraphics" "-framework CoreImage" "-framework CoreFoundation" "-framework CoreServices")
  add_test(NAME classic-integrated-native COMMAND classic-integrated-native-test)
  set_tests_properties(classic-integrated-native PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-integrated-event-polling
    COMMAND classic-integrated-native-test --event-polling)
  set_tests_properties(classic-integrated-event-polling PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-integrated-interpolation
    COMMAND classic-integrated-native-test --interpolation)
  set_tests_properties(classic-integrated-interpolation PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-integrated-menu-identity
    COMMAND classic-integrated-native-test --menu-identity)
  set_tests_properties(classic-integrated-menu-identity PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-integrated-standard-file-background
    COMMAND classic-integrated-native-test --standard-file-background)
  set_tests_properties(classic-integrated-standard-file-background PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 20)
  add_test(NAME classic-integrated-fullscreen
    COMMAND classic-integrated-native-test --fullscreen)
  set_tests_properties(classic-integrated-fullscreen PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-launch
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-launch.py $<TARGET_FILE:cocaine>)
  add_test(NAME classic-window
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-window.py $<TARGET_FILE:cocaine>)
  set_tests_properties(classic-window PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-integrated-presentation
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-window.py $<TARGET_FILE:cocaine>
      --integrated-presentation)
  set_tests_properties(classic-integrated-presentation PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME classic-monochrome-quickdraw
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classic-monochrome.py $<TARGET_FILE:cocaine>)
  set_tests_properties(classic-monochrome-quickdraw PROPERTIES SKIP_RETURN_CODE 77)
  add_executable(classix-bridge-test tests/classix-bridge.cpp src/kernel/classix_math.cpp
    src/cpu/ppc/ppc_interp.cpp src/cpu/ppc/ppc_jit.cpp src/cpu/ppc/altivec.cpp src/log.cpp)
  target_include_directories(classix-bridge-test PRIVATE src)
  target_link_libraries(classix-bridge-test PRIVATE classix-mathlib)
  target_sources(cocaine PRIVATE src/kernel/classix_math.cpp)
  add_test(NAME classix-bridge COMMAND classix-bridge-test)
  set_tests_properties(classix-bridge PROPERTIES ENVIRONMENT "COCAINE_JIT=1")
  add_executable(classix-mathlib-test tests/classix-mathlib.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-mathlib-test PRIVATE src)
  target_link_libraries(classix-mathlib-test PRIVATE classix-pef "-framework CoreFoundation")
  add_test(NAME classix-mathlib COMMAND classix-mathlib-test)
  add_test(NAME classix-guest
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classix-guest.py $<TARGET_FILE:cocaine>
      "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-guest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
  add_test(NAME classix-pef
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/classix-pef.py $<TARGET_FILE:cocaine>)
  add_executable(classix-fragments-test tests/classix-fragments.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-fragments-test PRIVATE src ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-fragments-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-fragments-test PRIVATE classix-pef "-framework CoreFoundation")
  add_dependencies(classix-fragments-test classix-interfacelib-bundle)
  add_test(NAME classix-fragments COMMAND classix-fragments-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-allocator-test tests/classix-allocator.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-allocator-test PRIVATE src)
  target_compile_options(classix-allocator-test PRIVATE -fexceptions -frtti -UNDEBUG)
  target_link_libraries(classix-allocator-test PRIVATE classix-pef)
  add_test(NAME classix-allocator COMMAND classix-allocator-test)
  add_executable(classix-fneg-test tests/classix-fneg.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-fneg-test PRIVATE src)
  target_compile_options(classix-fneg-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-fneg-test PRIVATE classix-pef)
  add_test(NAME classix-fneg COMMAND classix-fneg-test)
  add_executable(classix-interpreter-test tests/classix-interpreter.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-interpreter-test PRIVATE src)
  target_compile_options(classix-interpreter-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-interpreter-test PRIVATE classix-pef)
  add_test(NAME classix-interpreter COMMAND classix-interpreter-test)
  add_executable(classix-sound-test tests/classix-sound.cpp src/audio/classic_sound.cpp
    src/audio/classic_sound_file.cpp)
  target_include_directories(classix-sound-test PRIVATE src)
  target_link_libraries(classix-sound-test PRIVATE "-framework AudioUnit" "-framework CoreAudio")
  add_test(NAME classix-sound COMMAND classix-sound-test)
  add_executable(classic-sound-input-test tests/classic-sound-input.cpp)
  target_link_libraries(classic-sound-input-test PRIVATE classic-sound-input)
  target_compile_options(classic-sound-input-test PRIVATE -UNDEBUG)
  add_test(NAME classic-sound-input COMMAND classic-sound-input-test)
  add_executable(classic-sound-recorder-test tests/classic-sound-recorder.mm)
  target_compile_options(classic-sound-recorder-test PRIVATE -fobjc-arc)
  target_link_libraries(classic-sound-recorder-test PRIVATE classic-sound-input)
  add_test(NAME classic-sound-recorder COMMAND classic-sound-recorder-test)
  set_tests_properties(classic-sound-recorder PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10)
  add_executable(classix-sound-file-test tests/classix-sound-file.cpp
    src/audio/classic_sound_file.cpp)
  target_include_directories(classix-sound-file-test PRIVATE src)
  add_test(NAME classix-sound-file COMMAND classix-sound-file-test)
  add_executable(classix-sound-file-api-test tests/classix-sound-file-api.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-sound-file-api-test PRIVATE src
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-sound-file-api-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-sound-file-api-test PRIVATE classix-pef "-framework CoreFoundation")
  add_dependencies(classix-sound-file-api-test classix-interfacelib-bundle)
  add_test(NAME classix-sound-file-api COMMAND classix-sound-file-api-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_test(NAME classix-sound-file-api-leopard COMMAND classix-sound-file-api-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
    $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-sound-file-api-leopard PROPERTIES TIMEOUT 120)
  add_executable(classix-file-eof-test tests/classix-file-eof.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-file-eof-test PRIVATE src
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-file-eof-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-file-eof-test PRIVATE classix-pef "-framework CoreFoundation")
  add_dependencies(classix-file-eof-test classix-interfacelib-bundle)
  add_test(NAME classix-file-eof COMMAND classix-file-eof-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_test(NAME classix-file-eof-leopard COMMAND classix-file-eof-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
    $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-file-eof-leopard PROPERTIES TIMEOUT 120)
  add_executable(classix-music-test tests/classix-music.cpp src/audio/classix_music.cpp)
  target_include_directories(classix-music-test PRIVATE src)
  add_test(NAME classix-music COMMAND classix-music-test)
  add_executable(classix-pict-test tests/classix-pict.cpp src/kernel/classix_pict.cpp)
  target_include_directories(classix-pict-test PRIVATE src)
  target_link_libraries(classix-pict-test PRIVATE "-framework CoreGraphics")
  target_link_libraries(classix-pict-test PRIVATE "-framework CoreFoundation")
  add_test(NAME classix-pict COMMAND classix-pict-test)
  add_executable(classix-bitmap-font-test tests/classix-bitmap-font.cpp
    src/kernel/classix_bitmap_font.cpp src/kernel/classix_text_shim.cpp)
  target_include_directories(classix-bitmap-font-test PRIVATE src)
  target_link_libraries(classix-bitmap-font-test PRIVATE "-framework CoreGraphics")
  add_test(NAME classix-bitmap-font COMMAND classix-bitmap-font-test)
  if(EXISTS "${CMAKE_SOURCE_DIR}/sysroots/10.5/System/Library/Fonts")
    set_tests_properties(classix-bitmap-font PROPERTIES
      ENVIRONMENT "COCAINE_SYSROOT=${CMAKE_SOURCE_DIR}/sysroots/10.5")
  endif()
  add_executable(classix-text-layout-test
    tests/classix-text-layout.cpp src/kernel/classix_text_layout.cpp)
  target_include_directories(classix-text-layout-test PRIVATE src)
  add_test(NAME classix-text-layout COMMAND classix-text-layout-test)
  add_executable(classix-textbox-test tests/classix-textbox.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp
    src/kernel/classic_region.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-textbox-test PRIVATE src
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-textbox-test PRIVATE -fexceptions -frtti -UNDEBUG)
  target_link_libraries(classix-textbox-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-textbox-test classix-interfacelib)
  add_test(NAME classix-textbox COMMAND classix-textbox-test
    "$<TARGET_FILE:classix-interfacelib>")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixWindowList.cmake")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixPresentation.cmake")
  add_executable(classix-window-invalidation-test tests/classix-window-invalidation.cpp)
  target_include_directories(classix-window-invalidation-test PRIVATE src)
  add_test(NAME classix-window-invalidation COMMAND classix-window-invalidation-test)
  add_executable(classix-event-queue-test tests/classix-event-queue.cpp)
  target_include_directories(classix-event-queue-test PRIVATE cmake)
  add_test(NAME classix-event-queue COMMAND classix-event-queue-test)
  add_executable(classix-ipc-test tests/classix-ipc.cpp)
  target_include_directories(classix-ipc-test PRIVATE src)
  add_test(NAME classix-ipc COMMAND classix-ipc-test)
  add_executable(classix-events-test tests/classix-events.cpp)
  target_include_directories(classix-events-test PRIVATE src)
  add_test(NAME classix-events COMMAND classix-events-test)
  add_executable(classix-screen-compositor-test tests/classix-screen-compositor.cpp)
  target_include_directories(classix-screen-compositor-test PRIVATE cmake)
  add_test(NAME classix-screen-compositor COMMAND classix-screen-compositor-test)
  add_executable(classix-screen-port-test tests/classix-screen-port.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp src/mem/guest_memory.cpp
    ${classix_SOURCE_DIR}/ClassixCore/Common/AccessViolationException.cpp)
  target_include_directories(classix-screen-port-test PRIVATE src
    ${classix_compat_dir}/InterfaceLib
    ${classix_SOURCE_DIR}/ClassixCore/Common
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM)
  target_compile_options(classix-screen-port-test PRIVATE -fexceptions -frtti -UNDEBUG)
  target_link_libraries(classix-screen-port-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_test(NAME classix-screen-port COMMAND classix-screen-port-test)
  add_executable(classix-quickdraw-random-test tests/classix-quickdraw-random.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_cport.cpp
    src/kernel/classix_copybits.cpp src/kernel/classix_region.cpp
    src/kernel/classix_pict.cpp src/kernel/classic_region.cpp
    src/mem/guest_memory.cpp)
  target_include_directories(classix-quickdraw-random-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-quickdraw-random-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-quickdraw-random-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-quickdraw-random-test classix-interfacelib-bundle cocaine)
  add_test(NAME classix-quickdraw-random
    COMMAND classix-quickdraw-random-test
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
      "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  add_test(NAME classix-clip-set
    COMMAND classix-quickdraw-random-test
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
      "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5" --clip-only)
  add_executable(classix-pixpat-test tests/classix-pixpat.cpp
    src/kernel/classix_pixpat_resource.cpp)
  target_include_directories(classix-pixpat-test PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_compile_options(classix-pixpat-test PRIVATE -fexceptions -UNDEBUG)
  add_test(NAME classix-pixpat COMMAND classix-pixpat-test)
  add_executable(classix-pixpat-runtime-test tests/classix-pixpat-runtime.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp
    src/kernel/classic_region.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-pixpat-runtime-test PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${classix_compat_dir}/InterfaceLib")
  target_compile_options(classix-pixpat-runtime-test PRIVATE -fexceptions -frtti -UNDEBUG)
  target_link_libraries(classix-pixpat-runtime-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-pixpat-runtime-test classix-interfacelib)
  add_test(NAME classix-pixpat-runtime COMMAND classix-pixpat-runtime-test
    "$<TARGET_FILE:classix-interfacelib>")
  add_executable(classix-cicon-test tests/classix-cicon.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp
    src/kernel/classic_region.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-cicon-test PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${classix_compat_dir}/InterfaceLib")
  target_compile_options(classix-cicon-test PRIVATE -fexceptions -frtti -UNDEBUG)
  target_link_libraries(classix-cicon-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-cicon-test classix-interfacelib)
  add_test(NAME classix-cicon COMMAND classix-cicon-test
    "$<TARGET_FILE:classix-interfacelib>")
  set(classix_font_test_root "${CMAKE_CURRENT_BINARY_DIR}/classix-font-test-root")
  file(MAKE_DIRECTORY "${classix_font_test_root}/.cocaine/classix/fonts")
  file(WRITE "${classix_font_test_root}/.cocaine/classix/fonts/families.tsv"
    "25000\tFixture Family\tHelvetica\n")
  add_test(NAME classix-quickdraw-font-catalog
    COMMAND classix-quickdraw-random-test
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
      "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-quickdraw-font-catalog PROPERTIES
    ENVIRONMENT "COCAINE_SYSROOT=${classix_font_test_root};COCAINE_TEST_FONT_CATALOG=1")
  add_executable(classix-text-font-test tests/classix-text-font.cpp)
  target_include_directories(classix-text-font-test PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(classix-text-font-test PRIVATE
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation")
  add_test(NAME classix-text-font COMMAND classix-text-font-test)
  add_test(NAME classix-text-font-invalid COMMAND classix-text-font-test invalid)
  add_executable(classix-window-refcon-test tests/classix-window-refcon.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-window-refcon-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-window-refcon-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-window-refcon-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreFoundation")
  add_dependencies(classix-window-refcon-test classix-interfacelib-bundle)
  add_test(NAME classix-window-refcon COMMAND classix-window-refcon-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-resource-lookup-test tests/classix-resource-lookup.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp src/mem/guest_memory.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp
    ${classix_resource_types_cpp})
  target_include_directories(classix-resource-lookup-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-resource-lookup-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-resource-lookup-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-resource-lookup-test classix-interfacelib-bundle)
  add_test(NAME classix-resource-lookup COMMAND classix-resource-lookup-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_test(NAME classix-dialog COMMAND classix-resource-lookup-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  set_tests_properties(classix-dialog PROPERTIES ENVIRONMENT "COCAINE_TEST_DIALOG_UI=1")
  add_executable(classix-display-test tests/classix-display.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp src/kernel/classix_pict.cpp)
  target_include_directories(classix-display-test PRIVATE ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-display-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-display-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-display-test classix-interfacelib-bundle)
  add_test(NAME classix-display COMMAND classix-display-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-dialog-text-test tests/classix-dialog-text.mm)
  target_link_libraries(classix-dialog-text-test PRIVATE "-framework Cocoa")
  add_test(NAME classix-dialog-text COMMAND classix-dialog-text-test)
  add_executable(classix-handle-state-test tests/classix-handle-state.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp src/mem/guest_memory.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp)
  target_include_directories(classix-handle-state-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-handle-state-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-handle-state-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-handle-state-test classix-interfacelib-bundle cocaine)
  add_test(NAME classix-handle-state COMMAND classix-handle-state-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
    "$<TARGET_FILE:cocaine>" "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  add_executable(classix-fsspec-test tests/classix-fsspec.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_file_manager.cpp
    src/kernel/classix_filesystem_client.cpp
    src/mem/guest_memory.cpp)
  target_include_directories(classix-fsspec-test PRIVATE
    ${classix_compat_dir}/InterfaceLib "${CMAKE_BINARY_DIR}")
  target_compile_options(classix-fsspec-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-fsspec-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreFoundation")
  add_dependencies(classix-fsspec-test classix-interfacelib-bundle)
  add_test(NAME classix-fsspec COMMAND classix-fsspec-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_test(NAME classix-fsspec-leopard COMMAND classix-fsspec-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
    $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-fsspec-leopard PROPERTIES TIMEOUT 120)
  add_test(NAME classix-alias-leopard COMMAND classix-fsspec-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib"
    $<TARGET_FILE:cocaine> "${CMAKE_SOURCE_DIR}/sysroots/10.5")
  set_tests_properties(classix-alias-leopard PROPERTIES TIMEOUT 120 WORKING_DIRECTORY "/tmp"
    ENVIRONMENT "DYLD_INSERT_LIBRARIES=$<TARGET_FILE:classix-test-home>;COCAINE_TEST_CLASSIX_ALIAS=1")
  add_executable(classix-standard-file-test tests/classix-standard-file.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_file_manager.cpp
    src/kernel/classix_filesystem_client.cpp
    src/mem/guest_memory.cpp)
  target_include_directories(classix-standard-file-test PRIVATE
    ${classix_compat_dir}/InterfaceLib "${CMAKE_BINARY_DIR}")
  target_compile_options(classix-standard-file-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-standard-file-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreFoundation")
  add_dependencies(classix-standard-file-test classix-interfacelib-bundle)
  add_test(NAME classix-standard-file COMMAND classix-standard-file-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_library(classix-test-home SHARED tests/classix-test-home.cpp)
  add_dependencies(classix-fsspec-test classix-test-home)
  add_dependencies(classix-standard-file-test classix-test-home)
  set_tests_properties(classix-fsspec classix-fsspec-leopard classix-standard-file PROPERTIES
    ENVIRONMENT "DYLD_INSERT_LIBRARIES=$<TARGET_FILE:classix-test-home>")
  add_executable(classix-apple-events-test tests/classix-apple-events.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-apple-events-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-apple-events-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-apple-events-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreFoundation")
  add_dependencies(classix-apple-events-test classix-interfacelib-bundle)
  add_test(NAME classix-apple-events
    COMMAND classix-apple-events-test
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-string-to-num-test tests/classix-string-to-num.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-string-to-num-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-string-to-num-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-string-to-num-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreFoundation")
  add_dependencies(classix-string-to-num-test classix-interfacelib-bundle)
  add_test(NAME classix-string-to-num COMMAND classix-string-to-num-test
    "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-mixed-mode-test tests/classix-mixed-mode.cpp
    src/kernel/classix_allocator.cpp src/mem/guest_memory.cpp)
  target_include_directories(classix-mixed-mode-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-mixed-mode-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-mixed-mode-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreFoundation")
  add_dependencies(classix-mixed-mode-test classix-interfacelib-bundle)
  add_test(NAME classix-mixed-mode
    COMMAND classix-mixed-mode-test
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-toolbox-os-test tests/classix-toolbox-os.cpp
    src/kernel/classix_allocator.cpp src/kernel/classix_pict.cpp
    src/kernel/classic_region.cpp src/mem/guest_memory.cpp
    ${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp)
  target_include_directories(classix-toolbox-os-test PRIVATE
    ${classix_compat_dir}/InterfaceLib)
  target_compile_options(classix-toolbox-os-test PRIVATE -fexceptions -frtti)
  target_link_libraries(classix-toolbox-os-test PRIVATE classix-pef
    "-framework CoreGraphics" "-framework CoreText" "-framework CoreFoundation" "-framework IOSurface")
  add_dependencies(classix-toolbox-os-test classix-interfacelib-bundle)
  add_test(NAME classix-toolbox-os
    COMMAND classix-toolbox-os-test
      "${classix_interface_bundle}/Contents/MacOS/ClassixInterfaceLib")
  add_executable(classix-screen-surface-test tests/classix-screen-surface.mm
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.m")
  target_include_directories(classix-screen-surface-test PRIVATE cmake
    "${classix_SOURCE_DIR}/InterfaceLibHead")
  target_compile_options(classix-screen-surface-test PRIVATE -fobjc-arc)
  target_link_libraries(classix-screen-surface-test PRIVATE
    "-framework AppKit" "-framework IOSurface")
  add_test(NAME classix-screen-surface COMMAND classix-screen-surface-test)
  add_executable(classix-window-publication-test tests/classix-window-publication.mm
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILApplication.mm"
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILWindowDelegate.mm"
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.m")
  target_include_directories(classix-window-publication-test PRIVATE cmake
    "${classix_SOURCE_DIR}/InterfaceLibHead" "${classix_SOURCE_DIR}/InterfaceLib"
    "${classix_SOURCE_DIR}/ClassixCore" "${classix_SOURCE_DIR}/ClassixCore/Common")
  target_compile_options(classix-window-publication-test PRIVATE -fobjc-arc)
  target_link_libraries(classix-window-publication-test PRIVATE
    "-framework AppKit" "-framework IOSurface" "-framework ApplicationServices")
  add_test(NAME classix-window-publication COMMAND classix-window-publication-test)
  add_executable(classix-color-picker-test tests/classix-color-picker.mm
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILApplication.mm"
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILWindowDelegate.mm"
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.m")
  target_include_directories(classix-color-picker-test PRIVATE cmake
    "${classix_SOURCE_DIR}/InterfaceLibHead" "${classix_SOURCE_DIR}/InterfaceLib"
    "${classix_SOURCE_DIR}/ClassixCore" "${classix_SOURCE_DIR}/ClassixCore/Common")
  target_compile_options(classix-color-picker-test PRIVATE -fobjc-arc)
  target_link_libraries(classix-color-picker-test PRIVATE
    "-framework AppKit" "-framework IOSurface" "-framework ApplicationServices")
  add_test(NAME classix-color-picker COMMAND classix-color-picker-test)
  add_executable(classix-standard-file-ui-test tests/classix-standard-file-ui.mm
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILApplication.mm"
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXILWindowDelegate.mm"
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.m")
  target_include_directories(classix-standard-file-ui-test PRIVATE cmake
    "${classix_SOURCE_DIR}/InterfaceLibHead" "${classix_SOURCE_DIR}/InterfaceLib"
    "${classix_SOURCE_DIR}/ClassixCore" "${classix_SOURCE_DIR}/ClassixCore/Common")
  target_compile_options(classix-standard-file-ui-test PRIVATE -fobjc-arc)
  target_link_libraries(classix-standard-file-ui-test PRIVATE
    "-framework AppKit" "-framework IOSurface" "-framework ApplicationServices")
  add_test(NAME classix-standard-file-ui COMMAND classix-standard-file-ui-test)
  set_tests_properties(classix-standard-file-ui PROPERTIES TIMEOUT 20)
  add_executable(classix-window-style-test tests/classix-window-style.cpp)
  target_include_directories(classix-window-style-test PRIVATE cmake)
  add_test(NAME classix-window-style COMMAND classix-window-style-test)
  add_executable(classix-window-frame-test tests/classix-window-frame.mm
    "${classix_SOURCE_DIR}/InterfaceLibHead/CXIOSurfaceView.m")
  target_include_directories(classix-window-frame-test PRIVATE cmake
    "${classix_SOURCE_DIR}/InterfaceLibHead")
  target_compile_options(classix-window-frame-test PRIVATE -fobjc-arc)
  target_link_libraries(classix-window-frame-test PRIVATE "-framework AppKit" "-framework IOSurface")
  add_test(NAME classix-window-frame COMMAND classix-window-frame-test)
  # Must stay last: it routes every stub the patches above left untouched.
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixToolbox.cmake")
endif()
add_executable(viewer-resize-test tests/viewer-resize.mm src/viewer/clipboard.mm src/viewer/host_identity.mm
  src/viewer/integrate.mm src/viewer/integrate_records.cpp
  src/macho/classic.cpp src/session/pacing.cpp src/log.cpp)
target_include_directories(viewer-resize-test PRIVATE src "${CMAKE_BINARY_DIR}")
set_source_files_properties(tests/viewer-resize.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(viewer-resize-test PRIVATE "-framework Cocoa" "-framework QuartzCore" "-framework CoreGraphics" "-framework ImageIO")
add_test(NAME viewer-resize COMMAND viewer-resize-test)
set_tests_properties(viewer-resize PROPERTIES SKIP_RETURN_CODE 77)
add_executable(host-identity-test tests/host-identity.mm src/viewer/host_identity.mm src/macho/classic.cpp)
target_include_directories(host-identity-test PRIVATE src)
target_compile_options(host-identity-test PRIVATE -fobjc-arc)
target_link_libraries(host-identity-test PRIVATE "-framework Cocoa" "-framework ApplicationServices")
add_test(NAME host-identity-classic COMMAND host-identity-test classic)
add_test(NAME host-identity-bundle COMMAND host-identity-test bundle)
add_test(NAME host-identity-bundle-executable COMMAND host-identity-test bundle-executable)
add_test(NAME host-identity-bundle-icon COMMAND host-identity-test bundle-icon)
add_test(NAME host-identity-bundle-executable-icon COMMAND host-identity-test bundle-executable-icon)
add_test(NAME host-identity-bundle-missing-icon COMMAND host-identity-test bundle-missing-icon)
set_tests_properties(host-identity-classic host-identity-bundle host-identity-bundle-executable
  host-identity-bundle-icon host-identity-bundle-executable-icon host-identity-bundle-missing-icon
  PROPERTIES SKIP_RETURN_CODE 77)
if(COCAINE_CLASSIX_EXPERIMENT)
  add_library(classix-menu-probe SHARED tests/classix-menu-probe.mm)
  target_compile_options(classix-menu-probe PRIVATE -fobjc-arc)
  target_link_libraries(classix-menu-probe PRIVATE "-framework Cocoa")
  target_compile_definitions(host-identity-test PRIVATE COCAINE_CLASSIX_TEST)
  target_include_directories(host-identity-test PRIVATE
    "${classix_compat_dir}/InterfaceLib" "${classix_SOURCE_DIR}/ClassixCore/Common")
  add_dependencies(host-identity-test classix-interfacelib-bundle classix-menu-probe)
  add_test(NAME host-identity-classix-head COMMAND host-identity-test head
    "${classix_interface_bundle}/Contents/Resources/InterfaceLibHead.app/Contents/MacOS/InterfaceLibHead"
    "$<TARGET_FILE:classix-menu-probe>")
  set_tests_properties(host-identity-classix-head PROPERTIES SKIP_RETURN_CODE 77)
endif()
# The file picker's helper: its plain functions, then the helper as a process
# answering requests from the COCAINE_PICK_* stand-in (never a real panel).
add_executable(picker-test tests/picker.mm src/kernel/paths.cpp src/session/art.cpp src/log.cpp)
target_include_directories(picker-test PRIVATE src)
set_source_files_properties(tests/picker.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-fno-exceptions;-fno-rtti")
target_link_libraries(picker-test PRIVATE "-framework Cocoa" "-framework UniformTypeIdentifiers" "-framework CoreGraphics" "-framework ImageIO")
add_test(NAME picker COMMAND picker-test)
add_executable(picker-process-test tests/picker-process.cpp)
target_include_directories(picker-process-test PRIVATE src)
add_test(NAME picker-process COMMAND picker-process-test $<TARGET_FILE:cocaine>)
add_executable(clipboard-test tests/clipboard.mm src/viewer/clipboard.mm)
target_include_directories(clipboard-test PRIVATE src "${CMAKE_BINARY_DIR}")
set_source_files_properties(tests/clipboard.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(clipboard-test PRIVATE "-framework Cocoa" "-framework ImageIO")
add_test(NAME clipboard-bridge COMMAND clipboard-test $<TARGET_FILE:cocaine>
  "${CMAKE_SOURCE_DIR}/sysroots/10.5" "${CMAKE_SOURCE_DIR}/src/viewer/clipboard_guest.py")
set_tests_properties(clipboard-bridge PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120
  ENVIRONMENT "COCAINE_NO_VIEWER=1")
add_test(NAME preview-clipboard COMMAND clipboard-test $<TARGET_FILE:cocaine>
  "${CMAKE_SOURCE_DIR}/sysroots/10.5" --preview)
set_tests_properties(preview-clipboard PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 160)
# The ARM64 instruction encodings the PowerPC translator emits, against the
# system's assembler.
add_test(NAME arm64-encodings
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/a64-check.sh ${CMAKE_BINARY_DIR}/a64-work)
add_test(NAME guest-programs
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/run.sh $<TARGET_FILE:cocaine> ${CMAKE_BINARY_DIR}/test-work)
add_test(NAME guest-network
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/network.sh $<TARGET_FILE:cocaine>)
set_tests_properties(guest-network PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME guest-semaphore
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/semaphore.sh $<TARGET_FILE:cocaine>
    "${CMAKE_SOURCE_DIR}/sysroots/10.5")
set_tests_properties(guest-semaphore PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
add_test(NAME guest-pasteboard
  COMMAND sh ${CMAKE_SOURCE_DIR}/tests/pasteboard.sh $<TARGET_FILE:cocaine>)
set_tests_properties(guest-pasteboard PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
