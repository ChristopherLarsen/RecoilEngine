/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the base class of a game rule moved from Lua into the engine (game-build docs/engine/rules/INDEX.md).
//
// Every KT1 rule is one folder rts/Game/KT1/Rules/<Name>/ with its .cpp file, a sources.cmake fragment (KT1Register.h)
// and a header only if another KT1 file needs it.
// Stock Recoil files never include a rule; they call the registry (KT1Registry.h) from one-line hooks marked "// KT1 hook: <rule>".
//
// A rule's life, in this order:
//   1. Construct        the registry makes every rule once (each registers itself: KT1Register.h), before anything else is known.
//   2. LoadConfig or    on first use in a game, by mod option kt1_jsonconfig (Data/Check.h): the table gamedata/kt1/<name>.lua
//      ReadConfig       returns (0), or the text of data/kt1/<name>.json (1, and the default when it ships; "{}" when
//                       there is none).
//                       Only for an enabled rule, except in check, which reads both for every rule and compares ConfigValues.
//                       Tuning lives there: no number that a designer may change is a C++ constant. In a game that reads
//                       JSON an unsynced rule's file may be read again while it runs (Data/DataEngine.h), then ConfigReloaded.
//                       A new rule needs only ReadConfig and a .json file.
//   3. Start            unit defs are loaded; read per-def data here (KT1UnitData.h). A synced rule: at game setup,
//                       before LuaRules and any unit (Registry::Setup). An unsynced rule: at the first sim step or
//                       drawn frame, whichever comes first.
//   4. GameFrame(f)     every synced frame, before the Lua GameFrame, under the profiler timer "KT1::<Name>".
//   4b. DrawWorld       unsynced rules that draw: once per drawn frame, in the world's alpha pass (after the engine's own particles),
//                       under the timer "KT1::<Name>". Never changes sim state. Not called in a headless engine (no draw).
//   5. PushLua          fills the table Spring.KT1.<Name> (in every Lua handle: check CLuaHandle::GetHandleSynced for writes).
//
// Determinism (synced rules): no thread-dependent state, no unordered iteration that reaches a result, no wall clock,
// float maths in the same order on every machine. Results go to Lua through the rule's API (Spring.KT1.<Name>.*), at the rule's rate.

#ifndef KT1_RULE_H
#define KT1_RULE_H

#include <cstdint>
#include <string>
#include <vector>
#include <string_view>

#include "Core/Registry/RuleEnums.h"

class LuaTable;
struct lua_State;

// declared only: a rule .cpp includes Core/Registry/SaveChunks.h, Switch.h, Persist.h, Data/Check.h or Data/Report.h
// when it uses them, so a change there rebuilds those files alone
namespace KT1::Core::Registry { class Writer; class Reader; }
namespace KT1::Data { class Values; struct Report; enum class Strictness; }

namespace KT1 {
	struct OrderAsk;   // Host/OrderAsk.h
	// a pass's answer to an order asked without Lua: Ask, only its AllowCommand call-in can say; Nothing, the pass has no part in it
	// (yes, and running the call-in would change nothing); Yes and No, answered and done, the call-in must not run as well
	enum class OrderAnswer { Ask, Nothing, Yes, No };
	inline OrderAnswer OrderSays(bool allow) { return allow ? OrderAnswer::Yes : OrderAnswer::No; }

	struct RuleInfo {
		const char* name;        // "Census": the API table Spring.KT1.Census, the config data/kt1/census.json, the timer KT1::Census
		int version;             // bump when the rule's behaviour changes (logged; listed by Spring.KT1.Rules)
		bool synced;             // a synced rule runs in GameFrame and may change sim state; an unsynced one may not
		const char* replaces;    // the Lua gadget it replaced ("LuaRules/Gadgets/kt1_census.lua"); that gadget stands down when this is on
		bool defaultOn;          // the mod option's value when the game does not set it
		// the rule honours the check-mode contract (KT1Register.h); kt1_<key>=check on a rule without it stops the engine
		bool checkSafe = false;
		// the sim host shows this system intel's fake units too (Host/Fakes.h); false: it sees real units only, as Lua gadgets do
		bool seesFakes = false;
		// what a saved game needs from it (Core/Registry/Persist.h): Unknown blocks a load while the rule runs (LUA-FREE H06)
		Core::Registry::Persist persist = Core::Registry::Persist::Unknown;
		// Required native work remains scheduled and participates in saves when the optional work is off.
		bool runWhenOff = false;
	};

	class Rule {
	public:
		explicit Rule(const RuleInfo& i);
		virtual ~Rule() = default;

		const RuleInfo& Info() const { return info; }
		const std::string& Key() const { return key; }             // "census": lower case of name
		const std::string& OptionKey() const { return option; }    // "kt1_census": the mod option that switches it
		const std::string& TimerName() const { return timer; }     // "KT1::Census"
		bool Enabled() const { return enabled; }
		// the switch as the game set it: off, on, or check (LUA-FREE §3.2: the rule runs and its Lua is not stood down,
		// so both paths run and the proof compares them). Mode is fixed for the run from the rule or family option.
		// Enabled() also includes required work scheduled independently of the optional switch.
		using Mode = Core::Registry::SwitchMode;
		Mode SwitchMode() const { return mode; }
		static const char* ModeName(Mode m);   // "off", "on", "check"
		const std::string& Family() const { return family; }       // "orders"; empty: in no family

