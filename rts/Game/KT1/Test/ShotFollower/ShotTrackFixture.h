/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_TEST_SHOT_TRACK_FIXTURE_H
#define KT1_TEST_SHOT_TRACK_FIXTURE_H

#include <cmath>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrack.h"

namespace KT1::Test::ShotTrackFixture {

using namespace KT1::ShotFollower;
using Core::Rate;
using Core::Fx::ShotEnd;
using Core::Fx::ShotSample;
using Core::Fx::WeaponFx;

inline bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

inline float Flat(void*, float, float) { return 0.0f; }
inline bool Never(void*, int32_t) { return false; }
inline bool OwnerThere(void*, int32_t, const Vec3&, float) { return true; }
inline bool UnitThere(void* ctx, const Vec3&, float) { return *static_cast<bool*>(ctx); }

inline PoolLayer Layer(const char* code, int count) {
	PoolLayer l;
	l.code = code;
	l.births = {{0.0f, count}};
	l.life[0] = l.life[1] = 1.0f;
	l.size0[0] = l.size0[1] = 2.0f;
	return l;
}

// recipe 0: a missile with a ribbon, puffs and a capsule; 1: a pooled look; 2: an energy shot with a hit and a stain
inline FollowerConfig Config() {
	FollowerConfig c;
	ShotRecipe missile;
	missile.name = "missile";
	missile.priority = 1;
	missile.missile = true;
	missile.ribbon.on = true;
	missile.ribbon.look = "smoke";
	missile.ribbon.w0 = 1.0f;
	missile.ribbon.w1 = 3.0f;
	missile.ribbon.life = 0.4f;
	missile.puffs.pool = "smoke";
	missile.puffs.every_s = 0.2f;
	missile.puffs.life = 0.6f;
	missile.body.on = true;
	missile.body.look = "capsule";
	missile.body.length = 10.0f;
	missile.glow_radius = 20.0f;
	missile.glow_amount = 0.5f;
	ShotRecipe bolt;
	bolt.name = "bolt";
	bolt.muzzle = {Layer("flash", 3)};
	bolt.land = {Layer("dirt", 5)};
	bolt.unit_hit = {Layer("hit", 2)};
	bolt.fragments = {Layer("frag", 4)};
	ShotRecipe energy;
	energy.name = "energy";
	energy.family = true;
	energy.impact.on = true;
	energy.impact.implode = true;
	energy.impact.implosion.count = 6;
	energy.impact.implosion.radius = 10.0f;
	energy.impact.implosion.life = 0.3f;
	energy.impact.release.count = 4;
	energy.impact.release.life = 0.5f;
	energy.impact.release.speed = 20.0f;
	energy.impact.waves.count = 2;
	energy.impact.waves.life = 0.5f;
	energy.impact.stain_size = 12.0f;
	energy.impact.stain_life = 5.0f;
	c.recipes = {missile, bolt, energy};
	c.track.scan_max = 512;
	c.track.stains_max = 2;
	return c;
}

struct Rig {
	FollowerConfig config = Config();
	KT1::FxDraw::RosterConfig roster;
	FollowerState state;
	std::vector<WeaponFx> weapons = std::vector<WeaponFx>(3);
	std::vector<const WeaponFx*> weaponPointers;
	std::vector<ShotSample> samples;
	std::vector<ShotIn> shots;
	bool unit = false;
	bool drawn = true;   // the shots are in the camera's view and the viewer's sight
	FollowWorld world;
	int step = 0;
	Plan::Setting setting = Plan::Setting::Full;
	bool limiting = false;   // the frame rate guard limits
	bool far = false;        // the far view: shots are signs
	float scale = 1.0f;
	Vec3 camera{0.0f, 500.0f, 0.0f};
	float refPixel = 0.0f;

	explicit Rig(int sps) {
		Rate::SetStepsPerSecond(sps);
		for (size_t i = 0; i < weapons.size(); ++i) {
			weapons[i].look = static_cast<KT1::Core::Fx::RosterKey>(i);
			weaponPointers.push_back(&weapons[i]);
		}
		world = {&unit, &Flat, &Never, &OwnerThere, &UnitThere};
		samples.reserve(512);
		shots.reserve(512);
		InitFollower(state, config, 1024);
	}
	FollowIn In() {
		FollowIn in{config, roster};
		in.step = step;
		in.simNow = static_cast<float>(step) * Rate::StepSeconds();
		in.scale = scale;
		in.setting = setting;
		in.limiting = limiting;
		in.far = far;
		in.camPos = camera;
		in.refPixel = refPixel;
		in.forward = {0.0f, -1.0f, 0.0f};
		return in;
	}
	// a level shot of weapon `def` flying along x at 300 elmos per second, 100 up
	ShotSample& Shot(int32_t def) {
		ShotSample m;
		m.weaponDef = def;
		m.owner = 7;
		m.ownerAllyTeam = 0;
		m.pos = {0.0f, 100.0f, 0.0f};
		m.vel = m.preFrameVelocity = {300.0f * Rate::StepSeconds(), 0.0f, 0.0f};
		samples.push_back(m);
		return samples.back();
	}
	// one step with the first `n` samples (ids 1..n), which then move on
	void Step(int n = -1, bool keepPreFramePos = false) {
		if (n < 0) n = static_cast<int>(samples.size());
		shots.clear();
		for (int i = 0; i < n; ++i) {
			ShotSample& shot = samples[i];
			if (!keepPreFramePos) {
				shot.preFramePos = {shot.pos.x - shot.vel.x, shot.pos.y - shot.vel.y, shot.pos.z - shot.vel.z};
				shot.preFrameVelocity = shot.vel;
			}
			shots.push_back({i + 1, &shot});
			shots.back().drawn = drawn;
		}
		FollowStep(state, In(), shots, weaponPointers, world);
		for (int i = 0; i < n; ++i) samples[i].pos.x += samples[i].vel.x;
		++step;
	}
	float HeadTime(float offset) const {
		return (static_cast<float>(step - 1) + offset) * Rate::StepSeconds();
	}
	void Heads(float offset = 0.0f) { RebuildRibbonHeads(state, config, offset, HeadTime(offset)); }
	// the end event carries the place the shot ended: one step on from the last sample
	void End(int32_t projectile, bool quiet = false, Core::Projectiles::EndCause cause = Core::Projectiles::EndCause::Unknown) {
		ShotEnd end;
		end.cause = cause;
		end.quiet = quiet;
		end.projectile = projectile;
		end.owner = 7;
		end.vel = samples[projectile - 1].vel;
		end.pos = samples[projectile - 1].pos;
		EndShot(state, In(), end, world);
	}
	NamedRibbons* Ribbons(const char* look) {
		for (NamedRibbons& n : state.ribbons)
			if (n.look == look) return &n;
		return nullptr;
	}
	KT1::FxDraw::ParticlePool* Layers(const char* code) {
		for (LayerPool& p : state.layers)
			if (p.code == code) return &p.pool;
		return nullptr;
	}
};
} // namespace KT1::Test::ShotTrackFixture

#endif
