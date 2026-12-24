/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: a wreck or prop taken away out of sight stays drawn until its spot is seen (Core/DrawHost/GoneFeatures.h),
// and the zoom and distance rules still hold for it (Core/ViewSettings/ViewCullState.h, FeatureGate).

#include "../KT1Test.h"

#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/DrawHost/GoneFeatures.h"
#include "Game/KT1/Core/ViewSettings/ViewCullState.h"

using namespace KT1::Core;
using DrawHost::FeatureGoing;
using DrawHost::GoneFeatures;
using DrawHost::Lingers;

namespace {

constexpr int STEPS = 30, LATER = 9000;

struct Picture {
	int texture = 0, spot = 0;
	std::unique_ptr<int> slot;     // moved, never copied, as the real one's transforms
};
Picture At(int texture, int spot) { return {texture, spot, std::make_unique<int>(spot)}; }

// the spots drawn, "|" after each texture's batch
std::string Drawn(const GoneFeatures<Picture>& gone, int hidden = -1) {
	std::string out;
	gone.Batches([&](const Picture& p) {
		if (p.spot == hidden) return false;
		out += std::to_string(*p.slot) + " ";
		return true;
	}, [&](int texture) { out += "|" + std::to_string(texture) + " "; });
	return out;
}

} // namespace

KT1_CASE("GONE-LINGERS", "PARITY: a wreck taken away unseen stays drawn; one seen, of the sea bed, hidden or thinned out at the start goes at once") {
	Rate::SetStepsPerSecond(STEPS);
	const FeatureGoing unseen{true, false, false, LATER};
	KT1_CHECK(Lingers(unseen));
	FeatureGoing f = unseen;
	f.seen = true;
	KT1_CHECK(!Lingers(f));
	f = unseen;
	f.madeOnSeaBed = true;
	KT1_CHECK(!Lingers(f));
	f = unseen;
	f.shown = false;
	KT1_CHECK(!Lingers(f));
	// the option for fewer props removes them at step 1, the engine a step later at the latest
	f = unseen;
	for (const int step : {0, 1, 2, STEPS}) {
		f.step = step;
		KT1_CHECK(!Lingers(f));
	}
	f.step = STEPS + 1;
	KT1_CHECK(Lingers(f));
}

KT1_CASE("GONE-LAYER", "PARITY: of the sea bed is what was made where the water stands above the ground") {
	constexpr float WATER = 0.0f;
	KT1_CHECK(DrawHost::OnSeaBed(-0.5f, WATER) && DrawHost::OnSeaBed(-80.0f, WATER));
	KT1_CHECK(!DrawHost::OnSeaBed(WATER, WATER));      // the water does not stand above it
	KT1_CHECK(!DrawHost::OnSeaBed(12.0f, WATER));
	KT1_CHECK(DrawHost::OnSeaBed(12.0f, 20.0f));       // against the water's level, not against 0
}

KT1_CASE("GONE-SWEEP", "it goes when the viewer sees its spot, each once, and its slots are given back") {
	GoneFeatures<Picture> gone;
	KT1_CHECK(gone.Empty());
	for (const int spot : {1, 2, 3, 4}) gone.Keep(At(7, spot));
	std::vector<int> dropped;
	const auto drop = [&](const Picture& p) { dropped.push_back(*p.slot); };
	gone.Sweep([](const Picture&) { return false; }, drop);
	KT1_CHECK(dropped.empty() && Drawn(gone) == "1 2 3 4 |7 ");
	gone.Sweep([](const Picture& p) { return p.spot == 2 || p.spot == 3; }, drop);   // a scout
	KT1_CHECK((dropped == std::vector<int>{2, 3}));
	KT1_CHECK_EQ(Drawn(gone), std::string("1 4 |7 "));
	gone.Sweep([](const Picture&) { return true; }, drop);                           // a full view, or the other side's vision
	KT1_CHECK((dropped == std::vector<int>{2, 3, 1, 4}));
	KT1_CHECK(gone.Empty() && Drawn(gone).empty());
}

KT1_CASE("GONE-BATCH", "one draw for each texture, in any order of arrival; none for a texture with nothing in this pass") {
	GoneFeatures<Picture> gone;
	gone.Keep(At(9, 1));
	gone.Keep(At(4, 2));
	gone.Keep(At(9, 3));
	gone.Keep(At(4, 4));
	gone.Keep(At(6, 5));
	KT1_CHECK_EQ(Drawn(gone), std::string("2 4 |4 5 |6 1 3 |9 "));
	KT1_CHECK_EQ(Drawn(gone, 5), std::string("2 4 |4 1 3 |9 "));
	KT1_CHECK_EQ(Drawn(gone, 4), std::string("2 |4 5 |6 1 3 |9 "));
}

KT1_CASE("GONE-GATE", "a gone feature keeps its kind's last distance, its size class's zoom gate and a wreck's removal zoom") {
	using namespace KT1::Core::View;
	const PropCullConfig c;
	CullState wrecks;
	PropState props;
	wrecks.Init(16);
	props.Init(16);
	std::vector<MaskWrite> out;
	PropFacts rock;
	rock.propClass = "boulder_medium";
	AddProp(props, c, 3, rock, 900.0f, out);
	AddCullable(wrecks, 5, 1500.0f, out);
	AddCullable(wrecks, 6, 2500.0f, out);
	const FeatureGate prop = GateOf(wrecks, props, 3), wreck = GateOf(wrecks, props, 5), big = GateOf(wrecks, props, 6), none = GateOf(wrecks, props, 8);
	RemoveProp(props, 3);
	RemoveCullable(wrecks, 5);
	RemoveCullable(wrecks, 6);

	KT1_CHECK(!GateHides(wrecks, props, prop, 899.0f) && GateHides(wrecks, props, prop, 900.0f));
	props.gone[prop.size] = true;
	KT1_CHECK(GateHides(wrecks, props, prop, 10.0f));
	KT1_CHECK(!GateHides(wrecks, props, wreck, 1e6f));
	StepCull(wrecks, 2000.0f, out);
	KT1_CHECK(GateHides(wrecks, props, wreck, 10.0f) && !GateHides(wrecks, props, big, 10.0f));
	StepCull(wrecks, 1000.0f, out);
	KT1_CHECK(!GateHides(wrecks, props, wreck, 10.0f));
	KT1_CHECK(!GateHides(wrecks, props, none, 1e6f));
}
