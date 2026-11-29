# KT1 UNITDRAW family: system UnitMaterial (LUA-FREE D06); the stubs behind the H01 values header until D06b
kt1_system(NAMES UnitMaterial FAMILY unitdraw SOURCES KT1UnitMaterial.cpp UnitArtShade.cpp UnitMaterialValues.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/UnitMaterial/ArtTable.cpp")
