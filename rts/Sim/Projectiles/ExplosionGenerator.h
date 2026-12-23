/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef EXPLOSION_GENERATOR_H
#define EXPLOSION_GENERATOR_H

#include <string>
#include <vector>

#include "Rendering/GroundFlashInfo.h"
#include "System/UnorderedMap.hpp"
#include "System/Threading/SpringThreading.h"
#include "Game/GameHelper.h"

static constexpr const char* CEG_PREFIX_STRING = "custom:";

class LuaParser;
class LuaTable;
class float3;
class CUnit;
class CFeature;
class CWeapon;
class IExplosionGenerator;
struct WeaponDef;
struct CExplosionParams;

struct SExpGenSpawnableMemberInfo;

// Finds C++ classes with class aliases
class ClassAliasList
{
public:
	void Load(const LuaTable&);
	void Clear() { aliases.clear(); }

	std::string ResolveAlias(const std::string& alias) const;
	std::string FindAlias(const std::string& className) const;

private:
	spring::unordered_map<std::string, std::string> aliases;
};



// loads and stores a list of explosion generators
class CExplosionGeneratorHandler
{
public:
	enum {
		EXPGEN_ID_INVALID  = -1u,
		EXPGEN_ID_STANDARD =  0u,
		EXPGEN_ID_FALLBACK =  1u,
	};

	void Init();
	void Kill();

	void ParseExplosionTables();
	void ReloadGenerators(const std::string&);

	unsigned int LoadCustomGeneratorID(const char* tag) { return (LoadGeneratorID(tag, CEG_PREFIX_STRING)); }
	unsigned int LoadGeneratorID(const char* tag, const char* pre = "");

	IExplosionGenerator* LoadGenerator(const char* tag, const char* pre = "");
	IExplosionGenerator* GetGenerator(unsigned int expGenID);

	bool PredictExplosionVisible(const WeaponDef* weaponDef, const CExplosionParams& params, int allyTeamID);

	bool GenExplosion(
		unsigned int expGenID,
		const float3& pos,
		const float3& dir,
		float damage,
		float radius,
		float gfxMod,
		CUnit* owner,
		const ExplosionHitObject& hitObject,
		bool withMutex = false
	);

	const LuaTable* GetExplosionTableRoot() const { return explTblRoot; }
	const ClassAliasList& GetProjectileClasses() const { return projectileClasses; }

protected:
	ClassAliasList projectileClasses;

	LuaParser* exploParser = nullptr;
	LuaParser* aliasParser = nullptr;
	LuaTable*  explTblRoot = nullptr;

	std::vector<IExplosionGenerator*> explosionGenerators;

	spring::unordered_map<unsigned int, unsigned int> expGenHashIdentMap; // hash->id
	spring::unordered_map<unsigned int, std::array<char, 64>> expGenIdentNameMap; // id->name
};




// Base explosion generator class
class IExplosionGenerator
{
public:
	IExplosionGenerator(): generatorID(CExplosionGeneratorHandler::EXPGEN_ID_INVALID) {}
	virtual ~IExplosionGenerator() {}

	virtual bool Load(CExplosionGeneratorHandler* handler, const char* tag) { return false; }
	virtual bool Reload(CExplosionGeneratorHandler* handler, const char* tag) { return true; }
	virtual bool Explosion(
		const float3& pos,
		const float3& dir,
		float damage,
		float radius,
		float gfxMod,
		CUnit* owner,
		const ExplosionHitObject& hitObject,
		bool withMutex = false
	) { return false; }

	unsigned int GetGeneratorID() const { return generatorID; }
	void SetGeneratorID(unsigned int id) { generatorID = id; }

protected:
	unsigned int generatorID;
};


// spawns non-scriptable explosion effects via hardcoded rules
// has no internal state so we never need to allocate instances
class CStdExplosionGenerator: public IExplosionGenerator
{
public:
	CStdExplosionGenerator(): IExplosionGenerator() {}

