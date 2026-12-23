/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SoundManager rules, engine-free: the table, classification, loops, ambience, alerts. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only SOUND-

#include "../KT1Test.h"

#include "Game/KT1/Audio/Manager/CueSelection.h"
#include "Game/KT1/Audio/Manager/VoicePolicy.h"
#include "Game/KT1/Audio/Sounds/Classify.h"
#include "Game/KT1/Audio/Sounds/Policy.h"
#include "Game/KT1/Audio/Sounds/UnitKeys.h"
#include "Game/KT1/Data/Json.h"

using namespace KT1::Audio::Rules;

namespace {

constexpr char TABLE[] = R"({"channels":{"ui":{"engine":"ui","max_voices":8}},"tiers":{"combat":{"budget_per_s":30,"priority":0,"zoom_cut":3500},"ui":{"budget_per_s":0,"priority":60}},
"events":{"fire":{"channel":"ui","los":true,"rate_s":0.2}},"items":{"a":{"length_s":0.4,"tier":"combat"},"b":{}},
"sliders":{"master":{"cvar":"m","default":100},"effects":{"cvar":"e","also":["x"],"default":90},"music":{"cvar":"u","default":100},"voice":{"cvar":"v","default":100}},
"density":{"default":"normal","low":0.5,"normal":1},"palettes":{"default":"human","human":{"prefix":["hum_"]},"grey":{"prefix":["y_"]}},
"families":{"factions":{"A":"human","X":"arachnid"},"classes":{"AA":["defence_aa","defence"],"AIR-BOMB":["air_bomber","mobile_air"],"LAND-TANK":["land_tank","mobile_ground"],"MEX":["eco_mass","eco"]},
"tier_size":{"T1":"s","T3":"l"},"one_band_arch":["eco"],"struct_arch":["defence","eco"]},
"ambience":{"layers":{"wind":{"gain":0.5,"height":[[0,0.5],[3000,1]],"item":"w"},"shore":{"gain":0.4,"height":[[0,1]],"needs":"water","item":"s"},"far":{"gain":0.4,"height":[[0,1]],"driver":"battle","item":"f"}},
"biomes":{"meadow":["wind"]},"common":["shore","far"],"fade_s":1,"length_s":8,"battle_driver":{"cues_per_s_full":150}},
"alerts":{"stale_s":6,"merge_radius_mu":30,"merge_window_s":10,"gap_s":0.15,"severities":["low","high"],"kinds":{"attack":{"event":"alert_attack","severity":"high"},"base_attack":{"event":"alert_base","severity":"high"},"built":{"event":"alert_complete","severity":"low"},"commander_attack":{"event":"alert_commander","severity":"high"},"commander_health":{"event":"","severity":"high"},"commander_lost":{"event":"alert_lost","severity":"high"},"defeat":{"event":"alert_defeat","severity":"high"},"energy_critical":{"event":"alert_energy_low","severity":"high"},"energy_low":{"event":"alert_energy_low","severity":"low"},"experimental":{"event":"alert_experimental","severity":"low"},"mass_critical":{"event":"alert_mass_empty","severity":"high"},"mass_low":{"event":"alert_mass_low","severity":"low"},"norush_end":{"event":"","severity":"low"},"resource":{"event":"alert_resource","severity":"low"},"shot_ready":{"event":"alert_shot_ready","severity":"low"},"storage_full":{"event":"alert_storage_full","severity":"low"},"unit_cap":{"event":"alert_unit_cap","severity":"low"},"unit_lost":{"event":"alert_unit_lost","severity":"low"},"victory":{"event":"alert_victory","severity":"low"}}}})";

SoundData Read() {
	KT1::Data::Node root;
	std::string error;
	KT1::Data::ReadObject(TABLE, root, error);
	return ReadSoundData(root).value_or(SoundData{});
}
UnitFacts Tank(const char* name, const char* code = "") {
	UnitFacts f;
	f.name = name;
	f.ecoCode = code;
	f.speed = 40.0f;
	f.health = 100.0f;
	return f;
}

} // namespace

