# KT1 system fragment (rts/Game/KT1/sources.cmake)
kt1_system(NAMES Intel IntelLos IntelFacts IntelMemory SOURCES KT1Intel.cpp KT1IntelFacts.cpp KT1IntelMemory.cpp
  ../../Core/Intel/IntelFactsCore.cpp ../../Core/Intel/IntelFactsState.cpp ../../Core/Intel/IntelMemoryCore.cpp
  ../../Core/Intel/IntelDetectState.cpp)
