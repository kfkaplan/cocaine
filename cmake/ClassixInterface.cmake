# Classix InterfaceLib build, compatibility patches, and host UI integration.
# Module order is behavior:
#   Bootstrap copies dependency sources; base/graphics/resource/text/runtime
#   patches then refine those copies; menu/file/window modules consume earlier
#   layouts; target wiring precedes host UI and bundle finalization. Do not
#   reorder modules merely for alphabetical grouping.
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPatch.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceBootstrap.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceGraphicsBase.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceQuickDraw.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceResources.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceTextEvents.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceRuntime.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceMenusFiles.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceFilesWindows.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceTargets.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceHostUI.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceBundle.cmake")
