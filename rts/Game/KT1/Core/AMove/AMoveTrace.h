/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the attack-move in a trace (LUA-FREE H02, S03, S04; Core/Trace/TraceFile.h). While the Lua drives, a
// shadow of this Core runs beside it and writes nothing: every call into Core is one input row "call" holding the call
// and each answer its Port gave, once per question. The first row of a file is "init". The replay runs the same calls
// over the recorded answers, so Core can be changed and replayed without the engine, as long as it asks no new question
// (a question with no answer shows as a "state" row under id -1).
//
// The compared columns are AMoveColumns.h's, per unit: given at the Rows call (after the Lua's unit turn) for every task
// whose row changed or that raised an event, and once for a task that ended (state TASK_ENDED). `state` is the rules
// param amove_state, `due` the earlier of the upkeep and the pick, `focus` the last focus ShowMode gave (none for a dying unit), `events` the
// EventKind numbers of the step's walk.
// No engine include.

#ifndef KT1_CORE_AMOVE_TRACE_H
#define KT1_CORE_AMOVE_TRACE_H

#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "AMoveColumns.h"
#include "AMoveStep.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Trace/TraceReplay.h"

namespace KT1::Core::AMove {

constexpr uint8_t TASK_ENDED = 255;     // DESIGN: the state of the one row an ended task gives

struct TraceInit {
	Params params;
	Orders::PatrolConfig patrol;
	std::vector<Orders::DefFacts> defs;     // by unit def id
	int32_t maxUnits = 0;
	int32_t allyTeams = 0;
};

enum class CallKind : uint8_t { Walk, Start, Cap, Died, Rows, Count };

struct Call {
	CallKind kind = CallKind::Walk;
	Step now = 0;
	UnitId unit = Orders::NO_UNIT;          // Start, Died
	uint32_t tag = 0;                       // Start
	Goal goal;                              // Start
	std::vector<UnitId> changed;            // Walk: the front order changed
	std::vector<UnitId> own;                // Walk: the family holds a step for them
};

void Put(Trace::Bytes& bytes, const TraceInit& init);
bool Get(Trace::ByteReader& bytes, TraceInit& init);
void Put(Trace::Bytes& bytes, const Call& call);
bool Get(Trace::ByteReader& bytes, Call& call);      // leaves the answers that follow

void RunCall(Walker& w, const Call& call);           // Rows: nothing

// one question: the Port function and what tells its calls apart
using Question = std::tuple<uint8_t, int32_t, int32_t, int32_t>;

// asks `inner`, and writes each question's first answer of the call to the row
class RecordPort final : public Port {
public:
	// `defs`: the table inner.Facts() answers from (TraceInit::defs holds its copy)
	RecordPort(Port& inner, std::span<const Orders::DefFacts> defs) : inner(inner), defs(defs) {}

	void Begin(Trace::Bytes& row);              // the answers of the next call follow in `row`

	bool Valid(UnitId unit) override;
	bool Position(UnitId unit, float& x, float& z) override;
	float Height(UnitId unit) override;
	const Orders::DefFacts& Facts(UnitId unit) override;
	int32_t AllyOf(UnitId unit) override;
	bool HoldsFire(UnitId unit) override;
	FrontOrder Front(UnitId unit) override;
	StepOrder OwnStepOf(UnitId unit) override;
	int32_t ScanSteps(UnitId unit) override;
	MatchStart::NoRush PickArea(UnitId unit) override;
	Engaged Engage(UnitId unit, UnitId target, bool noLine, int32_t onlyWeapon) override;
	EngagedPair Engage2(UnitId unit, UnitId target) override;
	bool BestKey(UnitId unit, UnitId target, int32_t& group, int32_t& rank) override;
	void Seen(int32_t ally, std::vector<SeenUnit>& out) override;
	Sight SightOf(int32_t ally, UnitId enemy) override;
	void Friends(UnitId builder, float x, float z, float radius, std::vector<Friend>& out) override;
	void Wrecks(float x, float z, float radius, std::vector<Wreck>& out) override;
	void Path(UnitId unit, const Goal& goal, std::vector<Point>& out) override;

	void MoveGoal(UnitId unit, float x, float z, float radius) override { inner.MoveGoal(unit, x, z, radius); }
	void DriveTo(UnitId unit, const Goal& goal) override { inner.DriveTo(unit, goal); }
	void RemoveOrder(UnitId unit, uint32_t tag) override { inner.RemoveOrder(unit, tag); }
	bool WaitsForFormation(UnitId unit) override { return inner.WaitsForFormation(unit); }
	bool HeldByScript(UnitId unit) override { return inner.HeldByScript(unit); }
	bool Driving(UnitId unit) override { return inner.Driving(unit); }
	bool InFormation(UnitId unit) override { return inner.InFormation(unit); }
	void DropOwnStep(UnitId unit) override { inner.DropOwnStep(unit); }
	void InsertStep(UnitId unit, Orders::OwnKind kind, int32_t target) override { inner.InsertStep(unit, kind, target); }
	bool SetMaxSpeed(UnitId unit, float speed) override;
	void ShowMode(UnitId unit, Mode mode, UnitId target) override { inner.ShowMode(unit, mode, target); }

private:
	bool New(const Question& q);                // writes the question's key when it is the first of the call

