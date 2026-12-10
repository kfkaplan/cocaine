# Classix dependency setup and PPC VM/PEF compatibility patches.
# Dependency fixes and generated Math/VM sources must precede target creation;
# later modules consume the exact compatibility sources established here.
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPatch.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPPCDependencies.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPPCMath.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPPCInterpreter.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/ClassixPPCTargets.cmake")
