/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/MatchOptions, engine-free (LUA-FREE S27 M1). MCH-CORE-OPTIONS runs the Core on the input sets that game-build's
// tools/test/cases/mch_core_cases.lua recorded from the real mch_options.lua, against that record
// (tools/test/core_cases/matchoptions/options.json); the record is checked against the Lua on every Lua test run.

#include "../KT1CaseLoader.h"
#include "../KT1Test.h"

#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsSave.h"
#include "Game/KT1/Data/MatchOptionsData.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"
#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Test/TestIdent.h"

#include <string>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::MatchOptions;

namespace {
	std::string Str(simdjson::dom::element e) { return std::string(std::string_view(e)); }

	Value Typed(simdjson::dom::element v) {
		simdjson::dom::object o = v;
		for (auto field : o) {
			const std::string_view k = field.key;
			if (k == "b") return Value::Bool(bool(field.value));
			if (k == "n") return Value::Number(static_cast<KT1::Core::DetMath::LuaNumber>(double(field.value)));
			if (k == "s") return Value::String(std::string(std::string_view(field.value)));
		}
		return Value::Nil();
	}

	bool ReadConfig(simdjson::dom::element config, Registry& r, SetupValues& mv, std::string& error) {
		DataReader reader;
		const std::string text = simdjson::minify(config);
		const bool ok = reader.Read(text, r, mv);
		error = reader.error;
		return ok;
	}

	Registry TestRegistry() {
		Registry r;
		Option mode;
		mode.id = "mode"; mode.kind = OptionKind::Enum; mode.domain = {Value::String("a"), Value::String("b")};
		mode.def = Value::String("a"); mode.sim = true;
		Option cap;
		cap.id = "cap"; cap.kind = OptionKind::IntList; cap.domain = {Value::Number(10), Value::Number(20)};
		cap.def = Value::Number(10); cap.sim = true; cap.unrated = true;
		Option flag;
		flag.id = "flag"; flag.kind = OptionKind::Bool; flag.def = Value::Bool(false);
		flag.hasRequires = true; flag.req.id = "mode"; flag.req.in = {Value::String("b")};
		r.options = {mode, cap, flag};
		return r;
	}

	DefFacts Def(int32_t id, const char* name, const char* tier, bool canMove = true) {
		DefFacts d;
		d.id = id; d.name = name; d.tierText = tier; d.canMove = canMove;
		return d;
	}
}

KT1_JSON_CASES("matchoptions") {
	Registry reg;
	SetupValues mv;
	std::string error;
	KT1_CHECK_MSG(ReadConfig(data["config"], reg, mv, error), error);
	KT1_CHECK_EQ(reg.options.size(), size_t(37));
	for (simdjson::dom::element run : simdjson::dom::array(data["runs"])) {
		const std::string name = Str(run["name"]);
		ModOptions opts;
		for (simdjson::dom::element kv : simdjson::dom::array(run["opts"])) opts[Str(kv["key"])] = Str(kv["value"]);
		const Resolved got = Resolve(reg, opts);
		const simdjson::dom::element want = run["expected"];
		KT1_CHECK_MSG(got.result.ok == bool(want["ok"]), name + ": ok");
		KT1_CHECK_MSG(got.result.rated == bool(want["rated"]), name + ": rated");
		KT1_CHECK_MSG(got.devRun == bool(want["dev_run"]), name + ": development run");
		KT1_CHECK_MSG(got.lenient == bool(want["lenient"]), name + ": lenient");
		KT1_CHECK_MSG(got.result.err.option == Str(want["option"]), name + ": failing option " + got.result.err.option);
		KT1_CHECK_MSG(got.result.err.reason == Str(want["reason"]), name + ": reason " + got.result.err.reason);
		KT1_CHECK_MSG(got.result.err.depends == Str(want["depends"]), name + ": depends");
		KT1_CHECK_MSG(SimText(reg, got.result.config) == Str(want["sim_text"]), name + ": sim text " + SimText(reg, got.result.config));
		size_t n = 0;
		for (simdjson::dom::element c : simdjson::dom::array(want["config"])) {
			const std::string id = Str(c["id"]);
			const auto it = got.result.config.find(id);
			KT1_CHECK_MSG(it != got.result.config.end() && it->second == Typed(c["value"]), name + ": config " + id + " = " +
				(it == got.result.config.end() ? std::string("missing") : Text(it->second)));
			++n;
		}
		KT1_CHECK_MSG(n == got.result.config.size(), name + ": config size");
		size_t s = 0;
		for (simdjson::dom::element c : simdjson::dom::array(want["submitted"])) {
			const std::string id = Str(c["id"]);
			const auto it = got.submitted.find(id);
			KT1_CHECK_MSG(it != got.submitted.end() && it->second == Typed(c["value"]), name + ": submitted " + id);
			++s;
		}
		KT1_CHECK_MSG(s == got.submitted.size(), name + ": submitted size");
	}
}

