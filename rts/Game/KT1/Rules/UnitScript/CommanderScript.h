/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the Human and the Grey command units (scripts/hum_cmd_01.lua, cantor_cmd_y.lua). The gun lockouts, the
// special shot and the death are the Arachnid commander's (Core/UnitAnim/AraCommander.h); the pieces, the walk and the
// Grey unit's panels differ.

#ifndef KT1_COMMANDER_SCRIPT_H
#define KT1_COMMANDER_SCRIPT_H

#include <array>
#include <map>
#include <vector>

#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Rules/UnitScript/ClipWalk.h"
#include "Sim/Units/Scripts/NullUnitScript.h"

struct UnitDef;

class CKT1CommanderScript final : public CNullUnitScript {
	CR_DECLARE_DERIVED(CKT1CommanderScript)

	using Charge = KT1::Core::UnitAnim::AraCommander::Charge;
	using ShotInput = KT1::Core::UnitAnim::AraCommander::ShotInput;

public:
	explicit CKT1CommanderScript(CUnit* unit);
	~CKT1CommanderScript() override;

	static bool Selected(const UnitDef& def);
	static bool Prepare(const UnitDef& def);
	static void ResetDefinitions();

	void Create() override;
	void NativeFrame(int frame) override;
	void StartMoving(bool) override { moving = true; }
	void StopMoving() override { moving = false; }
	void StartBuilding(float heading, float pitch) override;
	void StopBuilding() override;
	int QueryNanoPiece() override { return definition->nano; }
	int QueryWeapon(int weapon) override;
	int AimFromWeapon(int weapon) override { return HasBlockShot(weapon) ? definition->yaw : -1; }
	bool HasBlockShot(int weapon) const override { return weapon == 0 || weapon == 1; }
	void AimWeapon(int weapon, float heading, float pitch) override;
	bool BlockShot(int weapon, const CUnit* target, bool) override;
	void FireWeapon(int weapon) override;
	void EndBurst(int weapon) override;
	void Killed() override;

private:
	bool PooledFlash(int weapon) const;
	void Recoil(int weapon);
	struct Track { int piece, axis; bool rotation; std::vector<float> values; };
	struct Gun { int piece = -1, muzzle = -1; };   // the piece that recoils
	struct Config {
		float yaw = 0, gunPitch = 0, shotPitch = 0, rangeMin = 0, yawLimit = 0, pitchLimit = 0, shotPitchLimit = 0;
		float minEnergy = 0, deathWait = 0, deathVariation = 0;
		int launchDelay = 0;
		std::array<float, 2> tolerance = {};   // radians
	};
	struct Definition {
		Config cfg;
		bool panels = false;                   // the Grey unit
		float pitchMax = 0;
		int yaw = -1, nano = -1;
		std::array<int, 2> pitch = {-1, -1};   // the pieces that pitch; the aim waits for the first
		std::vector<Gun> guns;                 // in the order they fire; the special shot leaves the first
		std::array<int, 6> slides = {-1, -1, -1, -1, -1, -1};   // panel l, r, rail l1, r1, l2, r2
		std::vector<Track> walk;
		int walkFrames = 0;
		KT1::UnitScripts::ClipWalk clips;      // the unit's own walk clips; then walk is empty
	};
	enum OpenState : uint8_t { Closed, RunsOpen, Open, RunsClosed };

	static std::map<int, Definition>& Definitions();
	static const Definition& DefinitionFor(const UnitDef& def);
	static Definition ReadDefinition(const UnitDef& def);

	void Bind();
	void RestoreModel();
	void Serialize(creg::ISerializer* s);
	void Walk();
	void Panels(int frame);
	void PanelPose(float panel, float gun);
	void PanelStep();
	void PanelRun(bool open, int frame);
	bool AimReady(int weapon);
	void PollAims();
	void TurnGuns(float pitch, float rate);
	bool Param(const char* name) const;
	bool Submerged() const;
	bool Working() const;
	bool Locked() const;                     // under water, the special shot ordered, arriving
	ShotInput ReadShot() const;

	const Definition* definition = nullptr;
	Charge charge;
	std::array<uint8_t, 2> aimWait = {0, 0};             // the weapon was asked to aim and is not there yet
	std::array<float, 2> aimYaw = {0, 0}, aimPitch = {0, 0};   // the pieces' angles it was asked for
	bool moving = false, building = false, started = false;
	uint8_t openState = Closed;
	int gun = 0;
	KT1::Core::UnitAnim::AraCommander::Gait clipGait;
	float phase = 0, weight = 0, open = 0;
	int poseFrame = -1, deathFrame = -1, lastAim = -1000000000, stepFrame = -1, closeFrame = -1;   // DESIGN: no aim yet, the Lua's -1e9
};

#endif
