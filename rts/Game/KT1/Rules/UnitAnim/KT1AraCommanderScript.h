/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_ARA_COMMANDER_SCRIPT_H
#define KT1_ARA_COMMANDER_SCRIPT_H

#include <array>
#include <map>

#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Sim/Units/Scripts/NullUnitScript.h"

struct UnitDef;

class CKT1AraCommanderScript final : public CNullUnitScript {
	CR_DECLARE_DERIVED(CKT1AraCommanderScript)

	using Key = KT1::Core::UnitAnim::AraCommander::Key;
	using Gait = KT1::Core::UnitAnim::AraCommander::Gait;
	using Charge = KT1::Core::UnitAnim::AraCommander::Charge;
	using GunInput = KT1::Core::UnitAnim::AraCommander::GunInput;
	using ShotInput = KT1::Core::UnitAnim::AraCommander::ShotInput;

public:
	explicit CKT1AraCommanderScript(CUnit* unit);
	~CKT1AraCommanderScript() override;

	static bool Selected(const UnitDef& def);
	static bool Prepare(const UnitDef& def);
	static void ResetDefinitions();
	void Create() override;
	void NativeFrame(int frame) override;
	void StartMoving(bool) override { moving = true; }
	void StopMoving() override { moving = false; }
	void StartBuilding(float heading, float) override;
	void StopBuilding() override;
	int QueryNanoPiece() override;
	// the upgrades' beam and torpedoes leave from the chest: the front of the torso is the gun's muzzle piece on this model
	int QueryWeapon(int) override { return definition->muzzle; }
	int AimFromWeapon(int) override { return definition->turret; }
	bool HasBlockShot(int weapon) const override { return weapon == 0 || weapon == 1; }
	void AimWeapon(int weapon, float heading, float pitch) override;
	bool BlockShot(int weapon, const CUnit* target, bool) override;
	void FireWeapon(int weapon) override;
	void Killed() override;

	int NextGaitFrame() const { return poseFrame; }
	bool AimWaiting(int weapon) const { return aimWait[weapon] != 0; }
	int DeathFrame() const { return deathFrame; }
	float GunYawRate() const { return definition->cfg.yaw; }
	float ShotMinEnergy() const { return definition->cfg.minEnergy; }

private:
	struct Track {
		int piece;
		int axis;
		bool rotation;
		std::vector<Key> keys;
	};
	struct Clip {
		float seconds = 0.0f;
		float travel = 0.0f;
		std::vector<Track> tracks;
	};
	struct Config {
		float yaw = 0, gunPitch = 0, shotPitch = 0, rangeMin = 0;
		float minEnergy = 0, deathWait = 0, deathVariation = 0;
		int launchDelay = 0;
		std::array<float, 2> tolerance = {}; // radians
		int laser = -1; // the chest beam's weapon number; -1: the def has none
	};
	struct Definition {
		Config cfg;
		Clip walk, turn;
		float stride = 0;   // customParams kt1_walk_stride: the elmos one Walk cycle covers; 0: the clip's own travel
		int turret = -1, barrel = -1, muzzle = -1, flash = -1, nano = -1, nano2 = -1;
	};

	static std::map<int, Definition> definitions;
	static const Definition& DefinitionFor(const UnitDef& def);
	static Definition ReadDefinition(const UnitDef& def);

	void Bind();
	void RestoreModel();
	void Serialize(creg::ISerializer* s);
	void StepPose();
	void ApplyAim(int weapon, float heading, float pitch);
	bool AimReady(int weapon);
	void PollAims();
	void RestTorso(int frame);
	void AimUpgrade(int weapon, float heading, float pitch);
	void PollLaser();
	bool Param(const char* name) const;
	bool Submerged() const;
	GunInput ReadGun() const;
	ShotInput ReadShot() const;

	const Definition* definition = nullptr;
	Gait gait;
	Charge charge;
	std::array<uint8_t, 2> aimWait = {0, 0}; // asked to aim and not there yet
	std::array<float, 2> aimYaw = {0, 0}, aimPitch = {0, 0}; // the pieces' angles it was asked for
	KT1::Core::UnitAnim::AraCommander::Mount laser;
	float laserHeading = 0, laserPitch = 0; // the last aim asked for, from the hull
	bool laserAsked = false;
	bool moving = false;
	bool secondNano = false;
	int poseFrame = -1;
	int deathFrame = -1;
	int lastAim = -1000000000; // DESIGN: no aim yet, as CommanderScript.h
	std::vector<int> flashFrames;
};

#endif
