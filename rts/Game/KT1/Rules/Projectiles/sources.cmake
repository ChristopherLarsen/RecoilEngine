# KT1 system fragment (rts/Game/KT1/sources.cmake): the COMBAT family Projectiles rule (LUA-FREE S22)
kt1_system(NAMES Projectiles FAMILY combat SOURCES KT1Projectiles.cpp ProjectilesWorld.cpp HitLand.cpp
	../../Core/Projectiles/ProjectileMath.cpp ../../Core/Projectiles/ProjectileState.cpp ../../Core/Projectiles/ProjectileSave.cpp)
