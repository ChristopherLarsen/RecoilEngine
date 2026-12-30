# KT1 EFFECTS family: the frame rate guard of the effects and the step-down at match start (FxGuard).
kt1_system(NAMES FxGuard FAMILY effects SOURCES KT1FxGuard.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/FxGuard/Guard.cpp")
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/AutoCut/AutoCut.cpp")
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/AutoCut/GroundEase.cpp")
