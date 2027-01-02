# KT1 EFFECTS family: the unit effects (LUA-FREE H01, D03). KT1UnitFx.cpp registers the system.
kt1_system(NAMES UnitFx FAMILY effects SOURCES KT1UnitFx.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/EmitterKey.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/PadFx.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/PadFxRender.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxAbility.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxBlast.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxBook.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxCarrier.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxDamage.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxEmit.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxFrame.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxMove.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxTimed.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxTrails.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxState.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/UnitFxWorld.cpp")