KT1_CASE("MCH-CORE-REQUIRES", "MCH-001 v2 R3/R4: nothing is refused; an unmet dependency is kept, out of domain falls back") {
	Registry r = TestRegistry();
	const Resolved dep = Resolve(r, {{"flag", "1"}});
	KT1_CHECK(dep.result.ok);
	KT1_CHECK(dep.result.err.option.empty());
	KT1_CHECK(dep.result.config.at("flag") == Value::Bool(true));
	KT1_CHECK(Resolve(r, {{"flag", "1"}, {"mode", "b"}}).result.ok);
	const Result unk = ValidateConfig(r, {{"nosuch", Value::String("1")}}, false);
	KT1_CHECK(unk.ok && unk.unknown.count("nosuch") == 1 && unk.config.count("nosuch") == 0);
	for (Option& o : r.options) if (o.id == "mode") o.fallback = Value::String("c");
	const Result fb = ValidateConfig(r, {{"mode", Value::String("z")}}, false);
	KT1_CHECK(fb.ok && fb.config.at("mode") == Value::String("c"));
}

KT1_CASE("MCH-CORE-TEXT", "numbers read and print as the engine's Lua: whole numbers as %i, tonumber with spaces and hex") {
	KT1_CHECK_EQ(Text(Value::Number(2000)), std::string("2000"));
	KT1_CHECK_EQ(Text(Value::Number(-3)), std::string("-3"));
	KT1::Core::DetMath::LuaNumber n = 0;
	KT1_CHECK(LuaToNumber(" 20 ", n) && n == 20);
	KT1_CHECK(LuaToNumber("0x14", n) && n == 20);
	KT1_CHECK(!LuaToNumber("20x", n));
	KT1_CHECK(!LuaToNumber("", n));
	const Registry r = TestRegistry();
	KT1_CHECK_EQ(SimText(r, Resolve(r, {{"cap", "20"}}).result.config), std::string("cap=20;mode=a"));
	KT1_CHECK(!Resolve(r, {{"cap", "20"}}).result.rated);   // cap is unrated away from its default
}

KT1_CASE("MCH-CORE-RESTRICT", "a preset restricts above its tier but never a command unit; categories and names add") {
	SetupValues mv;
	mv.restrictionMaxTier["tiers 1-2"] = 2;
	std::vector<DefFacts> defs = {Def(1, "tank", "1"), Def(2, "big", "3"), Def(3, "boss", "4"), Def(4, "mex", "1", false), Def(5, "plane", "2")};
	defs[2].commandUnit = true;
	defs[3].ecoCode = "T1-MEX-A"; defs[3].is = Is("T1-BLD-MEX");
	defs[4].canFly = true;
	defs[0].upgradeTo = "big";
	const Setup s = MakeSetup(mv, {{"restrictions", "tiers 1-2"}}, defs, 30);
	KT1_CHECK(s.restrict);
	KT1_CHECK(!Restricted(s, 1) && Restricted(s, 2) && !Restricted(s, 3));
	KT1_CHECK(!AllowCommand(s, 9, -2) && AllowCommand(s, 9, -1));
	KT1_CHECK(!AllowCommand(s, 1, CMD_UPGRADE));   // tank upgrades to big, which is restricted
	KT1_CHECK(!AllowUnitCreation(s, 2) && AllowUnitCreation(s, 1));
	const Setup c = MakeSetup(mv, {{"restrict_categories", "economy, air"}, {"restrict_units", "TANK"}}, defs, 30);
	KT1_CHECK(c.restrict && Restricted(c, 4) && Restricted(c, 5) && Restricted(c, 1) && !Restricted(c, 2));
	const Setup none = MakeSetup(mv, {}, defs, 30);
	KT1_CHECK(!none.restrict && none.restricted.empty());
}

