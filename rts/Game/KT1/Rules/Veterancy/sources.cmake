# KT1 COMBAT family (LUA-FREE H01): stubs behind the veterancy headers. No system registers yet.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/VetApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/VetBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/VetLuaRef.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Veterancy/VetState.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Veterancy/VetSave.cpp")
# >>> kt1_scaffold veterancy
kt1_system(NAMES Veterancy FAMILY combat SOURCES KT1Veterancy.cpp VeterancyCheck.cpp)
# <<< kt1_scaffold veterancy