KT1_CASE("SOUND-TABLE", "the sound table's sections") {
	const auto d = Read();
	KT1_CHECK_EQ(d.channels.at("ui").maxVoices, 8.0f);
	KT1_CHECK(d.tiers.at("combat").zoomCut == 3500.0f && !d.tiers.at("ui").zoomCut);
	KT1_CHECK(d.events.at("fire").los && d.events.at("fire").rate == 0.2f && !d.events.at("fire").unitRate);
	KT1_CHECK_EQ(d.items.at("a").length, 0.4f);
	KT1_CHECK_EQ(d.items.at("b").length, 1.0f);
	KT1_CHECK(d.sliders.size() == 4 && d.sliders[1].id == "effects" && d.sliders[1].also.size() == 1);
	KT1_CHECK(d.defaultDensity == "normal" && d.density.at("low") == 0.5f && d.density.size() == 2);
	KT1_CHECK_EQ(d.alerts.kinds.at("attack").event, "alert_attack");
	KT1::Data::Node root;
	std::string error;
	KT1::Data::ReadObject("{\"channels\":{}}", root, error);
	KT1_CHECK(!ReadSoundData(root));
}

KT1_CASE("SOUND-CLASS", "a unit's faction, family, size and voice") {
	const auto d = Read();
	auto tank = Tank("hum_tank", "T3-LAND-TANK-HVY-X");
	auto c = Classify(d, &tank);
	KT1_CHECK(c.faction == "arachnid" && c.cueFamily == "land_tank" && c.cueSize == "l" && c.variant == "big" && c.voiceKind == "land" && !c.coarse);
	auto mex = Tank("y_mex", "T3-MEX-A");
	mex.speed = 0.0f;
	c = Classify(d, &mex);
	KT1_CHECK(c.faction == "human" && c.cueSize == "s" && c.variant == "structure" && c.voiceKind == "structure" && c.family == "structure");
	auto plain = Tank("y_thing");
	plain.health = 2500.0f;
	c = Classify(d, &plain);
	KT1_CHECK(c.faction == "grey" && c.coarse && c.cueFamily == "land_tank" && c.cueSize == "l" && c.voiceKind == "land");
	auto commander = Tank("hum_com");
	commander.command = true;
	c = Classify(d, &commander);
	KT1_CHECK(c.cueFamily == "commander" && c.cueSize == "c" && c.variant == "big");
	c = Classify(d, nullptr);
	KT1_CHECK(c.faction == "human" && c.family == "land" && c.cueFamily.empty());
	KT1_CHECK(SideFaction("Faction Y") == "grey" && SideFaction("Hadean").empty());
}

KT1_CASE("SOUND-WEAPON", "a weapon's sound variant") {
	WeaponFacts w{"Cannon", "", "", 39.0f};
	KT1_CHECK_EQ(WeaponVariant(&w), "light");
	w.damage = 300.0f;
	KT1_CHECK_EQ(WeaponVariant(&w), "heavy");
	w.fxVariant = "guided";
	KT1_CHECK_EQ(WeaponVariant(&w), "missile");
	w.fxClass = "rail";
	KT1_CHECK_EQ(WeaponVariant(&w), "rail");
	KT1_CHECK_EQ(WeaponVariant(nullptr), "medium");
	const WeaponFacts laser{"LaserCannon", "", "", 1.0f};
	KT1_CHECK_EQ(WeaponVariant(&laser), "missile");
	const auto kind = [](const char* type, const char* cls, const char* variant, float damage) {
		const WeaponFacts f{type, cls, variant, damage};
		return WeaponVariant(&f);
	};
	KT1_CHECK_EQ(kind("Cannon", "flak", "antiair", 20.0f), "flak");
	KT1_CHECK_EQ(kind("Cannon", "aa_flak", "", 20.0f), "flak");
	KT1_CHECK_EQ(kind("AircraftBomb", "", "", 150.0f), "bomb");
	KT1_CHECK_EQ(kind("Cannon", "bmb_he", "", 150.0f), "bomb");
	KT1_CHECK_EQ(kind("Cannon", "art_he", "", 150.0f), "shell");
	KT1_CHECK_EQ(kind("Cannon", "shell", "artillery", 150.0f), "shell");
	KT1_CHECK_EQ(kind("Cannon", "shell", "", 299.0f), "medium");
	KT1_CHECK_EQ(kind("Cannon", "shell", "", 300.0f), "shell");
	KT1_CHECK_EQ(kind("Cannon", "rail", "", 499.0f), "rail");
	KT1_CHECK_EQ(kind("Cannon", "rail", "", 500.0f), "heavy");
	KT1_CHECK_EQ(WeaponSize(&laser), "s");
	KT1_CHECK_EQ(WeaponSize(&w), "l");
	KT1_CHECK_EQ(WeaponSize(nullptr), "");
}

