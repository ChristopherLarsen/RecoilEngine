# KT1 ECON family (rts/Game/KT1/sources.cmake)
# >>> kt1_scaffold placement
kt1_system(NAMES Placement FAMILY econ SOURCES KT1Placement.cpp PlacementCheck.cpp)
# <<< kt1_scaffold placement
# the deposit geometry (header head)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Placement/DepositCells.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Placement/PlacementRules.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Placement/PlacementKinds.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Placement/PlacementSave.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/PlacementSteps.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/PlacementProps.cpp")