KT1_CASE("MCH-CORE-RESTRICT-FACTORY", "factory and engineering station restrictions act independently") {
	std::vector<DefFacts> defs = {Def(1, "station", "2", false), Def(2, "primary", "2", false), Def(3, "secondary", "2", false)};
	for (auto& d : defs) d.isFactory = true;
	defs[0].ecoCode = "T2-ENGSTN-B-X"; defs[0].is = Is("T2-BLD-ENGSTN", Race::Arachnid, 2);
	defs[1].ecoCode = "T2-FAC-LAND-X"; defs[1].is = Is("T2-BLD-FAC-LAND", Race::Arachnid);
	defs[2].ecoCode = "T2-SFAC-LAND-X"; defs[2].is = Is("T2-BLD-ANNEX-LAND", Race::Arachnid);
	const Setup factories = MakeSetup({}, {{"restrict_categories", "factory"}}, defs, 30);
	KT1_CHECK(AllowCommand(factories, 9, -1) && AllowUnitCreation(factories, 1));
	KT1_CHECK(!AllowCommand(factories, 9, -2) && !AllowUnitCreation(factories, 3));
	const Setup stations = MakeSetup({}, {{"restrict_presets", "engineering_stations"}}, defs, 30);
	KT1_CHECK(!AllowUnitCreation(stations, 1) && AllowUnitCreation(stations, 2) && AllowUnitCreation(stations, 3));
}

KT1_CASE("MCH-CORE-RESTRICT-PRESETS", "named presets and the per-unit picker ban kinds of unit, never a command unit (15-070)") {
	SetupValues mv;
	std::vector<DefFacts> defs = {Def(1, "nuke", "3", false), Def(2, "nukesub", "3"), Def(3, "arty", "3", false), Def(4, "mex", "1", false),
		Def(5, "boss", "4"), Def(6, "shield", "2", false)};
	defs[0].ecoCode = "T3-STRIKE-A"; defs[0].is = Is("T3-BLD-SML");
	defs[1].ecoCode = "T3-NAV-STRIKESUB-X"; defs[1].is = Is("T3-NAV-MSLSUB", Race::Arachnid);
	defs[2].ecoCode = "T3-ARTY-X"; defs[2].is = Is("T3-BLD-ARTY", Race::Arachnid);
	defs[3].ecoCode = "T1-MEX-A"; defs[3].is = Is("T1-BLD-MEX");
	defs[4].commandUnit = true;
	defs[5].ecoCode = "T2-SHIELD-Z"; defs[5].is = Is("T2-BLD-SHIELD", Race::Hadean);
	const Setup n = MakeSetup(mv, {{"restrict_presets", "nukes"}}, defs, 30);
	KT1_CHECK(n.restrict && Restricted(n, 1) && Restricted(n, 2) && !Restricted(n, 3) && !Restricted(n, 4));
	const Setup g = MakeSetup(mv, {{"restrict_presets", "game_enders,shields"}}, defs, 30);
	KT1_CHECK(Restricted(g, 1) && Restricted(g, 3) && Restricted(g, 6) && !Restricted(g, 5) && !Restricted(g, 4));
	const Setup u = MakeSetup(mv, {{"restrict_codes", "T1-BLD-MEX,T3-BLD-SML"}}, defs, 30);
	KT1_CHECK(Restricted(u, 4) && Restricted(u, 1) && !Restricted(u, 2));   // T3-BLD-SML does not take T3-NAV-MSLSUB
	KT1_CHECK(Names("T3-BLD-SML", Is("T3-BLD-SML"), "") && !Names("T3-BLD-SML", Is("T3-NAV-MSLSUB"), "") && Names("T2-BLD-SHIELD", Is("T2-BLD-SHIELD", Race::Arachnid, 2), ""));
	// The named preset and the unit picker can both be active. A kind includes the second variant.
	defs[3].ecoCode = "T1-HOVER-TANK-B-A";
	defs[3].is = Is("T1-LAND-HOVER", Race::Human, 2);
	const Setup both = MakeSetup(mv, {{"restrict_presets", "shields"}, {"restrict_codes", "T1-LAND-HOVER"}}, defs, 30);
	KT1_CHECK(!AllowUnitCreation(both, 4) && !AllowCommand(both, 5, -4) && !AllowCommand(both, 5, -6));
	KT1_CHECK(AllowUnitCreation(both, 3) && AllowCommand(both, 5, -3));
	const Setup bad = MakeSetup(mv, {{"restrict_presets", "nonsense"}}, defs, 30);
	KT1_CHECK(!bad.restrict);
	int fams = 0;
	for (const char* f : UNIT_KINDS) fams += FindUnitPreset(f) == nullptr ? 1 : 0;
	KT1_CHECK(fams == static_cast<int>(sizeof(UNIT_KINDS) / sizeof(UNIT_KINDS[0])));
}

