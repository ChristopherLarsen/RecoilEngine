/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: the system's class, shared by KT1FxFields.cpp and FxFieldsApi.cpp.

#ifndef KT1_FX_FIELDS_SYSTEM_H
#define KT1_FX_FIELDS_SYSTEM_H

#include <variant>
#include <vector>

#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Draw/FxFields/FieldRender.h"
#include "Game/KT1/Draw/FxFields/FxFieldsConfig.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::FxFields {

class System final: public Rule, public DrawSystem {
public:
	System();

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;
	void Start() override;
	void ConfigReloaded() override;
	void PushLua(lua_State* L) override;

	// DrawSystem
	const char* Name() const override;
	unsigned Phases() const override;
	int Order() const override;
	bool Active() const override;
	void Resumed() override;
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	static System* Running();

	ShieldState shields;
	CloakState cloaks;
	BlastState blasts;
	DepthState depth;

private:
	using Event = std::variant<Core::Fx::Blast, Core::Fx::TeleportPad, Core::Fx::DepthHit, Core::Fx::DepthIntercept, Core::Fx::DepthLaunch,
		Core::Fx::ShieldState, Core::Fx::ShieldHit>;
	template<class T> void Hear();
	bool Prepare(const DrawView& view);
	void ReadShieldLooks(const DrawView& view);
	void Genesis(const DrawContext& ctx);
	void On(const Core::Fx::Blast& m, const DrawContext& ctx);
	void On(const Core::Fx::DepthHit& m, const DrawContext& ctx);
	void On(const Core::Fx::DepthIntercept& m, const DrawContext& ctx);
	void On(const Core::Fx::DepthLaunch& m, const DrawContext& ctx);
	void On(const Core::Fx::ShieldState& m, const DrawContext& ctx);
	void On(const Core::Fx::ShieldHit& m, const DrawContext& ctx);
	void PlayBlast(const Core::Fx::Blast& m, const DrawContext& ctx);
	bool DepthAllowed(const Core::Fx::Vec3& at, bool seen) const;
	void FollowCharges(const DrawContext& ctx);
	void ScanCloaks(const DrawContext& ctx);
	void GatherShields(const DrawContext& ctx);
	bool GatherCloaks(const DrawContext& ctx);      // true: a haze is drawn
	void World(const DrawContext& ctx);
	struct Shock { float x, y, z, radius, born, life; bool bubble = false; float colour[3] = {1.0f, 0.85f, 0.65f}; };   // bubble: of a teleport pad
	void AddShock(const Core::Fx::Blast& m);
	void On(const Core::Fx::TeleportPad& m, const DrawContext& ctx);   // the bubbles of the POP, one at each end
	bool GatherShocks();                            // true: one is drawn
	struct Ping { float x, y, z, born; int unit, observer; bool fullView; };
	void ScanPings(const DrawContext& ctx);         // 12-053: a ring for each working sonar whose pulse is due this step
	bool GatherPings(const DrawContext& ctx);       // true: one is drawn

	FxFieldsConfig config;
	KT1::FxDraw::RosterConfig roster;
	KT1::FxDraw::FxTime clock;
	KT1::FxDraw::EffectView viewer;
	std::vector<Event> events;
	std::vector<Shock> shocks;
	static constexpr size_t MAX_SHOCKS = 24;        // DESIGN: live at once
	static constexpr float SHOCK_MODE = 4.0f;       // DESIGN: the cloak shader's mode
	static constexpr float BUBBLE_MODE = 6.0f;      // DESIGN: the cloak shader's mode
	std::vector<Ping> pings;
	static constexpr size_t MAX_PINGS = 48;         // DESIGN: live at once
	static constexpr float PING_MODE = 5.0f;        // DESIGN: the cloak shader's ping ring mode
	static constexpr float PING_RADIUS = 260.0f;    // PLACEHOLDER: elmos, the ring's largest radius until the sonar's range is read
	std::vector<uint8_t> mayCloak;                  // by unit def id
	static constexpr int BLAST_POOLS = 4;           // DESIGN: smoke, fire, bubble, spark
	KT1::FxDraw::ParticleRenderer blastRenderers[BLAST_POOLS], depthRenderers[static_cast<int>(DepthPool::Count)];
	ShieldRenderer shieldRenderer;
	CloakRenderer cloakRenderer;
	int32_t lastStep = -1;
	bool prepared = false, failed = false, blastsOn = false, depthOn = false, shieldsOn = false, cloaksOn = false;
};

} // namespace KT1::FxFields

#endif
