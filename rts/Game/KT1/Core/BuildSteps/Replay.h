/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the walk's trace (LUA-FREE H02, docs/engine/LUA-FREE-REPLAY.md). One input column, "log", of rows
// in the order things happened, each starting with its Row kind:
//   Init       once: the sizes, the values, the def facts and command ids
//   Input      one change from outside (Walk::Apply)
//   Step, Grant, AllowCommand, AllowCreation     one call into the walk, before it is made
//   Read       one World read: which, its argument, the answer
//   Return     one World write came back: which and what it was given (Create: then the new id). Changes and calls made
//              during the write (the Lua call-ins it raises) are the rows before it
// The adapter records through Recorder, which wraps its World; Replayer is the World that answers from the rows, so a
// replay feeds Core what the engine fed it. The columns are what the walk notes (World::Note); a replayed walk that
// writes anything else than the recorded one did fails the replay. No engine include.

#pragma once

#include <deque>
#include <functional>
#include <span>
#include <vector>

#include "Game/KT1/Core/BuildSteps/Walk.h"
#include "Game/KT1/Core/Trace/TraceFile.h"

namespace KT1::Core::BuildSteps {

enum class Row : uint8_t { Init, Input, Step, Grant, AllowCommand, AllowCreation, Read, Return };
enum class Read : uint8_t { Unit, Where, Building, Paused, Queued, HasOrders, GuardsOf, Order, Feature, Stored, Storage,
	TeamValue, Near, CargoOf, Allied, MayCreate, BuildFactors, ShieldOf, FuelOf, HelpsUpgrade };
enum class Write : uint8_t { Health, Build, MaxHealth, Capture, Destroy, Create, DestroyFeature, SetFeature, Request,
	Gain, ReclaimOrder, UnitValue, TeamValue, RepairShield, Refuel };

void PutInit(Trace::Bytes& bytes, int32_t maxUnits, int32_t teams, const Values& values, std::span<const DefFacts> defs,
	CommandIds commands);
void PutInput(Trace::Bytes& bytes, const Input& in);
void PutStep(Trace::Bytes& bytes, int32_t now);
void PutGrant(Trace::Bytes& bytes, uint32_t tag, float share, int32_t now);
void PutCommand(Trace::Bytes& bytes, const CommandAsk& ask);
void PutCreation(Trace::Bytes& bytes, const CreationAsk& ask);
bool GetInput(Trace::ByteReader& bytes, Input& in);      // after the row kind

// the World the adapter records through: every read's answer and every write's return becomes a row
class Recorder: public World {
public:
	using Sink = std::function<void(std::span<const uint8_t>)>;
	Recorder(World& inner, Sink sink): inner(inner), sink(std::move(sink)) {}

	ShieldWork ShieldOf(UnitId unit) override;
	void RepairShield(UnitId unit, float amount) override;
	FuelWork FuelOf(UnitId unit) override;
	bool HelpsUpgrade(UnitId builder, UnitId target) override;
	void Refuel(UnitId unit, float seconds) override;
	Amounts BuildFactors(UnitId unit) override;
	UnitFacts Unit(UnitId unit) override;
	CaptureCargo CargoOf(UnitId unit) override;
	bool Allied(int32_t team, int32_t other) override;
	bool MayCreate(int32_t def, int32_t team) override;
	Place Where(UnitId unit) override;
	UnitId Building(UnitId unit) override;
	bool Paused(UnitId unit) override;
	bool Queued(UnitId factory) override;
	bool HasOrders(UnitId unit) override;
	Guards GuardsOf(UnitId unit) override;
	CommandFacts Order(UnitId unit) override;
	FeatureFacts Feature(int32_t feature) override;
	Amounts Stored(int32_t team) override;
	Amounts Storage(int32_t team) override;
	float TeamValue(int32_t team, Param param) override;
	void Near(const Core::Placement::Rect& rect, std::vector<NearUnit>& out) override;

