# Classix host UI patch pipeline, in dependency order.
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPatch.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceHostCore.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceHostApplication.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceHostDelegate.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixInterfaceHostPanels.cmake")
