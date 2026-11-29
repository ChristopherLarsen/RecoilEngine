# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES Plants SOURCES KT1Plants.cpp)
# the saved state, engine-free (LUA-FREE H06 part 2)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/Plants/PlantsState.cpp")
