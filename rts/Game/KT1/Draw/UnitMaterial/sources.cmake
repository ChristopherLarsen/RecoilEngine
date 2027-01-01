# KT1 UNITDRAW family: system UnitMaterial (LUA-FREE D06, D06b); stubs behind the H01 values header
kt1_system(NAMES UnitMaterial FAMILY unitdraw SOURCES KT1UnitMaterial.cpp UnitArtShade.cpp UnitMaterialValues.cpp BlockMesh.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/UnitMaterial/ArtTable.cpp")
