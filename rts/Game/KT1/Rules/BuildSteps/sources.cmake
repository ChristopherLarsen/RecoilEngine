# KT1 ECON family (rts/Game/KT1/sources.cmake)
# >>> kt1_scaffold buildsteps
kt1_system(NAMES BuildSteps FAMILY econ SOURCES KT1BuildSteps.cpp BuildStepsCheck.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Capture.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Rolloff.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Work.cpp")
# <<< kt1_scaffold buildsteps
