# KT1 FRAME family (LUA-FREE D10): the sim half of the sound cues. The audio half is Audio/Cues/.
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../../Core/Cues/CueSave.cpp")
kt1_system(NAMES Cues FAMILY frame SOURCES KT1Cues.cpp CueSim.cpp CueApi.cpp CueBridge.cpp)
