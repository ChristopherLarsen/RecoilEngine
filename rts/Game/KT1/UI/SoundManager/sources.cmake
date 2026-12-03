kt1_system(NAMES SoundManager StrategicBridge FAMILY hud SOURCES KT1SoundManager.cpp KT1StrategicBridge.cpp SoundPlayer.cpp)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/../../Audio/Sounds/Classify.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Audio/Sounds/SoundData.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Host/SoundReads.cpp")