KT1_CASE("MCH-CORE-PRESET-UPGRADES", "PARITY:MR6 (UnitsRestrictions.lua:181-216) presets that ban command unit upgrades, and the units that go with them") {
	const auto banned = [](const ModOptions& opts) {
		std::string out;
		for (const char* u : {"AURA", "AURA_ADV", "BLAST", "CLOAK", "DRONE1", "DRONE2", "ENG2", "ENG3", "GUN", "REPAIR", "RES", "SENSOR", "SHIELD", "STEALTH", "TELE", "POD"})
			if (UpgradeBanned(opts, u)) out += std::string(u) + " ";
		return out;
	};
	KT1_CHECK(banned({}) == "" && banned({{"restrict_presets", "nukes,air,shields,nonsense"}}) == "");   // the personal shield is not the original's bubble
	KT1_CHECK(banned({{"restrict_presets", "teleport"}}) == "TELE " && banned({{"restrict_presets", "upgrade_economy"}}) == "RES ");
	KT1_CHECK(banned({{"restrict_presets", "engineer_drones"}}) == "DRONE1 DRONE2 POD ");
	KT1_CHECK(banned({{"restrict_presets", "cloak"}}) == "CLOAK " && banned({{"restrict_presets", "stealth_land"}}) == "CLOAK STEALTH ");
	KT1_CHECK(banned({{"restrict_presets", "nukes,teleport"}, {"restrict_units", "tank, gun"}}) == "GUN TELE ");   // by name as before
	std::vector<DefFacts> defs = {Def(1, "station", "2", false), Def(2, "stationx", "2", false), Def(3, "drone", "2"), Def(4, "mobilestealth", "2"), Def(5, "scout", "1"),
		Def(6, "scoutx", "1"), Def(7, "boss", "4")};
	const char* codes[] = {"T2-ENGSTN-A", "T2-ENGSTN-B-X", "T2-AIR-DRONE-B-A", "T2-LAND-STEALTH-X", "T1-LAND-SCOUT-Z", "T1-LAND-SCOUT-X", "T0-LAND-CMD-X"};
	const KT1::Core::Ident::Unit kinds[] = {Is("T2-BLD-ENGSTN"), Is("T2-BLD-ENGSTN", Race::Arachnid, 2), Is("T2-AIR-DRONE", Race::Human, 2), Is("T2-LAND-JAM", Race::Arachnid), Is("T1-LAND-SCOUT", Race::Hadean), Is("T1-LAND-SCOUT", Race::Arachnid), Is("T0-LAND-CMD", Race::Arachnid)};
	for (size_t i = 0; i < defs.size(); ++i) { defs[i].ecoCode = codes[i]; defs[i].is = kinds[i]; }
	defs[6].commandUnit = true;
	const Setup drones = MakeSetup({}, {{"restrict_presets", "engineer_drones"}}, defs, 30);
	KT1_CHECK(Restricted(drones, 1) && !Restricted(drones, 2) && Restricted(drones, 3) && !Restricted(drones, 4));
	const Setup stealth = MakeSetup({}, {{"restrict_presets", "stealth_land"}}, defs, 30);
	KT1_CHECK(Restricted(stealth, 4) && Restricted(stealth, 5) && !Restricted(stealth, 6) && !Restricted(stealth, 7) && !Restricted(stealth, 1));
	const Setup cloak = MakeSetup({}, {{"restrict_presets", "cloak"}}, defs, 30);
	for (int id = 1; id <= 7; ++id) KT1_CHECK(!Restricted(cloak, id));
}

