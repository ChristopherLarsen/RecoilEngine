# KT1 EFFECTS family (LUA-FREE H01): stubs behind the synced effect system's headers. No system registers yet.
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/FxDefsBuild.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxDefsNames.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxDefsUnits.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxDefsWeapons.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsApi.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxBudget.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxBuildWork.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxCriteria.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxDeath.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxLogic.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxLogicUnits.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxStrategic.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxWreck.cpp")
# the rule (LUA-FREE S30): registration, engine adapter, Spring.KT1.Fx and check mode
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsCheckLua.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsNames.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsPublish.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsPublishLate.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsPublishWork.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxSampleDefs.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxSampleStep.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsSilo.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/FxEventsWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxRuleAdapter.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxRuleCheck.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/FxEvents/FxSave.cpp")
kt1_system(NAMES FxEvents FAMILY effects SOURCES FxEventsRule.cpp)