KT1_CASE("SOUND-DEVICE", "four refusals of different sounds lose the device; it is tried again after five seconds") {
	Device d;
	for (int i = 0; i < 6; ++i) KT1_CHECK(!d.Failed("a", 0.0f));
	KT1_CHECK(d.Failed("b", 1.0f) && d.Lost());
	KT1_CHECK(d.Blocked(5.9f) && !d.Blocked(6.1f));
	KT1_CHECK(d.Ok() && !d.Lost() && !d.Ok());
}

KT1_CASE("SOUND-USER-ORDERS", "acknowledge queue edits and player orders, never automatic suborders") {
	KT1_CHECK(UserOrder(0) && UserOrder(16) && UserOrder(32));
	KT1_CHECK(!UserOrder(8) && !UserOrder(8 | 32));
}

KT1_CASE("SOUND-LOOP-BUDGET", "a refused loop backs off without reserving a voice") {
	const auto refused = SchedulePass(1.0f, std::nullopt);
	const auto played = SchedulePass(1.0f, 2.0f);
	KT1_CHECK(refused.next > 1.0f && !refused.Sounding(1.0f));
	KT1_CHECK(played.Sounding(1.0f) && !played.Sounding(played.next));
}

KT1_CASE("SOUND-LOOP-GROUPS", "keep live loop requests across sight changes and prune stopped or destroyed sources") {
	std::map<int, uint8_t> lanes{{3, 1}, {4, 2}, {7, 6}, {9, 0}};
	std::map<int, int> beams{{3, 2}, {4, 1}, {8, 0}};
	const auto groups = LoopGroups(lanes, beams, [](int id) { return id != 4; });
	KT1_CHECK(groups[1] == std::vector<int>{3} && groups[2].empty() && groups[6] == std::vector<int>{7});
	KT1_CHECK(groups[7] == std::vector<int>{3} && beams.size() == 1 && beams.at(3) == 2);
	KT1_CHECK(lanes.size() == 2 && lanes.contains(3) && lanes.contains(7));
}
KT1_CASE("SOUND-LOOPS", "the nearest builders' passes, each after the last") {
	std::map<int, float> state;
	KT1_CHECK(LoopDue(state, {{1, 9}, {2, 1}, {3, 4}}, 10.0f, 2) == (std::vector<int>{2, 3}));
	state[2] = NextPass(10.0f, 2.0f);
	KT1_CHECK_EQ(state[2], 11.9f);
	KT1_CHECK(LoopDue(state, {{1, 9}, {2, 1}}, 11.0f, 2) == std::vector<int>{1});
	KT1_CHECK(!state.contains(3));
	KT1_CHECK_EQ(NextPass(0.0f, 0.1f), 0.5f);
}

KT1_CASE("SOUND-AMBIENCE", "a layer's gain by height, water and battle") {
	const auto d = Read();
	const auto& a = d.ambience;
	KT1_CHECK_EQ(LayerGain(a, a.layers.at("wind"), 1500.0f, false, 0.0f), 0.375f);
	KT1_CHECK_EQ(LayerGain(a, a.layers.at("wind"), 9000.0f, false, 0.0f), 0.5f);
	KT1_CHECK_EQ(LayerGain(a, a.layers.at("shore"), 0.0f, false, 0.0f), 0.0f);
	KT1_CHECK_EQ(LayerGain(a, a.layers.at("far"), 0.0f, false, 75.0f), 0.2f);
	KT1_CHECK_EQ(MapBiome({{"Cinder Reach 0.0.4", "ember"}}, "Cinder Reach"), "ember");
	KT1_CHECK_EQ(MapBiome({{"Cinder Reach 0.0.4", "ember"}}, "Elsewhere"), "neutral");
}