KT1_CASE("MCH-CORE-PRESET-ENGINEERS", "PARITY:MR6 no hover, land or air leaves the engineers; a tier ban leaves engineers, factories and the economy") {
	std::vector<DefFacts> defs = {Def(1, "eng", "1"), Def(2, "hovertank", "1"), Def(3, "drone", "2"), Def(4, "plane", "1"), Def(5, "pad", "1", false),
		Def(6, "fac3", "3", false), Def(7, "mex3", "3", false), Def(8, "eng3", "3"), Def(9, "tank3", "3"), Def(10, "gen4", "4", false), Def(11, "navfac", "1", false)};
	const char* codes[] = {"T1-ENG-A", "T1-HOVER-TANK-Y", "T2-AIR-DRONE-B-A", "T1-AIR-FIGHT-A", "T1-AIRPAD-A", "T3-FAC-LAND-A", "T3-MEX-A", "T3-ENG-X", "T3-LAND-ASSAULT-A",
		"T4-MEGA-Y", "T1-FAC-NAV-A"};
	const KT1::Core::Ident::Unit kinds[] = {Is("T1-LAND-ENG"), Is("T1-LAND-HOVER", Race::Grey), Is("T2-AIR-DRONE", Race::Human, 2), Is("T1-AIR-FIGHT"), Is("T1-BLD-AIRPAD"), Is("T3-BLD-FAC-LAND"), Is("T3-BLD-MEX"), Is("T3-LAND-ENG", Race::Arachnid), Is("T3-LAND-ASSAULT"), Is("T4-BLD-ARTY", Race::Grey), Is("T1-BLD-FAC-NAV")};
	for (size_t i = 0; i < defs.size(); ++i) { defs[i].ecoCode = codes[i]; defs[i].is = kinds[i]; }
	defs[0].ecoMode = "floating amphibious"; defs[1].ecoMode = "hover"; defs[2].canFly = true; defs[3].canFly = true; defs[7].ecoMode = "hover";
	const Setup hover = MakeSetup({}, {{"restrict_presets", "hover"}}, defs, 30);
	KT1_CHECK(!Restricted(hover, 1) && Restricted(hover, 2) && !Restricted(hover, 8));
	const Setup land = MakeSetup({}, {{"restrict_presets", "land"}}, defs, 30);
	KT1_CHECK(!Restricted(land, 1) && Restricted(land, 2) && Restricted(land, 9) && !Restricted(land, 6));
	const Setup air = MakeSetup({}, {{"restrict_presets", "air"}}, defs, 30);
	KT1_CHECK(!Restricted(air, 3) && Restricted(air, 4) && Restricted(air, 5) && !Restricted(air, 1));
	KT1_CHECK(Restricted(MakeSetup({}, {{"restrict_presets", "naval"}}, defs, 30), 11));
	KT1_CHECK(Restricted(MakeSetup({}, {{"restrict_categories", "hover"}}, defs, 30), 1));   // a category picked by itself takes all of it
	SetupValues mv;
	mv.restrictionMaxTier["tiers 1-2"] = 2;
	const Setup tier = MakeSetup(mv, {{"restrictions", "tiers 1-2"}}, defs, 30);
	KT1_CHECK(!Restricted(tier, 6) && !Restricted(tier, 7) && !Restricted(tier, 8) && Restricted(tier, 9) && Restricted(tier, 10));
}