	void SetHealth(UnitId unit, float health) override;
	void SetBuild(UnitId unit, float health, float progress) override;
	void SetMaxHealth(UnitId unit, float health) override;
	void SetCapture(UnitId unit, float progress) override;
	void Destroy(UnitId unit) override;
	void ReclaimCue(UnitId b, int32_t target, bool feature) override { inner.ReclaimCue(b, target, feature); }
	void DestroyReclaimed(UnitId unit) override;
	UnitId Create(int32_t def, const Place& place, int32_t facing, int32_t team) override;
	void DestroyFeature(int32_t feature) override;
	void SetFeature(int32_t feature, Amounts left, float progress, Amounts maxima) override;
	void Request(int32_t team, Amounts amount, UnitId unit, uint32_t tag) override;
	void Gain(int32_t team, Amounts amount) override;
	void ReclaimOrder(UnitId builder, int32_t feature) override;
	void EndCapture(UnitId captor, UnitId target) override { inner.EndCapture(captor, target); }
	void UnitValue(UnitId unit, Param param, float value) override;
	void SetTeamValue(int32_t team, Param param, float value, bool allied) override;
	void Rolled(const RollLine& line) override { inner.Rolled(line); }
	void Note(Column column, int32_t id, int32_t index, float value) override { inner.Note(column, id, index, value); }

private:
	template<class T> T Answer(Read which, int32_t argument, T answer);
	template<class... A> void Returned(Write which, A... args);
	void Send();

	World& inner;
	Sink sink;
	Trace::Bytes bytes;
};

// a computed column value
struct Noted {
	Column column;
	int32_t id;
	int32_t index;
	float value;
};

// replays the rows into a walk of its own
class Replayer: public World {
public:
	void Add(std::span<const uint8_t> row) { rows.emplace_back(row.begin(), row.end()); }
	void Run();                                        // every row given
	std::vector<Noted>& Computed() { return computed; }
	bool Failed() const { return failed; }             // the walk asked what the trace does not hold next
	const Walk& Replayed() const { return walk; }

	ShieldWork ShieldOf(UnitId unit) override;
	void RepairShield(UnitId unit, float amount) override;
	FuelWork FuelOf(UnitId unit) override;
	bool HelpsUpgrade(UnitId builder, UnitId target) override;
	void Refuel(UnitId unit, float seconds) override;
	Amounts BuildFactors(UnitId unit) override;
	UnitFacts Unit(UnitId unit) override;
	CaptureCargo CargoOf(UnitId unit) override;
	bool Allied(int32_t team, int32_t other) override;
	bool MayCreate(int32_t def, int32_t team) override;
	Place Where(UnitId unit) override;
	UnitId Building(UnitId unit) override;
	bool Paused(UnitId unit) override;
	bool Queued(UnitId factory) override;
	bool HasOrders(UnitId unit) override;
	Guards GuardsOf(UnitId unit) override;
	CommandFacts Order(UnitId unit) override;
	FeatureFacts Feature(int32_t feature) override;
	Amounts Stored(int32_t team) override;
	Amounts Storage(int32_t team) override;
	float TeamValue(int32_t team, Param param) override;
	void Near(const Core::Placement::Rect& rect, std::vector<NearUnit>& out) override;

	void SetHealth(UnitId unit, float health) override;
	void SetBuild(UnitId unit, float health, float progress) override;
	void SetMaxHealth(UnitId unit, float health) override;
	void SetCapture(UnitId unit, float progress) override;
	void Destroy(UnitId unit) override;
	UnitId Create(int32_t def, const Place& place, int32_t facing, int32_t team) override;
	void DestroyFeature(int32_t feature) override;
	void SetFeature(int32_t feature, Amounts left, float progress, Amounts maxima) override;
	void Request(int32_t team, Amounts amount, UnitId unit, uint32_t tag) override;
	void Gain(int32_t team, Amounts amount) override;
	void ReclaimOrder(UnitId builder, int32_t feature) override;
	void UnitValue(UnitId unit, Param param, float value) override;
	void SetTeamValue(int32_t team, Param param, float value, bool allied) override;
	void Rolled(const RollLine&) override {}
	void Note(Column column, int32_t id, int32_t index, float value) override {
		computed.push_back({column, id, index, value});
	}

private:
	using Bytes = std::vector<uint8_t>;
	bool NextRead(Read which) const;
	bool Pop(Bytes& row);
	void Dispatch(const Bytes& row);
	void Init(Trace::ByteReader& in);
	template<class T> T Answered(Read which, int32_t argument);
	Trace::ByteReader Returned();                      // the rows of the write, then its Return's payload
	// the same, and the write must be the recorded one; the reader is past its arguments
	template<class... A> Trace::ByteReader Written(Write which, A... args);

	Walk walk;
	std::deque<Bytes> rows;
	Bytes last;                                        // the row a returned reader looks into
	std::vector<Noted> computed;
	bool ready = false;
	bool failed = false;
};

} // namespace KT1::Core::BuildSteps