KT1_CASE("SOUND-TEXT", "alerts by their text, captions, buttons, dialogs") {
	KT1_CHECK(AlertOfText("Base under attack") == "base_attack" && AlertOfText("Units under attack") == "attack" && AlertOfText("Hello").empty());
	KT1_CHECK(AlertOfText("Unit lost") == "unit_lost" && AlertOfText("Power low") == "energy_low" && AlertOfText("Material storage full") == "storage_full");
	KT1_CHECK(SeverityOfLevel("caution") == "high" && SeverityOfLevel("").empty());
	KT1_CHECK_EQ(Caption("alert_unit_cap"), "Alert: unit cap.");
	KT1_CHECK_EQ(Caption("ack_select"), "Select.");
	KT1_CHECK(ButtonClass("btn wide") && !ButtonClass("btn hidden") && !ButtonClass("label") && !ButtonClass(""));
	Modals m;
	KT1_CHECK(m.Top("a") == Modals::Change::Open && m.Top("a") == Modals::Change::None && m.Top("b") == Modals::Change::Open);
	KT1_CHECK(m.Top("a") == Modals::Change::Close && m.Top("") == Modals::Change::Close && m.Top("") == Modals::Change::None);
}

KT1_CASE("SOUND-VOICE-TEXT", "cap and material lines get their own kinds, the rest keep theirs") {
	KT1_CHECK(AlertOfText("Unit cap reached") == "unit_cap");
	KT1_CHECK(AlertOfText("Material depleted") == "mass_critical" && AlertOfText("Material low") == "mass_low");
	KT1_CHECK(AlertOfText("Power depleted") == "energy_critical" && AlertOfText("Power low") == "energy_low");
	KT1_CHECK(AlertOfText("Base under attack") == "base_attack" && AlertOfText("Units under attack") == "attack");
	KT1_CHECK(AlertOfText("Material storage full") == "storage_full" && AlertOfText("Commander under attack") == "commander_attack");
}

KT1_CASE("SOUND-READY-EDGE", "23-034: a disabled command can become ready again even when energy never dropped") {
	KT1::Audio::VoiceThrottle t(1.05f, 60.5f);
	KT1_CHECK(!t.Shot(1, false, 0));
	KT1_CHECK(t.Shot(1, true, 1));
	KT1_CHECK(!t.Shot(1, false, 1.25f) && !t.Shot(1, true, 1.5f));
	KT1_CHECK(t.Shot(2, true, 1.5f));
	KT1_CHECK(!t.Shot(1, true, 3));
	KT1_CHECK(!t.Shot(1, false, 4) && t.Shot(1, true, 5));
}

KT1_CASE("SOUND-VOICE-LOCK", "a line is locked per army and kind for its gap") {
	KT1::Audio::VoiceThrottle t(1.05f, 60.5f);
	KT1_CHECK(t.Lock(1, "commander_attack", 0.0f) && !t.Lock(1, "commander_attack", 10.0f) && t.Lock(1, "commander_attack", 16.0f));
	KT1_CHECK(t.Lock(2, "commander_attack", 10.0f));   // the other army is unaffected
	KT1_CHECK(t.Lock(1, "unit_cap", 0.0f) && !t.Lock(1, "unit_cap", 10.0f) && t.Lock(1, "unit_cap", 11.0f));
	KT1_CHECK(t.Lock(1, "staging", 0.0f) && !t.Lock(1, "staging", 5.0f) && t.Lock(1, "staging", 5.3f));
	KT1_CHECK(t.Lock(1, "experimental", 0.0f) && !t.Lock(1, "experimental", 5.0f) && t.Lock(1, "experimental", 6.0f));
	KT1_CHECK(t.Lock(1, "transport_full", 0.0f) && !t.Lock(1, "transport_full", 0.5f) && t.Lock(1, "transport_full", 1.1f));
	KT1_CHECK(t.Lock(1, "nuke", 0.0f) && !t.Lock(1, "nuke", 0.5f) && t.Lock(1, "nuke", 1.1f));
	KT1_CHECK(t.Lock(1, "shot_ready", 0.0f) && !t.Lock(1, "shot_ready", 0.5f) && t.Lock(1, "shot_ready", 1.1f));
	KT1_CHECK(t.Lock(1, "overcharge", 0.0f) && !t.Lock(1, "overcharge", 0.5f) && t.Lock(1, "overcharge", 1.1f));
	KT1_CHECK(t.Lock(1, "attack", 0.0f) && t.Lock(1, "attack", 0.0f));   // no gap: every time
}

