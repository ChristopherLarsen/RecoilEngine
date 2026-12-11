# KT1 EFFECTS family (LUA-FREE H01): the shared effect drawing (D03 to D05 write the bodies). No system registers here.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/FxBeamRender.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxGroundRender.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxLog.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxLogEngine.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxParticleRender.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxParticles.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxRandom.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxRender.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxRoster.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxShapes.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxTime.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxView.cpp")
