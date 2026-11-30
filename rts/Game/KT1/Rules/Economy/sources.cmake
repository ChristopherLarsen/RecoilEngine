# KT1 ECON family (rts/Game/KT1/sources.cmake)
# >>> kt1_scaffold economy
kt1_system(NAMES Economy FAMILY econ SOURCES KT1Economy.cpp EconomyCheck.cpp)
# <<< kt1_scaffold economy
# the adapter and its Core (S17)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/EconomyApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyReport.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomySystem.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Economy/EconomySave.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Economy/EconomyStep.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Economy/EconomyTrace.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Economy/Ledger.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Economy/Settlement.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Economy/Upkeep.cpp")
