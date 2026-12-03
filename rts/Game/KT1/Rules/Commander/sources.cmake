# KT1 system fragment (rts/Game/KT1/sources.cmake): the rule Commander (unit_cmd_core, unit_cmd_shot, unit_cmd_move, unit_cmd_death)
kt1_system(NAMES Commander SOURCES KT1Commander.cpp CommanderShot.cpp CommanderLua.cpp ../../Core/Commander/CommanderState.cpp)