KT1_CASE("SOUND-VOICE-CUE", "the new alert rows reach their cue names through the faction ladder") {
	const KT1::Audio::CueMap cues{{"uef.alert.unit_cap", {"uef_unit_cap"}}, {"human.alert.material_low", {"human_mass_low"}},
		{"shared.alert.experimental_unit_sighted", {"shared_experimental"}}, {"shared.alert.shot_ready", {"shared_shot_ready"}}};
	KT1::Audio::CueQuery q;
	q.classification.family = "alert";
	q.faction = "uef";
	q.event = "alert_unit_cap";
	const auto cap = KT1::Audio::SelectMappedCue(cues, {}, q, {});
	KT1_CHECK(cap && cap->item == "uef_unit_cap" && cap->key == "uef.alert.unit_cap");
	q.event = "alert_mass_low";
	const auto mass = KT1::Audio::SelectMappedCue(cues, {}, q, {});
	KT1_CHECK(mass && mass->item == "human_mass_low" && mass->key == "human.alert.material_low");
	q.event = "alert_experimental";
	const auto experimental = KT1::Audio::SelectMappedCue(cues, {}, q, {});
	KT1_CHECK(experimental && experimental->item == "shared_experimental");
	q.event = "alert_shot_ready";
	const auto shot = KT1::Audio::SelectMappedCue(cues, {}, q, {});
	KT1_CHECK(shot && shot->item == "shared_shot_ready");
}

KT1_CASE("SOUND-EXPERIMENTAL-SIGHTED", "the experimental alert uses the faction's experimental_unit_sighted line") {
	const KT1::Audio::CueMap cues{{"human.alert.experimental_unit_sighted", {"human_experimental"}}};   // the key in sound_events.json
	KT1::Audio::CueQuery q;
	q.classification.family = "alert";
	q.faction = "human";
	q.event = "alert_experimental";
	const auto line = KT1::Audio::SelectMappedCue(cues, {}, q, {});
	KT1_CHECK(line && line->item == "human_experimental" && line->key == "human.alert.experimental_unit_sighted");
}

KT1_CASE("SOUND-SONAR-PING", "12-053 the sonar ping resolves to the faction's intel_sonar ping, small size") {
	const KT1::Audio::CueMap cues{{"human.intel_sonar.ping.s", {"human_intel_sonar_ping"}}};
	KT1::Audio::CueQuery q;
	q.faction = "human";
	q.event = "sonar_ping";
	const auto ping = KT1::Audio::SelectMappedCue(cues, {}, q, {});
	KT1_CHECK(ping && ping->item == "human_intel_sonar_ping" && ping->key == "human.intel_sonar.ping.s");
}

KT1_CASE("SOUND-SLIDER-START", "DS-000190: a volume is the player's choice, else the engine setting, else the slider's default") {
	KT1_CHECK(SliderVolume(70.0f, 100, 100.0f) == 70.0f && SliderVolume(0.0f, 100, 100.0f) == 0.0f);
	KT1_CHECK(SliderVolume(std::nullopt, 0, 100.0f) == 0.0f);      // a muted test run stays muted
	KT1_CHECK(SliderVolume(std::nullopt, 100, 90.0f) == 100.0f);
	KT1_CHECK(SliderVolume(std::nullopt, -1, 100.0f) == 100.0f && SliderVolume(std::nullopt, 150, 90.0f) == 90.0f);
}

KT1_CASE("SOUND-VOICE-KINDS", "every requested alert kind has its row") {
	const auto d = Read();
	KT1_CHECK(d.alerts.kinds.size() == 19);
	KT1_CHECK_EQ(d.alerts.kinds.at("unit_cap").event, "alert_unit_cap");
	KT1_CHECK_EQ(d.alerts.kinds.at("mass_low").event, "alert_mass_low");
	KT1_CHECK_EQ(d.alerts.kinds.at("mass_critical").event, "alert_mass_empty");
	KT1_CHECK_EQ(d.alerts.kinds.at("experimental").event, "alert_experimental");
	KT1_CHECK_EQ(d.alerts.kinds.at("shot_ready").event, "alert_shot_ready");
	KT1_CHECK_EQ(d.alerts.kinds.at("energy_critical").event, "alert_energy_low");
	KT1_CHECK(d.alerts.kinds.at("commander_health").event.empty() && d.alerts.kinds.at("norush_end").event.empty());
}

