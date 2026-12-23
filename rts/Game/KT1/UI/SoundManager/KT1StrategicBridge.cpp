/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The strategic effects' warnings to the HUD's alerts and pings, their blast sounds to the sound manager
// (code/LuaUI/Widgets/kt1_strategic_bridge.lua). Nothing is drawn here.

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Orders/OrderEvents.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Sounds.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

constexpr float TACTICAL_FAR = 0.3f, STRATEGIC_FAR = 0.45f;   // PLACEHOLDER off-screen levels

FxFields::StrategicRule* Effects() {
	auto* rule = static_cast<FxFields::StrategicRule*>(Registry::Get().Find("StrategicFx"));
	return rule != nullptr && rule->Enabled() && rule->SwitchMode() == Rule::Mode::On ? rule : nullptr;
}

class StrategicBridge final: public HudKit::Panel {
public:
	StrategicBridge(): Panel(PanelInfo("StrategicBridge", "LuaUI/Widgets/kt1_strategic_bridge.lua")) {}

	void Start() override {
		DisplaySink::Listen<Core::Orders::OrderAck>([this](const Core::Orders::OrderAck& m) {
			if (Effects() != nullptr) acks.push_back(m);
		});
	}

protected:
	bool Ready() const override { return Effects() != nullptr; }
	HudKit::Entry Doors() const override { return {-19, {{"lua", "strategic", ""}, {"step", "", ""}}}; }   // DESIGN: the widget's layer
	void Update(float) override {
		for (const auto& m: acks) {       // an order carried out at once: the mark of the issuing player's team
			if (m.team != gu->myTeam) continue;
			Call("WG.hudOrderLines.Order", {static_cast<float>(m.unit), static_cast<float>(m.command), m.x, m.y, m.z, static_cast<float>(m.team)});
		}
		acks.clear();
		auto* fx = Effects();
		fx->reduceMotion = ProfileIs("reducemotion", true);
		for (const auto& a: fx->announcements) Warn(a);
		fx->announcements.clear();
		for (const auto& s: fx->sounds) Sound(s);
		fx->sounds.clear();
	}

private:
	std::vector<Core::Orders::OrderAck> acks;

	void Warn(const FxFields::Announcement& a) {
		for (int i = 0; i < a.pingCount; ++i) {
			const auto& p = a.pings[i];
			Call("WG.hudOverlays.AddPing", {p.x, HudUnits::Height(p.x, p.z), p.z, a.warning.text});
		}
		if (a.pingCount > 0) {
			const auto& p = a.pings[0];
			Call("WG.hudAlerts.Raise", {a.kind, std::string("strategic"), a.warning.text, std::string("critical"), p.x, HudUnits::Height(p.x, p.z), p.z});
		} else Call("WG.hudAlerts.Raise", {a.kind, std::string("strategic"), a.warning.text, std::string("critical")});
		if (!a.warning.sound.empty() && Sounds::Current() != nullptr) Sounds::Current()->Warn(a.warning.sound);
	}
	void Sound(const FxFields::BlastSound& s) {
		if (Sounds::Current() == nullptr) return;
		const bool tactical = s.variant == "tactical";
		const Sounds::At at{s.at.x, s.at.y, s.at.z};
		Sounds::Subject who;
		Sounds::Options o;
		o.volume = s.onScreen ? 1.0f : tactical ? TACTICAL_FAR : STRATEGIC_FAR;
		o.seen = true;
		o.flat = !s.onScreen;
		const bool commander = s.variant == "commander" && s.defId >= 0;
		if (commander) who = {-1, s.defId, s.team, at};
		else {
			who.team = s.team;
			o.at = at;
			o.variant = tactical ? "big" : "structure";
		}
		// minor-sounds: the death moments replace the single cue. A strategic blast has its own sound
		// (NukeExplosion: lua/sim/projectiles/NukeProjectile.lua:114-115), not a dying building's
		Sounds::Current()->Play(commander || tactical ? "death_explosion" : "nuke_blast", who, o);
	}
};

} // namespace

bool Sounds::RemovedWithoutBlast(int unit) {
	const auto* fx = Effects();
	return fx != nullptr && fx->NoBlast(unit);
}

KT1_REGISTER_SYSTEM(StrategicBridge, 8095, StrategicBridge)

} // namespace KT1
