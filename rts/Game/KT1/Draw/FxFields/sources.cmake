# KT1 EFFECTS family: the field effects. StrategicFx is registered; the others are stubs behind their headers.
kt1_system(NAMES StrategicFx FAMILY effects SOURCES KT1StrategicFx.cpp StrategicBlasts.cpp StrategicDraw.cpp StrategicLua.cpp StrategicShots.cpp FxPrim.cpp LargeLook.cpp NukeBlast.cpp Strategic.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/Blasts.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/Cloak.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/Depth.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxFieldsApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/Shields.cpp")