KT1_CASE("SOUND-UNIT-KEYS", "a unit's sound keys come from the table by code, else from its kind") {
	KT1::Data::Node root;
	std::string error;
	KT1_CHECK(KT1::Data::ReadObject(R"({"shot_gap_s":1,"unit_keys":[{"keys":["killed","start_sub"],"units":["S-1","S-2"]},{"keys":["destroyed"],"units":["L-1"]},{"units":["X"]}]})", root, error));
	const auto keys = ReadUnitKeys(root);
	KT1_CHECK_EQ(keys.size(), size_t(3));
	KT1_CHECK(keys.at("S-2").contains("start_sub") && keys.at("S-2").contains("killed") && keys.at("L-1").size() == 1);
	KT1::Data::Node bare;
	KT1_CHECK(KT1::Data::ReadObject(R"({"shot_gap_s":1})", bare, error) && ReadUnitKeys(bare).empty());
	auto f = Tank("hover");
	KT1_CHECK(DefaultUnitKeys(f) == UnitKeys{"destroyed"});
	f.hover = true;
	KT1_CHECK((DefaultUnitKeys(f) == UnitKeys{"destroyed", "killed_hover"}));
	f.naval = true;
	KT1_CHECK(DefaultUnitKeys(f) == UnitKeys{"killed"});
	f.building = true;
	KT1_CHECK((DefaultUnitKeys(f) == UnitKeys{"destroyed", "explosion"}));
}

KT1_CASE("SOUND-MOVE-LAYER", "DS-000269: the layer's own move sound in place of the plain one, the plain one without it") {
	const UnitKeys sub{"killed", "start_sub", "stop_sub", "loop_sub"};
	KT1_CHECK_EQ(MoveEvent(sub, "start", "sub"), std::string("move_start_sub"));
	KT1_CHECK_EQ(MoveEvent(sub, "stop", "sub"), std::string("move_stop_sub"));
	KT1_CHECK_EQ(MoveEvent(sub, "loop", "sub"), std::string("move_loop_sub"));
	KT1_CHECK_EQ(MoveEvent(sub, "start", "water"), std::string("move_start"));
	const UnitKeys hover{"destroyed", "loop_water", "loop_land"};
	KT1_CHECK_EQ(MoveEvent(hover, "start", "water"), std::string("move_start"));
	KT1_CHECK_EQ(MoveEvent(hover, "loop", "water"), std::string("move_loop_water"));
	KT1_CHECK_EQ(MoveEvent(hover, "loop", "seabed"), std::string("move_loop_water"));
	KT1_CHECK_EQ(MoveEvent(hover, "loop", "land"), std::string("move_loop_land"));
	KT1_CHECK_EQ(MoveEvent({}, "loop", {}), std::string("move_loop"));
}

KT1_CASE("SOUND-DEATH-MOMENTS", "DS-000270: one killed sound by layer, only the moments the unit has, none twice") {
	const UnitKeys hover{"killed_hover", "destroyed"};
	auto s = DeathSoundsOf(hover, {"water"});
	KT1_CHECK(s.killed == "death_killed_hover" && !s.explosion && !s.destroyed);
	s = DeathSoundsOf(hover, {"land"});
	KT1_CHECK(s.killed.empty() && !s.explosion && s.destroyed);
	const UnitKeys ship{"killed"};                       // on or under water: the plain one
	for (const char* layer: {"water", "sub"}) {
		s = DeathSoundsOf(ship, {layer});
		KT1_CHECK(s.killed == "death_killed" && !s.explosion && !s.destroyed);
	}
	const UnitKeys walker{"killed", "killed_land"};      // the ship that walks
	KT1_CHECK_EQ(DeathSoundsOf(walker, {"land"}).killed, std::string("death_killed_land"));
	KT1_CHECK_EQ(DeathSoundsOf(walker, {"water"}).killed, std::string("death_killed"));
	const UnitKeys tank{"destroyed"};
	s = DeathSoundsOf(tank, {"seabed"});
	KT1_CHECK(s.killed.empty() && s.destroyed);
	const UnitKeys plant{"explosion", "destroyed"};
	s = DeathSoundsOf(plant, {{}, true});
	KT1_CHECK(s.killed.empty() && s.explosion && s.destroyed);
	KT1_CHECK(!DeathSoundsOf(plant, {"land"}).explosion);   // structures only
	const UnitKeys plane{"killed", "destroyed"};
	s = DeathSoundsOf(plane, {{}, false, false});
	KT1_CHECK(s.killed == "death_killed" && s.destroyed);
	s = DeathSoundsOf(plane, {{}, false, true});         // down in the water
	KT1_CHECK(s.killed == "death_killed" && !s.destroyed);
	KT1_CHECK(DeathSoundsOf({"killed", "destroyed_sunk"}, {"water"}).destroyed);
	s = DeathSoundsOf({}, {"water"});
	KT1_CHECK(s.killed.empty() && !s.explosion && !s.destroyed);
}

