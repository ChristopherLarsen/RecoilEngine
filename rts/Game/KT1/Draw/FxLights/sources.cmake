# KT1 EFFECTS family: the muzzle flash lights (LUA-FREE H01, D04). KT1FxLights.cpp registers the system.
kt1_system(NAMES FxLights FAMILY effects SOURCES KT1FxLights.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/LightList.cpp")