		// The .lua config's table (empty when there is no file). Sets every value the rule takes from its config. A rule that
		// also has a .json file only sets values here: check calls it twice.
		virtual void LoadConfig(const LuaTable& cfg) {}
		// Every value the rule runs on that its config sets, by name: what check compares between the two loaders.
		virtual void ConfigValues(Data::Values& values) const {}
		// Reads the file into the rule's config struct (Data::ParseInto) and derives what the rule uses from it. The default
		// is a rule with no keys: its file may hold notes only. A rejected file leaves the struct as it was.
		virtual Data::Report ReadConfig(std::string_view text, Data::Strictness strictness);
		// An unsynced rule: ReadConfig accepted a file while the game runs. Rebuild what was made from the old values.
		virtual void ConfigReloaded() {}
		virtual void Start() {}
		virtual void GameFrame(int frame) {}
		virtual void DrawWorld() {}
		virtual void PushLua(lua_State* L) {}
		// LUA-FREE H07: the passes this rule runs at a Lua gadget layer (Core/Registry/LuaLayers.h), listed once the game is
		// set up: a name that sorts it among that layer's gadgets and the layer. The game gives each a gadget of its own
		// (code/LuaRules/kt1_passes.lua), which calls RunPass with the name every frame, in that gadget's place.
		struct LuaPass { std::string name; double layer = 0; std::vector<std::string> callins; std::vector<int32_t> shots, blasts; };   // KT1 lint: allow double (a Lua gadget layer is a Lua number); callins empty: GameFrame; shots, blasts: the weapon defs it watches (Script.SetWatchProjectile, SetWatchExplosion)
		virtual void LuaPasses(std::vector<LuaPass>& out) const {}
		virtual void RunPass(const std::string& name, int frame) {}
		// a listed call-in other than GameFrame: its arguments are on the stack from index first; returns how many results it
		// pushed. None (0) is "no answer": the pass gadget then answers an Allow* call-in yes and returns nothing from others.
		virtual int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) { return 0; }
		// the same question as the AllowCommand call-in, without Lua (kt1orderask): the same answer and the same changes, or Ask
		virtual OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) { return OrderAnswer::Ask; }
		// UnitCommand without Lua: true when the rule has heard it here, false when its call-in must run
		virtual bool PassHears(const std::string& name, const OrderAsk& order) { return false; }
		// ProjectileCreated (made) or ProjectileDestroyed without Lua (kt1ruledirect): as PassHears
		virtual bool PassShot(const std::string& name, bool made, int projectile, int owner, int weapon) { return false; }
		// UnitDestroyed without Lua (kt1ruledirect): as PassHears. A rule answers for what its call-in reads of these four
		struct UnitGone { int unit, def, team, weapon; };
		virtual bool PassGone(const std::string& name, const UnitGone& gone) { return false; }
		// a hit without Lua (kt1ruledirect 8): as PassHears. NONE_THERE in the attacker's three: there is none
		static constexpr int NONE_THERE = -1;
		struct Blow {
			int unit, def, team;                     // of a map object its own, and no team
			float damage;
			bool paralyzer;
			int weapon, projectile;
			int attacker = NONE_THERE, attackerDef = NONE_THERE, attackerTeam = NONE_THERE;
			float push = 1;                          // the share of the impulse
		};
		virtual bool PassBlow(const std::string& name, Blow& blow) { return false; }          // UnitPreDamaged: changes damage and push as its answer does
		virtual bool PassHit(const std::string& name, const Blow& hit) { return false; }      // UnitDamaged
		virtual bool PassPropBlow(const std::string& name, Blow& blow) { return false; }      // FeaturePreDamaged: unit and def are the map object's
		// Explosion, for a pass that never hides the effect
		virtual bool PassBlast(const std::string& name, int weapon, const float (&at)[3], int owner, int projectile) { return false; }
		// a player's message to the rules (LuaRules' RecvLuaMsg), before Lua sees it; true: handled, nothing else gets it
		virtual bool PlayerMessage(const std::string& msg, int player) { return false; }
		// LUA-FREE H06 part 2, for a rule that declares Persist::Saved: its state at a save, read back after its Start on
		// load. Load gets the version the save wrote and returns false to refuse it; it must read every byte Save wrote.
		virtual uint32_t SaveVersion() const { return 1; }
		virtual uint32_t MinLoadVersion() const { return SaveVersion(); }
		virtual void Save(Core::Registry::Writer& out) const {}
		virtual bool Load(Core::Registry::Reader& in, uint32_t version) { return false; }
		// A previously stateless rule may recover a missing chunk from the already-restored world.
		virtual bool LoadWithoutChunk() { return false; }

	private:
		friend class Registry;
		RuleInfo info;
		std::string key, option, timer, family;
		bool enabled = false;
		Mode mode = Mode::Off;
	};
}

#endif
