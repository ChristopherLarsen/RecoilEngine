/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, step S10: the engine as the move tracking walk asks it (Core/Orders/TrackStep.h TrackPort). Private to
// the track adapter (KT1OrdersTrack.cpp). Each question is the engine form of the call ord_orders.lua makes.

#ifndef KT1_RULES_ORDERS_TRACK_PORT_H
#define KT1_RULES_ORDERS_TRACK_PORT_H

#include <span>
#include <vector>

#include "Game/KT1/Core/Move/ReachFlood.h"
#include "Game/KT1/Core/Orders/FootprintProbes.h"
#include "Game/KT1/Core/Orders/TrackStep.h"

class CUnit;

namespace KT1::Orders {

// what the walk reads of a unit, now; false: no such unit
bool ReadTrackFacts(Core::Orders::UnitId unit, Core::Orders::TrackFacts& out);
// the same with its front order already read; nullptr: it has none
void ReadTrackFacts(const CUnit& unit, const Core::Orders::OrderView* front, Core::Orders::TrackFacts& out);

class EngineProbeWorld final : public Core::Orders::ProbeWorld {
public:
	bool Place(Core::Orders::UnitId unit, Core::Orders::UnitPlace& out) override;
	bool GroundOpen(int32_t defID, float x, float z) override;
};

// `facts`: read before the walk, ascending unit id (the Lua's orders change a unit's queue, so they are not read later).
// `write` false (check and recording): the three writes do nothing.
class EngineTrackPort final : public Core::Orders::TrackPort {
public:
	EngineTrackPort(Core::Orders::State& state, const Core::Orders::ProbeParams& probes,
	                std::span<const Core::Orders::TrackFacts> facts, bool write)
		: state(state), probes(probes), facts(facts), write(write) {}

	bool Read(Core::Orders::UnitId unit, Core::Orders::TrackFacts& out) override;
	bool InFactory(const Core::Orders::TrackFacts& f) override;
	bool BoxedIn(const Core::Orders::TrackFacts& f) override;
	bool InsideStructure(const Core::Orders::TrackFacts& f) override;
	std::span<const Core::Orders::AheadUnit> Ahead(Core::Orders::UnitId unit, float x, float z, float radius) override;
	Core::Orders::FillAnswer Fill(Core::Orders::UnitId unit, float gx, float gz, Core::Orders::FillKind kind) override;
	bool FillKnown(Core::Orders::UnitId unit, float gx, float gz, Core::Orders::FillKind kind, Core::Orders::FillAnswer& answer) override;
	Core::Orders::FillAnswer Probe(Core::Orders::UnitId unit, int32_t k, float& x, float& z) override;
	uint8_t Shape(Core::Orders::UnitId unit) override;
	Core::Orders::RouteFacts Route(Core::Orders::UnitId unit) override;
	float GroundHeight(Core::Orders::UnitId unit, float x, float z) override;
	void SetStopPoint(Core::Orders::UnitId unit, float x, float z) override;
	void Give(const Core::Orders::TrackOrder& order) override;
	bool FrontTag(Core::Orders::UnitId unit, uint32_t& tag) override;
	void Failed(Core::Orders::UnitId unit, Core::Orders::FailReason why) override;

private:
	Core::Orders::State& state;         // written only in State::wide
	const Core::Orders::ProbeParams& probes;
	std::span<const Core::Orders::TrackFacts> facts;
	size_t next = 0;                    // the fact after the last one read: the walk mostly ascends
	bool write;
	std::vector<Core::Orders::AheadUnit> ahead;
	std::vector<Core::Orders::UnitId> scratch;
	std::vector<Core::Orders::OrderView> queue;
	std::vector<int32_t> CellsOfLast() const;
	void CheckKnown(Core::Orders::UnitId unit, float gx, float gz);
	Core::Move::ReachRegions regions;   // closed areas filled in this pass (one port per pass)
	std::vector<std::vector<int32_t>> regionCells;   // by region: its cells of State::changes, made at the first unit that needs them
};

} // namespace KT1::Orders

#endif
