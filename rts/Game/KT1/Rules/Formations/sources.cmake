# KT1 system fragment (rts/Game/KT1/sources.cmake): LUA-FREE S15, family GLUE; the Core it checks against
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Formations/FormationHold.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Formations/FormationLayout.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Formations/GuardRings.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Rally/FactoryGuard.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Rally/RallyCore.cpp")
kt1_system(NAMES Formations FAMILY glue SOURCES KT1Formations.cpp)
