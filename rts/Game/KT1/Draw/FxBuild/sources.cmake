# KT1 EFFECTS family: the build and criteria effects (LUA-FREE H01, D15). KT1FxBuild.cpp registers the system.
kt1_system(NAMES FxBuild FAMILY effects SOURCES KT1FxBuild.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/BuildBeams.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ChunkDraw.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/Chunks.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/CriteriaFx.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/CriteriaTimed.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FogPuff.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxBuildApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxBuildBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxBuildDraw.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxBuildFrame.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/RaceWork.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ReclaimStream.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SiteFloor.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SiteGhost.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SiteGhostDraw.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SiteSkin.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SkinLoad.cpp")
