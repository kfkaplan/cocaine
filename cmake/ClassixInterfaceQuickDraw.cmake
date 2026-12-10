# Classix QuickDraw patch pipeline, in dependency order.
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPatch.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceQDCore.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceQDOffscreen.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceQDControls.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceQDText.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceQDFonts.cmake")
