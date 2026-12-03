# KT1 ECON family (rts/Game/KT1/sources.cmake)
# >>> kt1_scaffold buildsteps
kt1_system(NAMES BuildSteps FAMILY econ SOURCES KT1BuildSteps.cpp BuildStepsCheck.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Capture.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Rolloff.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Work.cpp")
# <<< kt1_scaffold buildsteps
# the adapter and the walk (S18)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsDefs.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsSystem.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsValues.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildStepsWrites.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/BuildStepsSave.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Replay.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Replayer.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/Walk.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/WalkBuild.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/WalkCapture.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/BuildSteps/WalkReclaim.cpp")