	bool Load(CExplosionGeneratorHandler* handler, const char* tag) override { return false; }
	bool Explosion(
		const float3& pos,
		const float3& dir,
		float damage,
		float radius,
		float gfxMod,
		CUnit* owner,
		const ExplosionHitObject& hitObject,
		bool withMutex
	) override;
};


// Uses explosion info from a script file; defines the
// result of an explosion as a series of new projectiles
class CExpGenSpawnable;
class CCustomExplosionGenerator: public IExplosionGenerator
{
protected:
	struct ProjectileSpawnInfo {
		unsigned int spawnableID = 0;

		/// number of projectiles spawned of this type
		unsigned int count = 0;
		unsigned int flags = 0;

		/// Kardashev: view-depth cut-off in elmos (CEG key "cullDistance"); <= 0 = never culled. Graphics only.
		float cullDistance = 0.0f;
		/// Kardashev: the lowest Fidelity level (0..2) it is made at (CEG key "minSetting"). Graphics only.
		int minFidelity = 0;
		/// KT1 hook: not made by a hit deeper than this in elmos (CEG key "maxDepth"); <= 0 = at every depth. Graphics only.
		float maxDepth = 0.0f;
		/// KT1 hook: a hit under the water starts it at the water's level (CEG key "atSurface"). Graphics only.
		bool atSurface = false;
		/// KT1 hook: it starts on the ground below, and is not made over water (CEG key "atGround"). Graphics only.
		bool atGround = false;
		/// KT1 hook: not made higher over the ground than this in elmos (CEG key "maxHeight"); <= 0 = at every height. Graphics only.
		float maxHeight = 0.0f;
		/// KT1 hook: made out of view and in fog too (CEG key "madeUnseen"), as an emitter of the original with EmitIfVisible = false. Graphics only.
		bool madeUnseen = false;

		/// parsed explosion script code
		std::vector<char> code;
	};

	struct ExpGenParams {
		std::vector<ProjectileSpawnInfo> projectiles;

		GroundFlashInfo groundFlash;

		bool useDefaultExplosions;
	};

public:
	CCustomExplosionGenerator(): IExplosionGenerator() {}

	static bool OutputProjectileClassInfo();

	/// Kardashev CEG cull (CEG-ZOOM-CULL-SPEC): springsettings read by ReloadCullConfig (at load and once per drawn frame);
	/// cegCulled counts the elements not made (for runs)
	static bool cegCullOn;
	static float cegCullScale;
	// KT1 hook: while set, layers out of view are made too (a strategic blast, whose emitters do not ask). Of this thread: spawners run on many
	static thread_local bool cegMadeUnseen;
	struct MadeUnseen {   // sets it for a scope, and leaves it set where it was
		explicit MadeUnseen(bool on) : before(cegMadeUnseen) { cegMadeUnseen |= on; }
		~MadeUnseen() { cegMadeUnseen = before; }
		MadeUnseen(const MadeUnseen&) = delete;
		MadeUnseen& operator=(const MadeUnseen&) = delete;
		const bool before;
	};
	static int cegFidelity;
	static unsigned int cegCulled;
	static void ReloadCullConfig();
	/// KT1 (RND-006 R1): the factor an effect cut-off takes against a plain view depth in this camera, `detail` included
	static bool cutByWidth;
	static float CutScale(float detail, const class CCamera* cam);
	/// Kardashev effect log (mod option kt1_fxlog=1, KT1::FxDraw::LogOn): the CEG name for its [FXLOG] sys=ceg lines. Log only.
	std::string fxTag;
	static unsigned int GetFlagsFromTable(const LuaTable& table);
	static unsigned int GetFlagsFromHeight(float height, float groundHeight);

	unsigned int CommonVisibleFlags(unsigned int visibilityFlags) const;
	void LogCegLayer(const CExpGenSpawnable* p, int index, unsigned int count, const float3& pos) const;

