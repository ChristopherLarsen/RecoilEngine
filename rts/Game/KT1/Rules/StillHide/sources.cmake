# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES StillHide SOURCES KT1StillHide.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/StillHide/StillHide.cpp")
