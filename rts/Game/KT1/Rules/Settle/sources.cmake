# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES Settle SOURCES KT1Settle.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/Settle/Settle.cpp")