	/// @throws content_error/runtime_error on errors
	bool Load(CExplosionGeneratorHandler* handler, const char* tag) override;
	bool Reload(CExplosionGeneratorHandler* handler, const char* tag) override;
	bool Explosion(
		const float3& pos,
		const float3& dir,
		float damage,
		float radius,
		float gfxMod,
		CUnit* owner,
		const ExplosionHitObject& hitObject,
		bool withMutex
	) override;

	// spawn-flags
	enum {
		CEG_SPWF_WATER       = 1 << 0,
		CEG_SPWF_GROUND      = 1 << 1,
		CEG_SPWF_VOIDWATER   = 1 << 2,
		CEG_SPWF_VOIDGROUND  = 1 << 3,
		CEG_SPWF_AIR         = 1 << 4,
		CEG_SPWF_UNDERWATER  = 1 << 5,  // TODO: UNDERVOIDWATER?
		CEG_SPWF_UNIT        = 1 << 6,  // only execute when the explosion hits a unit
		CEG_SPWF_NO_UNIT     = 1 << 7,  // only execute when the explosion doesn't hit a unit (environment)
		CEG_SPWF_SHIELD      = 1 << 8,  // execute when the explosion hits a shield
		CEG_SPWF_INTERCEPTED = 1 << 9,  // the weapon projectile was intercepted
		// KT1 hook: a layer's flags are joined by "or", so these four name the water surface and what was struck together
		CEG_SPWF_WATER_OPEN        = 1 << 10,  // on the water surface, nothing struck
		CEG_SPWF_WATER_STRUCK      = 1 << 11,  // on the water surface, a unit, feature or shield struck
		CEG_SPWF_UNDERWATER_OPEN   = 1 << 12,  // under water, nothing struck
		CEG_SPWF_UNDERWATER_STRUCK = 1 << 13,  // under water, a unit, feature or shield struck
		// KT1 hook (air-end-1221): the ending itself, whatever the height
		CEG_SPWF_AIR_OPEN       = 1 << 14,  // in mid-air, nothing struck
		CEG_SPWF_LAND_OPEN      = 1 << 15,  // on the ground, nothing struck
		CEG_SPWF_UNIT_GROUND    = 1 << 16,  // a unit that stands or floats, not under water
		CEG_SPWF_UNIT_AIR       = 1 << 17,  // a unit in the air
		CEG_SPWF_FEATURE_STRUCK = 1 << 18,  // a feature, not under water
		CEG_SPWF_SHOT_STRUCK    = 1 << 19,  // an interceptor that met its shot
		CEG_SPWF_SHOT_DOWN      = 1 << 20,  // a shot shot down; a look with such a layer shows no other one then
		CEG_SPWF_ALWAYS_VISIBLE = 1 << 31,
	};

	enum {
		OP_END      =  0,
		OP_STOREI   =  1, // int
		OP_STOREF   =  2, // float
		OP_ADD      =  4,
		OP_RAND     =  5,
		OP_DAMAGE   =  6,
		OP_INDEX    =  7,
		OP_LOADP    =  8, // load a void* into the pointer register
		OP_STOREP   =  9, // store the pointer register into a void*
		OP_DIR      = 10, // store the float3 direction
		OP_SAWTOOTH = 11, // Performs a modulo to create a sawtooth wave
		OP_DISCRETE = 12, // Floors the value to a multiple of its parameter
		OP_SINE     = 13, // Uses val as the phase of a sine wave
		OP_YANK     = 14, // Moves the input value into a buffer, returns zero
		OP_MULTIPLY = 15, // Multiplies with buffer value
		OP_ADDBUFF  = 16, // Adds buffer value
		OP_POW      = 17, // Power with code as exponent
		OP_POWBUFF  = 18, // Power with buffer as exponent
	};

private:
	void ParseExplosionCode(ProjectileSpawnInfo* psi, const std::string& script, SExpGenSpawnableMemberInfo& memberInfo, std::string& code);
	void ExecuteExplosionCode(const char* code, float damage, char* instance, int spawnIndex, const float3& dir);

protected:
	ExpGenParams expGenParams;
};


extern CExplosionGeneratorHandler explGenHandler;

#endif // EXPLOSION_GENERATOR_H
