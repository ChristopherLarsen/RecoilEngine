# KT1 system fragment (rts/Game/KT1/sources.cmake): system AMove (family ORDERS, LUA-FREE S03, S04). It is in no family
# switch until system Orders runs the unit turn natively (S12).
kt1_system(NAMES AMove SOURCES KT1AMove.cpp AMoveApi.cpp AMoveBridge.cpp AMoveWorld.cpp AMoveTraceFeed.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMovePick.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveRoute.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveSave.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveState.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveStep.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveTrace.cpp")
# >>> kt1_scaffold amove
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/AMoveCheck.cpp")
# <<< kt1_scaffold amove