KT1_CASE("MCH-CORE-CATEGORIES", "unit_categories.Of: tier, structure kinds, movers, engineers") {
	DefFacts d = Def(1, "x", "2", false);
	d.ecoCode = "T2-PD-A"; d.is = Is("T2-BLD-PD");
	auto s = Categories(d);
	KT1_CHECK(s.count("tier2") && s.count("structure") && s.count("defence"));
	d.is = {};
	KT1_CHECK(!Categories(d).count("defence"));
	DefFacts e = Def(2, "e", "1");
	e.ecoCode = "T1-ENG-A"; e.is = Is("T1-LAND-ENG");
	e.ecoMode = "hover";
	s = Categories(e);
	KT1_CHECK(s.count("hover") && s.count("engineer") && s.count("tier1"));
	DefFacts big = Def(3, "b", "5");
	KT1_CHECK(Categories(big).count("experimental"));
	DefFacts odd = Def(4, "o", "1.5");
	KT1_CHECK(Categories(odd).count("tier1.5") == 1);   // as the Lua: s["tier" .. 1.5], a key no category list has
}

KT1_CASE("MCH-CORE-TRUCE", "enemies before the truce's end; allies, missing teams and later frames are not") {
	SetupValues mv;
	const Setup s = MakeSetup(mv, {{"truce", "10"}}, {}, 30);
	KT1_CHECK_EQ(s.truceUntil, 300.0f);
	const auto oneWay = [](int from, int to) { return from == 1 && to == 2; };
	KT1_CHECK(Truce(s, true, TruceAllied(1, 2, oneWay), 299));
	KT1_CHECK(!Truce(s, true, TruceAllied(2, 1, oneWay), 299));
	KT1_CHECK(Truce(s, true, false, 299));
	KT1_CHECK(!Truce(s, true, false, 300));
	KT1_CHECK(!Truce(s, true, true, 10));
	KT1_CHECK(!Truce(s, false, false, 10));
	KT1_CHECK_EQ(MakeSetup(mv, {{"truce", "abc"}}, {}, 30).truceUntil, 0.0f);
}

KT1_CASE("MCH-CORE-PROPS", "the props keep test is a fixed function of position; dense keeps every feature") {
	KT1_CHECK(!PropRemoved(100, 200, PropsKeep("dense")));
	KT1_CHECK(PropRemoved(100, 200, PropsKeep("none")));
	KT1_CHECK_EQ(PropsKeep("bogus"), 1.0f);
	KT1_CHECK(PropRemoved(1234.5f, 777.25f, 0.3f) == PropRemoved(1234.9f, 777.75f, 0.3f));   // floor of the position
	KT1_CHECK(IsScenery("ta_rock1") && IsScenery("bf_tree") && !IsScenery("wreck_ta"));
}

KT1_CASE("MCH-CORE-LENIENT-NUMBER-TEXT", "canonical match text uses the VM formatter for lenient numeric submissions") {
	Registry r = TestRegistry();
	r.formatNumber = [](float value, char* buffer) {
		std::snprintf(buffer, 64, "%s", value == 1.25f ? "fraction-oracle" : "other-number");
	};
	const Resolved match = Resolve(r, {{"m0_autotest", "1"}, {"mch_lenient", "1"}, {"cap", "1.25"}});
	KT1_CHECK(match.result.ok);
	KT1_CHECK(match.result.config.at("cap") == Value::Number(1.25f));
	KT1_CHECK_EQ(SimText(r, match.result.config), std::string("cap=fraction-oracle;mode=a"));
	KT1_CHECK_EQ(Concat({Value::Number(1.25f), Value::Bool(false)}, ", ", r.formatNumber),
		std::string("fraction-oracle, false"));
}

