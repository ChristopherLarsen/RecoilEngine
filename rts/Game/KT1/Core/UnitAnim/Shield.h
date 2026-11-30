/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the shield look of scripts/pm/work.lua ShieldTick (ANM-004, ANM-004 v2 R5), stepped where the Lua's
// ShieldTick ran (LUA-FREE S36). No engine include.
//   shield.visible  the shield is up (rules param shield_up); the shield piece shows while up
//   shield.flash    hits so far (cmb_shields' log)
//   shield.opacity  up: LuaUI/fx/shield_fx.lua F.Opacity(health share, idle); down: 0 after a collapse, else fading from the
//                   opacity at the switch-off to 0 over powerDownLife seconds
//   shield.impact   the last hit: n, live (1 while age < impact life), age (seconds; -1 before any), x, y, z
// The shield state stays in the Lua gadget cmb_shields (GG.Shields): the script passes its new log events and the health share.
// The look rules come as data with AddShield (idle opacity, impact life, power-down life: shield_fx.lua CFG, cmb_values look,
// customParams), so this file holds no value of its own.

#ifndef KT1_CORE_UNITANIM_SHIELD_H
#define KT1_CORE_UNITANIM_SHIELD_H

#include <algorithm>
#include <cstdint>

namespace KT1::Core::UnitAnim {

struct ShieldLook {     // the rules, as data (AddShield's spec)
	float idle = 0;     // the dome's opacity at full health
	float life = 0;     // seconds an impact mark lasts
	float downLife = 0; // seconds of the fade after a switch-off or energy loss
};

struct ShieldTrack {
	bool visible = false;
	int32_t flash = 0;
	int32_t impN = 0;
	bool hasImp = false;
	float ix = 0, iy = 0, iz = 0;
	int32_t impFrame = 0;
	bool hasDown = false, downCollapsed = false;
	int32_t downFrame = 0;
	float downFrom = 0;
	float op = 0;
	float age = -1;
	bool live = false;
};

namespace Shield {
	// shield_fx.lua F.Opacity: idle + (1 - idle) * (1 - clamp(frac, 0, 1))
	inline float Opacity(float frac, float idle) {
		return idle + (1 - idle) * (1 - std::min(std::max(frac, 0.0f), 1.0f));
	}
	// a log "hit" for this unit: one more flash and a new impact mark
	inline void Hit(ShieldTrack& t, float x, float y, float z, int32_t frame) {
		t.flash += 1;
		t.impN += 1;
		t.hasImp = true; t.ix = x; t.iy = y; t.iz = z; t.impFrame = frame;
	}
	// a log "down": the fade starts from the opacity of the last tick
	inline void Down(ShieldTrack& t, bool collapsed, int32_t frame) {
		t.hasDown = true; t.downCollapsed = collapsed; t.downFrame = frame; t.downFrom = t.op;
	}
	// after the events: opacity and the impact mark at frame f (fps: the game speed)
	inline void Step(ShieldTrack& t, bool up, float frac, int32_t f, float fps, const ShieldLook& L) {
		t.visible = up;
		if (up) t.op = Opacity(frac, L.idle);
		else if (t.downCollapsed || !t.hasDown) t.op = 0;
		else t.op = t.downFrom * std::max(0.0f, 1 - float(f - t.downFrame) / fps / L.downLife);
		t.age = t.hasImp ? float(f - t.impFrame) / fps : -1.0f;
		t.live = t.hasImp && t.age < L.life;
	}
} // namespace Shield

} // namespace KT1::Core::UnitAnim

#endif
