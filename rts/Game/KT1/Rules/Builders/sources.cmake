# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES Builders SOURCES KT1Builders.cpp)
# the saved state, engine-free (LUA-FREE H06 part 2)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/Builders/BuildersState.cpp")
