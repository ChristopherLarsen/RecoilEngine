# KT1 system fragment (rts/Game/KT1/sources.cmake): the AI family rule (LUA-FREE family AI)
kt1_system(NAMES AI SOURCES KT1AI.cpp AiWorld.cpp AiConfig.cpp
  ../../Core/AI/AiTypes.cpp ../../Core/AI/AiPicks.cpp ../../Core/AI/AiSave.cpp ../../Core/AI/AiBase.cpp ../../Core/AI/AiBuild.cpp
  ../../Core/AI/AiProduce.cpp ../../Core/AI/AiArmy.cpp ../../Core/AI/AiCarry.cpp ../../Core/AI/AiMain.cpp
  ../../Core/AI/AiCommander.cpp ../../Core/AI/AiUnitFields.cpp ../../Core/AI/AiPersonality.cpp ../../Core/AI/AiRoles.cpp ../../Core/AI/AiTech.cpp)
