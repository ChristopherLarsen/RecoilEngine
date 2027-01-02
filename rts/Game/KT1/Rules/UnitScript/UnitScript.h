/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the unit script of a roster unit (scripts/pm_unit.lua with pm/*, m3_unit.lua, m2_builder.lua, m2_factory.lua,
// m1_static.lua). One object per unit, in the unit's script buffer; its state is saved with the unit.

#ifndef KT1_UNIT_SCRIPT_H
#define KT1_UNIT_SCRIPT_H

#include <array>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxTypes.h"
#include "Game/KT1/Core/SubDive/SubDiveHeight.h"
#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"
#include "Game/KT1/Core/UnitAnim/DeathClip.h"
#include "Game/KT1/Core/UnitAnim/FoldArm.h"
#include "Game/KT1/Core/UnitAnim/RaisedArm.h"
#include "Game/KT1/Core/UnitAnim/Function.h"
#include "Game/KT1/Core/UnitAnim/Hatches.h"
#include "Game/KT1/Core/UnitAnim/LayerClips.h"
#include "Game/KT1/Core/UnitAnim/Link.h"
#include "Game/KT1/Core/UnitAnim/FactoryArm.h"
#include "Game/KT1/Core/UnitAnim/Misc.h"
#include "Game/KT1/Core/UnitAnim/Radar.h"
#include "Game/KT1/Core/UnitAnim/Ram.h"
#include "Game/KT1/Core/UnitAnim/Shield.h"
#include "Game/KT1/Core/UnitAnim/Stage.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"
#include "Game/KT1/Core/UnitAnim/Work.h"
#include "Game/KT1/Core/UnitScript/Burster.h"
#include "Game/KT1/Core/UnitScript/CraneBattery.h"
#include "Game/KT1/Core/UnitScript/Crawler.h"
#include "Game/KT1/Core/UnitScript/Desc.h"
#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Core/UnitScript/RocketVtol.h"
#include "Game/KT1/Core/UnitScript/Scroller.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Core/UnitScript/WalkClips.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Core/Wrecks/DeathVariants.h"
#include "Game/KT1/Rules/UnitScript/ClipWalk.h"
#include "Sim/Units/Scripts/NullUnitScript.h"

struct UnitDef;
struct lua_State;

class CKT1UnitScript final : public CNullUnitScript {
	CR_DECLARE_DERIVED(CKT1UnitScript)

public:
	explicit CKT1UnitScript(CUnit* unit);
	~CKT1UnitScript() override;

	static bool Selected(const UnitDef& def);   // the def names one of the scripts this class is
	static bool Prepare(const UnitDef& def);    // reads its definition before the first unit; false: it cannot be made
	static int ShieldPiece(const UnitDef& def);   // the light a shield shows while it is up, by the model's order; -1: none
	static void ResetDefinitions();

	// call-ins
	void Create() override {}
	void Created() override;   // the Lua scripts started in the UnitCreated call-in, after the engine's own random draws for the unit
	void NativeFrame(int frame) override;
	void StartMoving(bool) override { Wake(); }
	void StartBuilding(float heading, float) override { BuildStarted(); TorsoToWork(heading); }
	void StartBuilding() override { BuildStarted(); }
	void StopBuilding() override;
	void Activate() override;
	void Deactivate() override;
	int QueryNanoPiece() override;
	int QueryBuildInfo() override;
	bool KT1BuildsLow() const override { return definition->padPiece >= 0; }
	int QueryWeapon(int weapon) override;
	int TubePiece(int weapon, int k) const;     // the same, but -1 for a weapon without a muzzle of its own
	int MuzzlePiece(int weapon, int k) const;   // the k-th muzzle of a firing, for a rule that launches its own shots
	// the muzzle effect of the k-th shot of a missile or torpedo defence, which the Defence rule fires; `at`: it points there. The muzzle's place
	float3 DefenceFlash(int weapon, int k, const float3* at);
	int AimFromWeapon(int weapon) override;
	bool HasBlockShot(int weapon) const override;
	void AimWeapon(int weapon, float heading, float pitch) override;
	bool BlockShot(int weapon, const CUnit* target, bool) override;
	void FireWeapon(int weapon) override;   // once a salvo
	void Shot(int weapon) override;         // each of its shots, before the projectile's QueryWeapon
	void PitchUpdated(int piece, float angle) override;
	void AnimFinished(AnimType type, int piece, int axis) override;
	void Killed() override;
	int QueryTransport(const CUnit* unit) override;   // a free attach point of the rider's size class; 0 without points
	std::vector<float3> AttachPlaces(std::span<const int> sizes);   // UnitScriptApi.h
	int AttachPoints() const { return static_cast<int>(definition->attachPoints.size()); }
	std::vector<int> FreeAttachPieces(std::span<const int> sizes);
	void BeginTransport(const CUnit*) override { BayDoors(true); }
	void TransportPickup(const CUnit*) override { BayDoors(false); }
	void StartUnload() override { BayDoors(true); }
	void TransportDrop(const CUnit*, const float3&) override { BayDoors(true); }
	void EndTransport() override { BayDoors(false); }

	static constexpr size_t WRECK_POSE_EACH = 6;
	std::vector<float> WreckPose() const;   // what a death clip leaves its wreck: x, y, z, then the three turns, by piece; empty: none
	bool ProductBay(float3& at, bool& open) const;   // UnitScriptClips.cpp: UnitScriptApi.h, ProductBay
	// Read the saved gait that drove this frame. No second clock or remembered stance.
	std::array<float, 2> ContactWeights() const {
		if (!definition || !state || !state->started || state->dead || state->deathFrame >= 0 ||
			!definition->walk.Active() || Stowed()) return {};
		return {state->gait.walkWeight, state->gait.turnWeight};
	}
	int LetOut(const CUnit& product);   // UnitScriptLayers.cpp: UnitScriptApi.h, LetOut
	void DeckUsed() { state->layers.deck = definition->layers.Has(KT1::Core::UnitAnim::LayerClips::DECK); }   // UnitScriptApi.h
	void Probe(lua_State* L) const;   // UnitScriptProbe.cpp: Spring.KT1.UnitScript.Probe, a development read

private:
	void FollowCheeks();
	float RailFlashOffset(int piece) const;
	void BayDoors(bool open);   // turns the paired bay pieces if present
	// a kicked piece: where its axis goes, how fast, how long it holds (pm/aim.lua Kick, KickGun)
	struct KickDef { float back = 0, out = 0, home = 0, angle = 0, holdMs = 0; };
	struct WeaponDef {
		KT1::Core::UnitScript::ShotDef shot;
		int mount = 0;                   // the weapon number of the mount's first weapon
		int turret = -1, barrel = -1, barrelb = -1, lid = -1, glow = -1;
		// fire_spin<n>: a piece (a gatling's barrel cluster) that turns while this weapon charges or its salvo leaves
		int fireSpin = -1, fireSpinAxis = 2;
		float fireSpinSpeed = 0, fireSpinAccel = 0;   // rad/s; the change of rad/s each frame
		int fireSpinAfter = 0;   // steps it goes on after the weapon last aimed: a single shot is over before anything turns
		int yaw = -1, pitch = -1;        // the pieces an aim turns
		int aimFrom = -1, muzzle = -1;
		std::vector<int> barrels, muzzles;           // muzzles: one a barrel, for barrels that fire in turn or together
		int barrelCount = 1;
		KT1::Core::UnitScript::BarrelOrder order = KT1::Core::UnitScript::BarrelOrder::Single;
		bool rack = false, unpackLocks = false;
		bool hideFired = false;          // customParams hide_muzzle: a barrel is a missile, gone once fired and back when the weapon has reloaded
		bool kicks = false;              // a kick along `kick`; gunKick: the piece, unless a rack's barrel
		int gunKick = -1;
		std::vector<int> kickers;        // kick=<piece>,<piece>: one a shot, in turn
		KickDef kick;
		float yawRate = 0, yawRange = 0, pitchRate = 0, pitchRange = 0, pitchCentre = 0, tolerance = 0;
		int yaw2 = -1;                   // port 06-113: a second yaw joint above the gun's (e.g. a torso), turned first
		float yaw2Rate = 0, yaw2Range = 0;
		int carrier = -1;                // another weapon's yaw piece this gun's turret stands on; its arc turns with that piece
		float yawCentre = 0;             // port 06-085: radians from the hull's front to the middle of the heading arc (customParams yaw_center)
		bool yawOnly = false;            // PARITY: YawOnlyOnTarget: its pitch never holds a shot back
		bool elevation = false;          // elev_min, elev_max, elev_rest
		float elevMin = 0, elevMax = 0, rest = 0;
		bool aft = false;                // the model's turret stands facing the stern: its joints turn from there
		float rangeMin = 0;              // elmos
		float restDelayS = 0;            // anim-rest-delay: customParams scan_interval, seconds; 0: the unit-wide rest delay
		bool manual = false;             // fired by the manual order only (commandFire)
		std::string effect;              // the muzzle effect
	};
	enum class Base { Combat, Factory, Builder, Static };
	struct Definition {
		float scale = 1;                 // the size the model is loaded at (Data/ModelScale.h); a fixed length of a rig is times this
		Base kind = Base::Static;
		bool animated = false;           // pm_unit.lua: a descriptor and the animation; else the plain script
		bool holdExempt = false;         // a combat fixture's gun fires on attack orders under hold fire
		bool surfaceGuns = false;        // customParams supcom_surface_guns: its guns that cannot fire submerged are off while diving
		float deckGunOpenS = 0;          // N40: customParams supcom_deck_gun_open_s: after surfacing its guns that cannot fire submerged wait this long; 0: no wait
		bool commandUnit = false;        // 13-096: customParams armour_class "command"; its gun waits while it works
		float shotMinEnergy = 0;         // DS-000074: a command unit's special shot (gamedata/kt1/ara_commander.lua)
		int shotLaunchDelay = 0;         // frames from the first aim to the launch
		float ownDeathDelay = -1;        // customParams death_delay; -1: none
		float deathAnimS = 0;            // death-wreck-timing: customParams death_anim_s, the death animation length; 0: none
		KT1::Core::Wrecks::Timing::FloorTouch floorTouch;   // customParams death_floor_s, death_floor_per_mu
		float deathLandS = 0;            // customParams death_land_s: a naval unit killed ashore
		KT1::Core::Wrecks::DeathVariants::List deathDraws;   // customParams death_variants: the death animations one is drawn from
		float deathMinBuilt = KT1::Core::UnitAnim::DeathClip::MIN_BUILT;   // customParams death_clip_built: no death clip below this share
		bool ship = false;               // death-wreck-timing: eco_mode surface ship or submarine
		bool floats = false;             // Wrecks::Timing::Floats: over water it sinks, and its wreck comes, as a ship's
		bool naval = false;              // Wrecks::Timing::Naval: its death animation plays only over water
		int base = -1, nano = -1;
		bool orbitBase = false;   // a satellite base: its Open clip is the hatch, its Activate clip takes the arm aside (OrbitBase)
		int padPiece = -1;   // the description's pad_piece: a factory's product is built and waits under this piece, at the factory's own height
		float hullFloor = 0, hullDrop = 0;   // customParams supcom_hull_floor, supcom_hull_drop: a hull that follows the sea floor, elmos; 0: none
		int hullEvery = 1;                   // customParams supcom_hull_period: the steps between two looks at the floor
		std::vector<int> attachPoints;   // attach_point_01..: small riders; empty: piece 0, as before
		std::vector<int> attachMedium, attachLarge;   // attach_point_med_01.., attach_point_lrg_01..
		KT1::Core::UnitScript::BayPair bay;   // doors or clamps for loading and unloading
		KT1::Core::UnitScript::RocketVtol::Rig vtol;
		std::vector<WeaponDef> weapons;
		KT1::Core::UnitScript::CraneBattery::Rig crane;
		int pairedYaw = -1;              // second shoulder of a single dual-barrel weapon
		// the animation
		KT1::Core::UnitAnim::UnitState unit;       // the fixed part and the first state
		KT1::Core::UnitScript::Burster::Rig burster;
		KT1::Core::UnitScript::WalkClips::Set clips;   // the model's own walk and turns, for the generic leg cycle
		KT1::Core::UnitAnim::ClipPlayer::Set roleClips;   // the model's own clips for a job (construction, death)
		bool hasRoleClips = false;
		bool parkBerthLoop = false;       // return idle naval cranes to rest after the hull leaves
		KT1::Core::UnitAnim::LayerClips::Set layers;   // the clips that run beside it
		bool hasLayers = false;
		bool foldsWhenPaused = false;     // an Arachnid engineering station closes slowly while its work is paused
		int reloadWeapon = 0;             // the weapon whose salvo starts the Reload clip
		std::vector<int> carried, clamps;  // its customParams fired_pieces: the missiles that go as it fires, and what holds each (-1: nothing)
		KT1::Core::UnitAnim::Hatches::Rig hatches;   // over the tubes of its weapons
		KT1::UnitScripts::ClipWalk walk;
		int productPad = -1;              // a mobile factory's build point, in a bay its BuildOpen clip opens; -1: it has no bay
		bool submarine = false, lands = false, builder = false, landedOnly = false;
		KT1::Core::Fx::SizeBucket size = KT1::Core::Fx::SizeBucket::M;
		bool hasWork = false, hasFunc = false, hasMisc = false, hasRam = false, hasRadar = false, hasLink = false, needsOperating = false;
		KT1::Core::UnitAnim::Misc::Parts parts = KT1::Core::UnitAnim::Misc::Parts::Plain;   // what stops its moving parts
		bool partsStopInUpgrade = false;
		KT1::Core::UnitAnim::StageSaved stage;
		KT1::Core::UnitAnim::WorkSaved work;
		KT1::Core::UnitAnim::FuncSaved func;
		KT1::Core::UnitAnim::RamSaved ram;
		KT1::Core::UnitAnim::RadarSaved radar;
		bool idleLoop = false;            // the descriptor's idle_clip: the model's Idle clip runs while the unit works, and holds its pose while it does not
		bool radarIdle = false;           // T1 X uses its tentacle loop while radar coverage is live
		bool radarClip = false;           // the activation layer owns the mast instead of the PM thread
		KT1::Core::UnitAnim::LinkSaved link;
		int shield = -1;                 // the shield piece of a unit whose descriptor has a shield
		bool hasShield = false;          // the descriptor has a shield: the look is stepped
		float shieldIdle = 0.1f;         // DESIGN: the dome's opacity at full health (ANM-004 v2 SF-ANM-4; customParams anm_shield_idle_opacity)
		float shieldLife = 0.6f;         // DESIGN: seconds an impact mark lasts (customParams anm_shield_impact_life)
		// pm/work.lua's upgrade, sensor, spinners, dock cranes
		bool upgrade = false, sensor = false, sensorSpin = false, spinners = false, dock = false;
		bool settles = false;      // it makes its income only while settled (Rules/Settle): its Activate clip, light and spinners follow that
		int settleLight = -1;      // the piece that holds all its light, shown while settled
		int upgradePiece = -1, sensorPiece = -1;
		KT1::Core::UnitAnim::Work::ArmLimits armLimits;
		float buildS = 0;          // descriptor a_build_s: seconds of one build cycle; 0: the shared rates
		float holdS = 0;           // descriptor a_hold_s: seconds a silo's door stays open after a launch; 0: the shared hold
		int tacticalRear = -1;   // the second hinge of the paired tactical doors
		bool launchDoor = false;   // the function door opens for a missile launch
		bool hatchery = false;     // an Arachnid land factory: narrow arm stops
		int secondArmYaw = -1, secondArm = -1;   // matched arm_yaw_r and arm_r on dual-arm builders, arm_yaw_b and arm_b on the Arachnid land factories
		int thirdArmYaw = -1, thirdArm = -1;     // the middle arm of a three-arm builder, arm_yaw_c and arm_c; it moves with the first
		std::vector<KT1::Core::UnitAnim::FactoryArm::Arm> factoryArms;   // a factory's arms that no clip moves
		bool launches = false;                   // the FINISH_LAND layer is the model's Launch clip: it runs for an aircraft and holds no product
		bool armsDeploy = false;                 // the build loop starts away from rest: ArmsDeploy and ArmsStow lead there and back
		std::array<int, KT1::Core::UnitAnim::FoldArm::N_PIECE> foldArm{};   // the T3 Arachnid land factory's third arm
		bool hasFoldArm = false;                 // all its pieces are there
		std::vector<std::array<int, KT1::Core::UnitAnim::RaisedArm::N_PIECE>> raisedArms;   // The Grey's land factories: their arms; empty: none
		int ramBody = -1, ramRod = -1;           // the T1 one's cylinder
		std::vector<int> gaugeBars;     // bottom to top, optional storage indicator
		float gaugeSpan = 0.0f;
		bool tiltedGauge = false;     // derived from the model, no per-unit state
		std::vector<int32_t> spinPieces, spinAxes;
		std::vector<float> spinRads;
		int32_t craneYaw[KT1::Core::UnitAnim::Misc::N_CRANE] = {-1, -1, -1, -1}, craneArm[KT1::Core::UnitAnim::Misc::N_CRANE] = {-1, -1, -1, -1};
		std::vector<KT1::Core::UnitAnim::Misc::CraneWay> craneWays;   // one per crane, or none: the shared angles
		std::vector<KT1::Core::UnitScript::CrawlerRun> crawlers;   // pm/loco.lua: both belt runs, or none
		int prop2 = -1;                       // a ship's second propeller
		float wheelTrack = 0;                 // how far out the wheels stand, elmos
		std::vector<int> nacelleBlades;       // the propeller on each tilting nacelle, or none
		struct GearPart { int piece, axis; float down, up; };   // radians
		std::vector<GearPart> gearParts;      // the descriptor's gear_legs: these instead of gear1 and gear2
		struct PodPart { int piece, axis; float hover, forward; };   // radians
		std::vector<PodPart> podParts;        // the descriptor's pods
		struct FlapPart { int piece; float port; float axis[3]; };   // port: +1, starboard -1; the hinge's direction on that side
		std::vector<FlapPart> flapParts;      // the descriptor's flaps
		struct FinPart { int piece, order; float x, y, most; };   // the joint from the piece's pivot, elmos; radians
		std::vector<FinPart> finParts;        // the descriptor's fins
		struct FollowPart { int piece, axis, lead; };
		std::vector<FollowPart> followParts;  // the descriptor's follow: pieces that take each turn of a gun's
		float gearLift = 0;                   // how far the model rises to stand on them, elmos
		std::vector<int> wakeBones, kickBones;   // airfx-hover-naval-bones: ship wakes and hover kick-up on these pieces; empty: the unit centre
		KT1::Core::UnitScript::ScrollerDef scroller;               // ANM-001 v4: the texture scroller, or none
		// pm/death.lua
		int deathClass = 0, deathVariants = 0;
	};
	// a kicked piece on its way home
	struct Home { int32_t piece, frame; float speed, side; };
	// one aim per mount waits for its pieces (Signal and SetSignalMask by mount)
	struct AimWait { int32_t weapon, frame; float heading, pitch; };
	struct State {
		// first what every step reads of every unit: side by side in memory
		std::vector<Home> homes;
		std::vector<AimWait> aims;
		std::vector<KT1::Core::UnitScript::ShotState> shots;
		int32_t spinState = -1, workState = 0, workTarget = -1, deathFrame = -1;
		bool building = false, dead = false, lockMotion = false, started = false;
		KT1::Core::UnitAnim::UnitState unit;
		KT1::Core::UnitAnim::StageSaved stage;
		KT1::Core::UnitAnim::WorkSaved work;
		KT1::Core::UnitAnim::FuncSaved func;
		KT1::Core::UnitAnim::RamSaved ram;
		KT1::Core::UnitAnim::RadarSaved radar;
		KT1::Core::UnitAnim::LinkSaved link;
		KT1::Core::UnitAnim::ShieldTrack shield;   // the shield look (ANM-004 v2 R5); not saved, as the Lua script kept it
		KT1::Core::UnitScript::ScrollerTrack scroller;   // ANM-001 v4: the scroller lanes and the last position
		KT1::Core::UnitAnim::AraCommander::Charge special;   // DS-000074: the special shot's arming; saved, as in CommanderScript (DS-000234)
		KT1::Core::UnitAnim::FoldArm::Track foldArm;   // saved; the raised arms have it in a factory of The Grey
		KT1::Core::UnitAnim::ClipPlayer::Head clip;    // saved
		KT1::Core::UnitAnim::DeathClip::Fall fall;     // saved
		KT1::Core::UnitAnim::LayerClips::State layers;   // saved
		KT1::Core::SubDive::HullDive hull;             // saved
		std::vector<KT1::Core::UnitAnim::Hatches::Hatch> hatches;   // saved
		KT1::Core::UnitAnim::AraCommander::Gait gait;   // the walk clips of a plain combat unit
	};

	static const Definition& DefinitionFor(const UnitDef& def);
	static Definition ReadDefinition(const UnitDef& def);
	static void ReadWeapons(const UnitDef& def, const struct DefReader& in, Definition& out);
	static void ReadSpecialShot(Definition& out);
	static void ReadAimWeapons(const UnitDef& def, const struct DefReader& in, Definition& out);
	static void ReadAnimation(const UnitDef& def, const struct DefReader& in, Definition& out);
	static void RestMounts(Definition& out);   // torso-rest: U.W from the weapons, for the rest pose
	static void ReadRoleClips(const UnitDef& def, const struct DefReader& in, Definition& out);
	static void ReadFactoryArms(const UnitDef& def, const struct DefReader& in, Definition& out);
	static void ReadLayers(const UnitDef& def, const struct DefReader& in, Definition& out);
	static void KeepClear(const UnitDef& def, const Definition& d, KT1::Core::UnitAnim::ClipPlayer::Clip& clip, const char* name);   // no such clip moves what the match reads
	static void ReadLooks(const UnitDef& def, const struct DefReader& in, Definition& out);

	void Bind();
	void RestoreModel();
	void Serialize(creg::ISerializer* s);
	std::string Pack() const;
	bool Unpack(const std::string& bytes);

	const WeaponDef* Weapon(int weapon) const;
	int TubeSlot(int weapon) const;   // the tube of the shot that leaves now, or else of the next one, counted from 0
	void Wake();
	void BuildStarted();
	void TorsoToWork(float heading);   // a plain-script command unit: its torso turns to what it works on
	bool TorsoAtWork() const;
	void Tick(int frame);
	void StrideFrame(int frame);   // between two ticks: the pose of a walk or turn too quick for them
	bool ClipsWait() const;        // the walk clips wait while a weapon stands unpacked
	void AimPose(int frame);
	void TacticalLids(bool spawn);
	void Crawlers();
	void FlightParts();   // UnitScriptParts.cpp: engine pods and flaps
	void Fins();          // UnitScriptParts.cpp: a swimming hull's side fins
	void FollowGuns();    // UnitScriptParts.cpp
	static void ReadParts(const KT1::Core::UnitScript::Desc& D, const std::function<int(const std::string&)>& piece, const std::vector<float>& modelX, Definition& out);
	void Scrollers(int f);
	void HullFrame(int f);
	bool AimIdle() const;
	float NextSleep(int frame);
	bool Reach(const WeaponDef& w, float heading, float pitch, float& yaw, float& pit);
	void TurnYaw(const WeaponDef& w, float yaw);   // port 06-113
	int AimPoll(const WeaponDef& w, const KT1::Core::UnitScript::ShotState& s, float heading, float pitch);   // frames to wait; 0: ready
	void PollAims(int frame);
	void PollCharges(int frame);
	void RestCommandTorso(int frame);   // torso-rest: an m3 command unit's mounts go home
	void MuzzleEffect(const WeaponDef& w, int piece);
	void FireSpins();
	void Kick(const WeaponDef& w, int piece, float reload);
	bool HoldsFire(const WeaponDef& w) const;
	bool SpecialShot(const WeaponDef& w) const { return definition->commandUnit && w.manual; }   // DS-000074
	KT1::Core::UnitAnim::AraCommander::ShotInput ReadShot(int weapon) const;
	bool CommandWorking() const;      // 13-096
	bool PartsRun() const;            // Core/UnitAnim/Misc.h PartsRun: the moving parts run
	// UnitScriptWork.cpp
	void WorkTick(int frame);
	void WorkBlock(int frame);
	void FoldArmFrame();
	void RaisedArmFrame();
	void RestRaisedArms();
	// UnitScriptClips.cpp
	void ClipFrame();
	void ShowReloaded();
	void PoseClip(const KT1::Core::UnitAnim::ClipPlayer::Clip& clip, float time);
	KT1::Core::Wrecks::DeathVariants::Played PlayedDeath(int killedAt) const;   // the death animation of a unit killed at that step
	bool PlayDeathClip(const KT1::Core::UnitAnim::DeathClip::Facts& facts, float depth);   // false: this death plays no clip
	std::vector<float> Offsets(const KT1::Core::UnitAnim::ClipPlayer::Clip& clip) const;
	void PoseDeath(const KT1::Core::UnitAnim::ClipPlayer::Clip& clip, float time, float lowered);
	float LoweredNow(int frame) const;
	int RootIndex() const;
	bool ArmsMayAim() const;
	void FactoryArmsWork(float beat, bool sweeps);
	bool ArmsAreHome();
	void AimArm(int piece, int axis, float speed, float angle);
	float ClipArmBase(int piece, int axis) const;
	bool ClipOwns(int piece) const {
		return (definition->hasRoleClips && definition->roleClips.Owns(piece)) || (definition->hasLayers && definition->layers.Owns(piece));
	}
	// UnitScriptLayers.cpp
	void LayerFrame();
	void LayerStart();
	void RadarLayer(bool resumed);
	void FoldStep();
	bool LayerWants(int role) const;
	bool LayerDown() const;
	void LayerPose(int role, bool stays);
	float LayerBase(int role, const KT1::Core::UnitAnim::ClipPlayer::Track& t) const;
	void ReloadFired(int weapon);
	void ReloadStep();
	void ShowCarried();
	void HatchFired(int weapon);   // UnitScriptHatches.cpp
	void HatchFrame();
	void SettleFrame();
	void PoseHatch(int k);
	bool RunningUpgrade() const;   // the upgrade no longer waits for the current product
	bool Upgraded() const;   // the Upgrade clip has the unit, and every other look waits
	bool Waking() const;     // it stands still while it rises, and while it goes ashore or afloat
	bool Striding() const;   // the walk or a turn clip has the legs
	bool Folds() const;      // the model has a Fold clip, for a transport
	bool Stowed() const;     // and it is carried, or not unfolded yet: no walk
	void StageTick();
	void MiscTick(int frame);
	void FuncTick(bool operating);
	void Blink(KT1::Core::UnitAnim::FuncIn& in);
	void GaugeFrame();
	void ShieldLook();
	void LinkTick();
	uint32_t DockBusy() const;
	void ApplyFunc(const std::vector<KT1::Core::UnitAnim::FuncCall>& calls);
	void RamStart(int frame);
	void RamFrame(int frame);
	void RamIssue(const std::vector<KT1::Core::UnitAnim::RamCall>& calls, int frame);
	void RadarStart(int frame);
	void RadarFrame(int frame);
	void RadarAdvance(int frame, bool first);
	void RadarIssue(const std::vector<KT1::Core::UnitAnim::RadarCall>& calls);
	bool SilentCargo() const;
	float DeathDelay() const;
	void DeathPlay(float delay, int32_t clsOverride = -1);
	// UnitScriptProbe.cpp: what only the probe reads; not saved
	void ProbeAim(int weapon, float pitch);
	void ProbeKicks(int weapon, const std::vector<int>& barrels);
	struct ProbeTrack {
		bool workAim = false;
		float workYaw = 0, workPitch = 0;
		std::vector<int> aimCalls;
		std::vector<float> aimPitch;
		std::vector<std::vector<int>> kicks;   // by weapon, by barrel: the frame it last kicked
		std::vector<int> fired;                // by weapon: the frame it last fired
		int deathT0 = -1, deathVariant = -1;
		float deathDelay = 0;
		bool deathPlayed = false;
		int clipDir = 0;                       // the clip's last step: 1 forward, -1 backward, 0 it stands
	} probe;

	const Definition* definition = nullptr;
	std::unique_ptr<State> state;
	KT1::Core::UnitScript::ChargeWatch charges;   // not saved; open after a load
};

#endif