KT1_CASE("SOUND-MOMENT-CUES", "the death moments and layer moves find the family's rows, a row of their own first") {
	const KT1::Audio::CueMap cues{{"human.land_tank.death.s", {"boom"}}, {"human.sub.engine_start.s", {"plain"}}, {"human.sub.fly_loop.s", {"hum"}},
		{"human.sub.move_stop_sub.s", {"own"}}, {"human.sub.engine_stop.s", {"halt"}}};
	const auto pick = [&](const char* event, const char* family) {
		KT1::Audio::CueQuery query{event, {family, "s", {}}, "human", {}, {}, {}};
		const auto cue = KT1::Audio::SelectMappedCue(cues, {}, query, [](size_t) { return std::optional<size_t>(0); });
		return cue && cue->item ? *cue->item : std::string();
	};
	for (const char* event: {"death", "death_killed", "death_killed_hover", "death_killed_land", "death_destroyed"})
		KT1_CHECK_EQ(pick(event, "land_tank"), std::string("boom"));
	KT1_CHECK_EQ(pick("death_explosion", "land_tank"), std::string());
	KT1_CHECK_EQ(pick("move_start_sub", "sub"), std::string("plain"));
	KT1_CHECK_EQ(pick("move_loop_sub", "sub"), std::string("hum"));
	KT1_CHECK_EQ(pick("move_stop_sub", "sub"), std::string("own"));
}

KT1_CASE("SOUND-WEAPON-CUES", "every kind of weapon reaches its own fire, impact and barrel sounds") {
	KT1::Audio::CueMap cues;
	for (const char* kind: {"light", "medium", "heavy", "shell", "flak", "bomb", "rail", "missile", "beam", "torpedo"}) {
		cues[std::string("human.land_tank.fire_") + kind + ".s"] = {std::string("fire_") + kind};
		if (std::string(kind) == "rail") continue;
		cues[std::string("human.impact.impact_") + kind + ".s"] = {std::string("small_") + kind};
		cues[std::string("human.impact.impact_") + kind + ".l"] = {std::string("big_") + kind};
	}
	cues["human.land_tank.barrel_start_medium.s"] = {"spin"};
	cues["human.land_tank.turret_turn.s"] = {"turn"};
	cues["human.land_tank.active_loop.s"] = {"works"};
	cues["human.eco_mass.operate_loop.s"] = {"older"};
	const auto pick = [&](const char* event, const char* variant, std::optional<std::string_view> size = {}, const char* family = "land_tank") {
		KT1::Audio::CueQuery query{event, {family, "s", {}}, "human", variant, {}, {}, size};
		const auto cue = KT1::Audio::SelectMappedCue(cues, {}, query, [](size_t) { return std::optional<size_t>(0); });
		return cue && cue->item ? *cue->item : std::string();
	};
	for (const char* kind: {"light", "heavy", "shell", "flak", "bomb", "rail"}) KT1_CHECK_EQ(pick("fire", kind), std::string("fire_") + kind);
	KT1_CHECK_EQ(pick("impact", "flak", "s"), std::string("small_flak"));
	KT1_CHECK_EQ(pick("impact", "shell", "l"), std::string("big_shell"));
	KT1_CHECK_EQ(pick("impact", "bomb", "s"), std::string("small_bomb"));
	KT1_CHECK_EQ(pick("impact", "rail", "s"), std::string("small_medium"));
	KT1_CHECK_EQ(pick("impact", "missile", "s"), std::string("small_missile"));
	KT1_CHECK_EQ(pick("impact", "missile"), std::string("big_missile"));
	KT1_CHECK_EQ(pick("impact_unit", "shell", "l"), std::string());      // the plain impact is already sounding
	KT1_CHECK_EQ(pick("impact_water", "shell", "l"), std::string());
	KT1_CHECK_EQ(pick("barrel_start", "heavy"), std::string("spin"));
	KT1_CHECK_EQ(pick("barrel_loop", "heavy"), std::string("turn"));
	KT1_CHECK_EQ(pick("barrel_stop", "heavy"), std::string());           // never a shot
	KT1_CHECK_EQ(pick("active_loop", ""), std::string("works"));
	KT1_CHECK_EQ(pick("active_loop", "", {}, "eco_mass"), std::string("older"));
	cues["human.impact.impact_water"] = {"splash"};
	cues["human.impact.impact_water_shell.l"] = {"big splash"};
	KT1_CHECK_EQ(pick("impact_water", "shell", "l"), std::string("big splash"));
}

