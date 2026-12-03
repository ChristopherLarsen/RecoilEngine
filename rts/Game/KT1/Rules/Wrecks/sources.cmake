# KT1 ECON family (rts/Game/KT1/sources.cmake)
# >>> kt1_scaffold wrecks
kt1_system(NAMES Wrecks FAMILY econ SOURCES KT1Wrecks.cpp WrecksCheck.cpp)
# <<< kt1_scaffold wrecks
# the adapter and its Core (S20)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/WrecksApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/WrecksBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/WrecksDefs.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/WrecksStep.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/WrecksSystem.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/WrecksWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Wrecks/Book.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Wrecks/BookStep.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/Wrecks/WrecksSave.cpp")
