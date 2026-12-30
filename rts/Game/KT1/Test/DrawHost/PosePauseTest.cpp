/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: which pieces may stand still in the picture, and when (Core/DrawHost/PosePause.h)

#include "../KT1Test.h"

#include <cmath>
#include <initializer_list>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/DrawHost/PosePause.h"

namespace PP = KT1::Core::DrawHost::PosePause;

KT1_CASE("DRAWHOST-POSE-NAMES", "only pieces that show movement may stand still, no turret, gun, arm or door") {
	for (const char* n: {"leg1", "leg2_x", "knee4", "foot_left", "l_front_shin", "r_rear_hip", "wheel12", "track2", "rotor3", "prop",
		"starboard_propeller", "wing_l", "port_hindwing", "flaperon1_r", "spin1", "lamp2", "jet1", "sole3", "hock1"})
		KT1_CHECK(PP::PictureOnly(n));
	// what the match uses, or what tells the player what a unit does
	for (const char* n: {"base", "turret1", "turret_pitch_1", "barrel1", "muzzle1_2", "gun1_1", "arm_yaw", "arm_fore_l", "nano", "nano1",
		"door1", "bay_door_l", "lid1", "gear1", "gear_nose", "dep1", "act1", "upg1", "landing", "wrist", "lift", "pad1", "radar", "torso_aim",
		"wake", "front_right_wake", "socket_wingtip_l", "socket_exhaust_l", "socket_arm_left", "legacy", "winglet", "l_fore_wing_socket", "leg_arm", ""})
		KT1_CHECK(!PP::PictureOnly(n));
}

namespace {

struct ModelPiece {
	std::string_view name;
	bool drawn = true;
	std::vector<ModelPiece*> children{};
	ModelPiece* parent = nullptr;
	bool HasGeometryData() const { return drawn; }
};
void Hang(ModelPiece& below, ModelPiece& on) { on.children.push_back(&below); below.parent = &on; }

// places in a plane: a turn, then a shift
struct Place {
	float c = 1.0f, s = 0.0f, x = 0.0f, y = 0.0f;
	Place operator*(const Place& b) const { return {c * b.c - s * b.s, s * b.c + c * b.s, x + c * b.x - s * b.y, y + s * b.x + c * b.y}; }
};
Place Turn(float angle, float x, float y) { return {std::cos(angle), std::sin(angle), x, y}; }
bool Near(const Place& a, const Place& b) {
	return std::abs(a.c - b.c) < 1e-3f && std::abs(a.s - b.s) < 1e-3f && std::abs(a.x - b.x) < 1e-3f && std::abs(a.y - b.y) < 1e-3f;
}

struct UnitPiece {
	int number = 0;
	bool may = false;
	const UnitPiece* parent = nullptr;
	Place own{};
	mutable PP::Rest<Place> rest{};
	bool MayStand() const { return may; }
	const Place& OwnPlace() const { return own; }
	PP::Rest<Place>& GetRest() const { return rest; }
	int Number() const { return number; }
	Place InModel() const { return parent == nullptr ? own : parent->InModel() * own; }
};

} // namespace

KT1_CASE("DRAWHOST-POSE-MODEL", "a piece rests only when all it carries may rest; what is part of a leg rests with the leg") {
	ModelPiece base{"base"}, chassis{"leg_chassis"}, hip{"l_front_hip"}, fold{"l_front_fold"}, shin{"l_front_shin"}, mark{"socket_1", false},
		arm{"arm_yaw"}, lamp{"lamp1"}, lid{"lid_fold"}, spin{"spin1"}, shield{"shield"}, carriage{"hip_carriage"}, deep{"node", false}, torso{"torso"};
	Hang(chassis, base); Hang(hip, chassis); Hang(fold, hip); Hang(shin, fold); Hang(mark, shin); Hang(arm, chassis); Hang(lamp, arm);
	Hang(lid, base); Hang(spin, base); Hang(shield, spin); Hang(carriage, base); Hang(deep, carriage); Hang(torso, deep);
	for (const ModelPiece* p : {&hip, &fold, &shin, &mark, &lamp}) KT1_CHECK(PP::MayRest(*p));
	for (const ModelPiece* p : {&base, &chassis, &arm, &lid, &spin, &shield, &carriage, &deep, &torso}) KT1_CHECK(!PP::MayRest(*p));
	ModelPiece root{"leg1"};
	KT1_CHECK(!PP::MayRest(root));   // the root is the unit
}