KT1_CASE("SOUND-WORLD-BLAST", "an explosion without a family sound takes the world's by size; a strategic blast has its own") {
	KT1::Audio::CueMap cues{{"human.land_tank.death_explosion.s", {"own"}}, {"human.world.nuke", {"nuke"}}};
	for (const char* size: {"small", "medium", "large", "huge"}) cues[std::string("human.world.explosion_") + size] = {size};
	const auto pick = [&](const char* event, std::optional<std::string_view> family, std::optional<std::string_view> size, const char* variant) {
		KT1::Audio::CueQuery query{event, {family, size, {}}, "human", variant, {}, {}, {}};
		const auto cue = KT1::Audio::SelectMappedCue(cues, {}, query, [](size_t) { return std::optional<size_t>(0); });
		return cue && cue->item ? *cue->item : std::string();
	};
	KT1_CHECK_EQ(pick("death_explosion", "land_tank", "s", "small"), std::string("own"));
	KT1_CHECK_EQ(pick("death_explosion", "air_bomber", "s", "small"), std::string("small"));
	KT1_CHECK_EQ(pick("death_explosion", "air_bomber", "l", "big"), std::string("large"));
	KT1_CHECK_EQ(pick("death_explosion", "eco_mass", "s", "structure"), std::string("medium"));
	KT1_CHECK_EQ(pick("death_explosion", "eco_mass", "l", "structure"), std::string("huge"));
	KT1_CHECK_EQ(pick("death_explosion", "commander", "c", "big"), std::string("huge"));
	KT1_CHECK_EQ(pick("death_explosion", {}, {}, "big"), std::string("large"));   // a tactical missile, at a point
	KT1_CHECK_EQ(pick("nuke_blast", {}, {}, "structure"), std::string("nuke"));
	KT1_CHECK_EQ(pick("death", "air_bomber", "s", "small"), std::string());
}

KT1_CASE("SOUND-FRONT-CLICK", "a front-end control clicks with its own sound, the rest with the plain one") {
	KT1_CHECK_EQ(FrontClick("sk-mrow on", "sk-map3"), std::string("ui_map_pick"));
	KT1_CHECK_EQ(FrontClick("sk-mrow dim", ""), std::string());
	KT1_CHECK_EQ(FrontClick("th-tab", "sk-tab-AI"), std::string("ui_tab"));
	KT1_CHECK_EQ(FrontClick("th-chip on", ""), std::string("ui_option_change"));
	KT1_CHECK_EQ(FrontClick("th-btn primary", "sk-start"), std::string("ui_start_game"));
	KT1_CHECK_EQ(FrontClick("th-btn disabled", "sk-start"), std::string("ui_click"));
	KT1_CHECK_EQ(FrontClick("th-btn", "sk-back"), std::string("ui_click"));
	KT1_CHECK_EQ(FrontClick("fe-note", ""), std::string());
}
