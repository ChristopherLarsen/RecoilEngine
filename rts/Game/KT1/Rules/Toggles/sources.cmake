# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES Toggles SOURCES KT1Toggles.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/Toggles/ToggleCaps.cpp")
