# KT1 EFFECTS family: the decals (LUA-FREE H01, D16). KT1FxDecals.cpp registers the system.
kt1_system(NAMES FxDecals FAMILY effects SOURCES KT1FxDecals.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/DecalEngine.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/DecalTracksFeed.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/DecalRequest.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/DecalsApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/Dressing.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/TarmacResolve.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/TrackMarks.cpp")
