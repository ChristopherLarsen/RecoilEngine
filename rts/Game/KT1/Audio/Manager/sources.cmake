# KT1 U10 sound manager policies.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/SoundViewLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SoundClassificationLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SoundDeviceLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SoundMixLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/AlertQueueLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BuildLoopLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/PlaybackAdmission.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/PlaybackRatesLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/VoicePolicy.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/VoicePolicyLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/DefaultSoundCue.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/CueSelection.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/MappedCueCatalog.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/MappedCueLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/SoundManifest.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ZoomGate.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/ZoomGateEngine.cpp")