KT1_CASE("DRAWHOST-POSE-REST", "a resting piece moves with what it stands on, and resting pieces of one leg stay together") {
	UnitPiece base, turret, hip, shin;
	turret.number = 1; hip.number = 2; shin.number = 3;
	turret.parent = &base; hip.parent = &turret; shin.parent = &hip;
	hip.may = shin.may = true;
	turret.own = Turn(0.5f, 3.0f, 4.0f); hip.own = Turn(0.25f, 1.0f, 0.0f); shin.own = Turn(-0.75f, 0.0f, 2.0f);
	PP::ComeToRest(hip);
	PP::ComeToRest(shin);
	KT1_CHECK(hip.rest.stood && shin.rest.stood);
	KT1_CHECK_EQ(hip.rest.on, 1);
	KT1_CHECK_EQ(shin.rest.on, 1);
	KT1_CHECK(Near(turret.InModel() * hip.rest.place, hip.InModel()) && Near(turret.InModel() * shin.rest.place, shin.InModel()));   // no jump
	const Place hipRest = hip.InModel(), shinRest = shin.InModel(), before = turret.InModel();
	hip.own = Turn(1.0f, 5.0f, 5.0f);      // the match goes on moving the leg: not seen
	shin.own = Turn(2.0f, 1.0f, 1.0f);
	KT1_CHECK(Near(before * shin.rest.place, shinRest));
	turret.own = Turn(1.5f, 3.0f, 4.0f);   // the turret turns by 1: both turn with it, about its own middle
	const Place turned = Turn(1.0f, 0.0f, 0.0f), back{1.0f, 0.0f, -3.0f, -4.0f}, to{1.0f, 0.0f, 3.0f, 4.0f};
	KT1_CHECK(Near(turret.InModel() * hip.rest.place, to * turned * back * hipRest));
	KT1_CHECK(Near(turret.InModel() * shin.rest.place, to * turned * back * shinRest));
	shin.rest.stood = false;               // comes to rest again, later than the hip: stands on the hip as the hip is shown
	PP::ComeToRest(shin);
	KT1_CHECK(Near(shin.rest.place, hip.rest.place * shin.own));
}

KT1_CASE("DRAWHOST-POSE-SIZE", "a unit's size on screen falls with distance and grows with its size") {
	// a ball as far away that the view is 100 high there: it is tall by its share of the view
	KT1_CHECK(std::abs(PP::PixelsTall(5.0f, 50.0f, 1000.0f, 1.0f) - 100.0f) < 0.01f);
	KT1_CHECK(std::abs(PP::PixelsTall(5.0f, 100.0f, 1000.0f, 1.0f) - 50.0f) < 0.01f);   // half at twice the distance
	KT1_CHECK(std::abs(PP::PixelsTall(20.0f, 100.0f, 1000.0f, 1.0f) - 200.0f) < 0.01f);   // a giant stays large four times longer
	KT1_CHECK(PP::PixelsTall(5.0f, 0.0f, 1000.0f, 1.0f) >= 1000.0f);   // the camera inside it
	KT1_CHECK(PP::PixelsTall(0.0f, 0.0f, 1000.0f, 1.0f) >= 1000.0f);   // no size known: never still
}

KT1_CASE("DRAWHOST-POSE-LIMIT", "a unit stands still below the limit and moves again a little above it") {
	KT1_CHECK(!PP::Still(1.0f, 0.0f, false));   // no limit: never
	KT1_CHECK(!PP::Still(1.0f, 0.0f, true));
	KT1_CHECK(PP::Still(19.0f, 20.0f, false));
	KT1_CHECK(!PP::Still(20.0f, 20.0f, false));
	KT1_CHECK(PP::Still(21.0f, 20.0f, true));    // still already: stays so close to the limit
	KT1_CHECK(!PP::Still(24.0f, 20.0f, true));
}