	Port& inner;
	std::span<const Orders::DefFacts> defs;
	Trace::Bytes* row = nullptr;
	std::set<Question> asked;
};

// answers from a recorded call
class ReplayPort final : public Port {
public:
	void Init(std::vector<Orders::DefFacts> facts) { defs = std::move(facts); }
	bool Load(std::span<const uint8_t> answers);     // false: the bytes are bad

	bool Valid(UnitId unit) override;
	bool Position(UnitId unit, float& x, float& z) override;
	float Height(UnitId unit) override;
	const Orders::DefFacts& Facts(UnitId unit) override;
	int32_t AllyOf(UnitId unit) override;
	bool HoldsFire(UnitId unit) override;
	FrontOrder Front(UnitId unit) override;
	StepOrder OwnStepOf(UnitId unit) override;
	int32_t ScanSteps(UnitId unit) override;
	MatchStart::NoRush PickArea(UnitId unit) override;
	Engaged Engage(UnitId unit, UnitId target, bool noLine, int32_t onlyWeapon) override;
	EngagedPair Engage2(UnitId unit, UnitId target) override;
	bool BestKey(UnitId unit, UnitId target, int32_t& group, int32_t& rank) override;
	void Seen(int32_t ally, std::vector<SeenUnit>& out) override;
	Sight SightOf(int32_t ally, UnitId enemy) override;
	void Friends(UnitId builder, float x, float z, float radius, std::vector<Friend>& out) override;
	void Wrecks(float x, float z, float radius, std::vector<Wreck>& out) override;
	void Path(UnitId unit, const Goal& goal, std::vector<Point>& out) override;

	void MoveGoal(UnitId, float, float, float) override {}
	void DriveTo(UnitId, const Goal&) override {}
	void RemoveOrder(UnitId, uint32_t) override {}
	void DropOwnStep(UnitId) override {}
	void InsertStep(UnitId, Orders::OwnKind, int32_t) override {}
	bool SetMaxSpeed(UnitId unit, float speed) override;
	void ShowMode(UnitId unit, Mode mode, UnitId target) override;

	UnitId FocusOf(UnitId unit) const;
	// the questions of the loaded call that had no answer; the first of them
	uint32_t Missing() const { return missing; }
	const Question& FirstMissing() const { return firstMissing; }

private:
	Trace::ByteReader Find(const Question& q, bool& found);

	std::vector<Orders::DefFacts> defs;
	Orders::DefFacts none;
	std::vector<uint8_t> data;
	std::map<Question, size_t> at;              // where each answer starts
	std::map<UnitId, UnitId> focus;
	uint32_t missing = 0;
	Question firstMissing{};
};

// the compared rows: what changed since the last call
class RowBook {
public:
	template<class Focus> void Give(State& state, Focus&& focusOf, Trace::Outputs& out);

private:
	static void Fill(const State& state, UnitId unit, Columns::AMoveRow& row);
	void Out(UnitId unit, const Columns::AMoveRow& row, Trace::Outputs& out) const;
	std::map<UnitId, Columns::AMoveRow> last;
};

// the replay of the system, as a trace case makes it
class TraceReplayer final : public Trace::ReplaySystem {
public:
	void Input(std::string_view column, Trace::ByteReader& bytes, int32_t step) override;
	void EndStep(int32_t step, Trace::Outputs& out) override;
	bool Compares(std::string_view column) const override;
	const std::string& Error() const { return error; }

private:
	State state;
	Params params;
	Orders::PatrolConfig patrol;
	Scratch scratch;
	ReplayPort port;
	RowBook book;
	std::vector<std::vector<uint8_t>> pending;
	std::string error;
	bool ready = false;
};

template<class Focus> void RowBook::Give(State& state, Focus&& focusOf, Trace::Outputs& out) {
	std::map<UnitId, Columns::AMoveRow> now;
	for (const int32_t unit : state.units.index.AscendingIds()) {
		Columns::AMoveRow& row = now[unit];
		Fill(state, unit, row);
		row.focus = focusOf(unit);
		const auto before = last.find(unit);
		const bool same = before != last.end() && before->second.state == row.state && before->second.goal == row.goal
			&& before->second.target == row.target && before->second.due == row.due && before->second.focus == row.focus;
		if (!same || !row.events.empty()) Out(unit, row, out);
	}
	for (const auto& [unit, old] : last) {
		if (now.count(unit) != 0) continue;
		Columns::AMoveRow row;
		row.state = TASK_ENDED;
		row.target = Orders::NO_UNIT;
		row.focus = focusOf(unit);
		for (const Event& e : state.events)
			if (e.unit == unit) row.events.push_back(static_cast<float>(e.kind));
		Out(unit, row, out);
	}
	last = std::move(now);
}

} // namespace KT1::Core::AMove

#endif
