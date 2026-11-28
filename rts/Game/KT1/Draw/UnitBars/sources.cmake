# KT1 UNITDRAW family, system UnitBars (LUA-FREE D11): the in-world status bars and marks (hud_bars.lua).
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/IconLexicon/BarState.cpp")
kt1_system(NAMES UnitBars FAMILY unitdraw SOURCES BarInstance.cpp)
