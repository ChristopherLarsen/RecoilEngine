# KT1 ECON family (rts/Game/KT1/sources.cmake)
# >>> kt1_scaffold economyrules
kt1_system(NAMES EconomyRules FAMILY econ SOURCES KT1EconomyRules.cpp EconomyRulesCheck.cpp)
# <<< kt1_scaffold economyrules
# the adapter and its Core (S20)
list(APPEND KT1_SOURCES
	"${CMAKE_CURRENT_LIST_DIR}/BridgeBuildings.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BridgeCancel.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/BridgeUpgrade.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyRulesBridge.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyRulesCancelWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyRulesDefs.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyRulesSystem.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyRulesUpgradeWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/EconomyRulesWorld.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/Adjacency.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/Cancel.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/EconomyRulesSave.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/Reasons.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/T36.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/Tech.cpp"
	"${CMAKE_CURRENT_LIST_DIR}/../../Core/EconomyRules/Upgrade.cpp")
