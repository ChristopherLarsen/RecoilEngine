# KT1 EFFECTS family: the ground shading (LUA-FREE H01, D08). KT1GroundShade.cpp registers the system.
kt1_system(NAMES GroundShade FAMILY effects SOURCES KT1GroundShade.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/GroundShadeBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShadeLayers.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShadeRenderer.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShadeTrig.cpp")
