/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks, the adapter's own header (the family's other systems use WrecksApi.h): the system around the Core book,
// the engine's reads and writes, the unit defs' facts and the Lua bridge. In check mode the world writes nothing: it
// reports what it would feed the engine, and answers the reads of a wreck it did not make with what Lua says of its own.
#ifndef KT1_RULES_WRECKS_SYSTEM_H
#define KT1_RULES_WRECKS_SYSTEM_H

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "WreckNames.h"
#include "Game/KT1/Core/Wrecks/Book.h"
#include "Game/KT1/Core/Wrecks/WrecksConfig.h"

namespace KT1::Wrecks {

namespace CW = Core::Wrecks;

constexpr char NAME[] = "Wrecks";

// one reported value: the check's answer in check mode, a trace row of a recording run otherwise
// (Core/Wrecks/WrecksReport.h has the keys)
void Give(bool checking, const char* column, int id, int index, int count, float value);

// check mode: the wreck Lua made for a unit this step, and its rotation as Lua read it before posing it
struct LuaWreck {
	int unit = CW::NONE;
	int feature = CW::NONE;
	CW::Angles read{};
	bool used = false;
};

class EngineWorld: public CW::World {
public:
	CW::UnitFacts Unit(int unit) override;
	std::optional<Core::OffMap::Rect> ReturnBounds(int unit) override;
	CW::Cost UnitCost(int def) override;
	CW::Cost AddedCost(int unit) override;
	float Ground(float x, float z) override;
	float Random() override;
	CW::DeathVariants::Draw DeathDraw(int unit) override;
	CW::FeatureFacts Feature(int feature) override;
	int Make(const CW::Creation& creation) override;
	void Block(int feature, const CW::Creation& creation) override;
	CW::Angles Rotation(int feature) override;
	void Lay(int feature, int unit, const CW::Angles& angles) override;
	void Keep(int feature, const CW::Angles& angles) override;
	void Finish(int feature, const CW::Wreck& wreck) override;
	void Shrink(int feature, float metal, float energy, float maxMetal, float maxEnergy) override;
	void Remove(int feature) override;

	void Reset(bool check) {
		checking = check;
		lua.clear();
	}
	void LuaMade(const LuaWreck& wreck) { lua.push_back(wreck); }
	void ClearLua() { lua.clear(); }

private:
	const LuaWreck* OfFeature(int feature) const;

	bool checking = false;
	std::vector<LuaWreck> lua;
};

class System {
public:
	explicit System(const CW::WrecksConfig& config): config(config) {}

	bool Checking() const;
	// the Lua side was loaded (afresh): defs are read, nothing is kept
	void Reset(bool rateFix, float damageScale);
	// no Reset came yet: the system starts empty with the config's damage scale
	void EnsureReady();
	bool Ready() const { return ready; }
	void Save(Core::Registry::Writer& out) const;
	bool Load(Core::Registry::Reader& in);   // false: the saved game is refused

	// eco_wrecks.lua's call-ins and step, at its place
	void SetValues(CW::Values v) { values = std::move(v); }
	void UnitDamaged(int unit, float damage, bool paralyzer);
	void UnitDestroyed(int unit, int def, int weaponDef);
	float FeatureDamaged(int feature, float damage, int weaponDef);   // the damage it takes
	void FeatureDestroyed(int feature);
	void Step(int frame);
	// development gadgets: what became of a unit's wreck, kept from the first time it is asked
	struct Made {
		std::string why;        // no wreck: the reason ("held": it waits for its release); empty: placed
		CW::Placed placed;
		CW::DeathPose pose;
		int frame = 0;
	};
	const Made* MadeOf(int unit) { keepMade = true; const auto it = made.find(unit); return it != made.end() ? &it->second : nullptr; }
	void Forget(int unit) { made.erase(unit); }
	const CW::Angles* PoseOf(int feature) const;   // as its death left it; nullptr: none

	CW::Book& Core() { return book; }
	EngineWorld& World() { return world; }

private:
	const CW::WrecksConfig& config;
	CW::Book book;
	EngineWorld world;
	bool ready = false;
	CW::Values values;                  // the data tables'
	std::map<int, CW::Angles> poses;    // by feature
	std::map<int, Made> made;           // by unit; not saved
	bool keepMade = false;
};

// what each unit def says, as eco_wrecks.lua reads it at load (WrecksDefs.cpp)
std::vector<CW::DefFacts> ReadDefs(bool& hasWreckFeature);

// the running system: nullptr when it is off. Live() also leaves it nullptr in check mode (Lua owns the state then).
System* Running();
System* Live();

} // namespace KT1::Wrecks

#endif
