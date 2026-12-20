# KT1 EFFECTS family: the shot follower (LUA-FREE H01, D05) and its engine-free decisions (Core/ShotFollower).
# KT1ShotFollower.cpp registers the system.
kt1_system(NAMES ShotFollower FAMILY effects SOURCES KT1ShotFollower.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/PrjDot.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotMesh.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotFollowerApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotFollowerDraw.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotPrimDraw.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotTrack.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotTrackConfig.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotTrackEmit.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ShotTrackEnd.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/ShotFollower/ShotFollowerCore.cpp")
