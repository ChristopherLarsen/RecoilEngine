# KT1 COMBAT family (LUA-FREE H01): stubs behind the timed rules headers. No system registers yet.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/TimedRulesApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/TimedRulesBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/TimedRulesLuaRef.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/TimedRules/TimedState.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/TimedRules/TimedSave.cpp")
# >>> kt1_scaffold timedrules
kt1_system(NAMES TimedRules FAMILY combat SOURCES KT1TimedRules.cpp TimedRulesCheck.cpp)
# <<< kt1_scaffold timedrules
