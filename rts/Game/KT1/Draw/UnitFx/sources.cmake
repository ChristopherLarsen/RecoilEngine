# KT1 EFFECTS family (LUA-FREE H01): stubs behind the unit effect headers. No system registers yet.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/EmitterKey.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxAbility.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxBlast.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxBook.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxDamage.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxEmit.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxTimed.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxTrails.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxState.cpp")