KT1_CASE("MCH-MODE-ARCHIVE-DEFAULT", "the marked game selects MatchOptions unless a system or family override is present") {
	using namespace KT1::Core::Registry;
	const std::string marker = DefaultOnArchiveMarker("matchoptions");
	KT1_CHECK(marker == "gamedata/kt1/defaults/matchoptions-v1.txt");
	for (bool marked : {false, true}) {
		const SystemSwitch rule{"MatchOptions", "match", true, true, marked};
		KT1_CHECK(Resolve(rule, "", "").mode == (marked ? SwitchMode::On : SwitchMode::Off));
		KT1_CHECK(Resolve(rule, "", "0").mode == SwitchMode::Off);
		KT1_CHECK(Resolve(rule, "", "check").mode == SwitchMode::Check);
		KT1_CHECK(Resolve(rule, "1", "0").mode == SwitchMode::On);
		KT1_CHECK(Resolve(rule, "0", "1").mode == SwitchMode::Off);
		KT1_CHECK(Resolve(rule, "check", "1").mode == SwitchMode::Check);
	}
}

KT1_CASE("MCH-SAVE-TYPED-CONFIG", "H06 restores mutated options and the freeze, and rejects incomplete config without mutation") {
	using KT1::Core::Registry::Reader;
	using KT1::Core::Registry::Writer;
	const Config defaults = {{"mode", Value::String("a")}, {"cap", Value::Number(10)}, {"flag", Value::Bool(true)}};
	const Config saved = {{"mode", Value::String("b")}, {"cap", Value::Number(10)}, {"flag", Value::Bool(false)}};
	Writer writer;
	Units hide;
	Save(writer, saved, true);
	Config restored = defaults;
	bool started = false;
	const std::string truncated = writer.Bytes().substr(0, writer.Bytes().size() - 1);
	Reader broken(truncated);
	KT1_CHECK(!Load(broken, restored, started, hide));
	KT1_CHECK(restored == defaults && !started);
	Reader valid(writer.Bytes());
	KT1_CHECK(Load(valid, restored, started, hide));
	KT1_CHECK(restored == saved && started);
}

KT1_CASE("MCH-SAVE-CHK-WITNESS", "well-formed but inconsistent option and freeze chunks do not modify native state") {
	using KT1::Core::Registry::Reader;
	using KT1::Core::Registry::Writer;
	const Config defaults = {{"fraction", Value::Number(1)}, {"flag", Value::Bool(true)}};
	const Config published = {{"fraction", Value::Number(1.23456789f)}, {"flag", Value::Bool(false)}};
	Config restored = defaults;
	bool started = false;
	Units hide;
	Writer wrongFreeze;
	Save(wrongFreeze, published, false);
	Reader flag(wrongFreeze.Bytes());
	KT1_CHECK(!LoadChecked(flag, restored, started, hide, published, true));
	KT1_CHECK(restored == defaults && !started);
	Writer wrongConfig;
	Save(wrongConfig, defaults, true);
	Reader values(wrongConfig.Bytes());
	KT1_CHECK(!LoadChecked(values, restored, started, hide, published, true));
	KT1_CHECK(restored == defaults && !started);
	Writer correct;
	Save(correct, published, true, {7, 3});
	Reader valid(correct.Bytes());
	KT1_CHECK(LoadChecked(valid, restored, started, hide, published, true));
	KT1_CHECK(restored == published && started && (hide == Units{7, 3}));
	for (size_t cut = 1; cut < correct.Bytes().size(); ++cut) {
		const std::string part = correct.Bytes().substr(0, cut);
		Reader short_(part);
		Units kept = {1};
		Config other = defaults;
		KT1_CHECK(!LoadChecked(short_, other, started, kept, published, true) && other == defaults && kept == Units{1});
	}
	const std::string more = correct.Bytes() + "x";
	Reader past(more);
	KT1_CHECK(!LoadChecked(past, restored, started, hide, published, true));
	Writer shadow;
	Save(shadow, defaults, false);
	Reader check(shadow.Bytes());
	KT1_CHECK(LoadChecked(check, restored, started, hide, defaults, false));
	KT1_CHECK(restored == defaults && !started);
}
