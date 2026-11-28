/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: the system (KT1GroundShade.cpp), as its Lua bridge calls it. Every call below works while the switch
// is on, also while the capture's A/B has the system off: the capture keeps both sides' textures in step with Paint.

#ifndef KT1_GROUND_SHADE_SYSTEM_H
#define KT1_GROUND_SHADE_SYSTEM_H

#include <vector>

#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Draw/GroundShade/ShadeLayers.h"
#include "Game/KT1/Draw/GroundShade/ShadeRenderer.h"
#include "Game/KT1/Draw/GroundShade/ShadeRules.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::GroundShade {

class System : public Rule, public DrawSystem {
public:
	System();

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;
	void ConfigReloaded() override;
	void Start() override;
	void PushLua(lua_State* L) override;

	// DrawSystem
	const char* Name() const override;
	unsigned Phases() const override;
	int Order() const override;
	bool Active() const override { return Enabled(); }
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	static System* Running();   // nullptr: the switch is not on

	// false: the death events or the def table of the fxevents system are missing, so the widget has to draw instead
	bool CanDraw() const;
	void SetLevel(int level);
	int Level();
	int Effective();
	void SetLimited(bool limited);
	void SetHosted(bool on) { hosted = on; }
	bool Hosted() const { return hosted; }
	int BlobCount();
	void Add(float x, float z, float radius, float strength);
	float DefaultStrength() const { return config.scorch_per_blob; }
	float CostMs() const;
	void ResetCost();

	struct FrameResult {
		bool drawn = false;     // the terrain was drawn (with show)
		bool painted = false;   // a texture was painted
	};
	// one drawn frame at the script clock `now` (seconds): set up, paint what is due, then draw when `show`
	FrameResult Frame(float now, bool show);

private:
	void Ensure();                       // once a game: the level asked for, the debug overlay, the map's biome
	void Setup();                        // after a change: the GL objects the level needs (in a draw call only)
	void Drain();                        // the deaths received, to scorch blobs
	bool Paint(float now);
	void CollectGlows();
	ShadeUniforms Uniforms(int level) const;

	ShadeConfig config;
	ShadeState state;
	Renderer renderer;
	std::vector<Core::Fx::Death> deaths;   // received, not yet judged
	const DrawView* view = nullptr;        // the host's, from the first phase call; it lives as long as the host
	BiomeShade biome;
	DebugMode debug;
	bool ensured = false;
	bool dirty = true;
	bool hosted = false;                   // a widget makes the draw call at its own layer
};

} // namespace KT1::GroundShade

#endif
