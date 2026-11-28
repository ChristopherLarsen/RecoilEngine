# KT1 ORDERS family (LUA-FREE H01): stubs behind the family's headers. No system registers yet.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/AMoveApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/AMoveBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMovePick.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveRoute.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveState.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/AMove/AMoveStep.cpp")
