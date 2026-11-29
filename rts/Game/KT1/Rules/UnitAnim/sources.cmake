# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES UnitAnim SOURCES KT1UnitAnim.cpp)
# its Core: the saved game's part (LUA-FREE H06 part 2)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/UnitAnim/UnitAnimSave.cpp")
