/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the guided first game (Q05): its steps, their checks and what keeps it from stopping. No engine include.
//
// A lost command unit is put back; a step whose precondition is lost sends the player back to the step that makes it; a skipped step places
// what it would have made. The interface reports what the client alone can see (camera, selection, groups, Continue).

#ifndef KT1_CORE_TUTORIAL_H
#define KT1_CORE_TUTORIAL_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::Tutorial {

constexpr uint32_t SAVE_VERSION = 1;
constexpr int32_t NONE = -1;        // DESIGN: no unit, team or frame

struct Pos { float x = 0, z = 0; };

// gamedata/tut_script
struct Need { std::string unit, back; int32_t n = 1; };
struct Give { std::string unit; bool mex = false; std::optional<float> dx; float dz = 0; int32_t count = 1; };
struct Step {
	std::string id, kind, ring, unit;
	std::vector<std::string> events;
	std::vector<Need> needs;
	std::vector<Give> gives;        // give_on_skip
	std::optional<float> radius, metal, energy;   // metal, energy: the fraction of storage granted on entry
	int32_t n = 1;
};
struct Values {
	float markerDist = 0, targetDist = 0, mexMinDist = 0, nearDist = 0, ringRadius = 0;
	std::string targetUnit;
	int32_t targetCount = 0, checkEvery = 1;
};
struct Script {
	std::vector<Step> steps;
	Values values;
	float mapX = 0, mapZ = 0;
	int32_t fps = 1;
};

struct Ring {
	bool on = false;
	float x = 0, z = 0, r = 0;
	template<class A> void Walk(A& a) { a(on, x, z, r); }
};
struct State {
	int32_t team = 0, enemy = 0;
	int32_t step = 0;                // 0 before the start, one past the last after the end
	int32_t stepFrame = 0, notices = 0, skips = 0, quitAt = NONE;
	bool active = true, protect = true;   // protect: the command unit is shielded while the lesson runs
	float startX = 0, startZ = 0;
	Ring ring, at;                   // the world highlight; the place the last marker step asks for
	std::vector<std::string> seen, order;   // reported during this step; the steps completed, in order
	std::vector<int32_t> targets;    // the practice targets alive, ascending
	template<class A> void Walk(A& a) {
		a(team, enemy, step, stepFrame, notices, skips, quitAt, active, protect, startX, startZ, ring, at, seen, order, targets);
	}
};

class World {
public:
	virtual ~World() = default;
	virtual int32_t Frame() const = 0;
	virtual float Height(float x, float z) const = 0;
	virtual void Turn(float angle, float& cosine, float& sine) const = 0;
	virtual std::vector<Pos> MexPoints() const = 0;
	virtual int32_t Command(int32_t team) const = 0;                  // its first command unit
	virtual bool Place(int32_t unit, Pos& at) const = 0;              // where it is; false: gone
	virtual int32_t Built(int32_t team, const std::string& unit) const = 0;   // finished units of that name
	virtual int32_t Create(const std::string& unit, float x, float z, int32_t team) = 0;
	virtual void Kill(int32_t unit) = 0;                              // and the call-in of its end
	virtual void HoldFire(int32_t unit) = 0;
	virtual void Grant(int32_t team, bool metal, float fraction) = 0; // the store raised to the fraction, never lowered
	virtual void Param(const char* key, float value) = 0;             // a game rules parameter for everyone
	virtual void Log(const std::string& text) = 0;
};

class Director {
public:
	Director(const Script& script, State& state, World& world) : s(script), st(state), w(world) {}

	void Ready(int32_t team, int32_t enemy);
	void Begin(float x, float z);               // the match starts, the army at (x, z)
	bool Frame(int32_t f);                      // true: the time after the end is over
	const Step* Checked(int32_t f) const;       // the step looked at in this frame; nullptr: none
	void Destroyed(int32_t unit, int32_t team, const std::string& command);   // command: the unit's name when it is a command unit
	bool Shields(int32_t team, bool command) const { return st.protect && command && team == st.team; }
	void Message(const std::string& what);      // what follows "tut:", of the tutorial's player

private:
	enum class How { Done, Skip };
	const Step* Current() const;
	void Notify(int32_t code);
	Pos Clamp(float x, float z) const;
	Pos Toward() const;
	Pos Spot(float dist, float angle) const;
	std::optional<Pos> Mex() const;
	void SpawnTargets();
	void KillTargets();
	void Publish();
	void SetRing(float x, float z, float r) { st.ring = {true, x, z, r}; }
	void PlaceRing(const Step& step);
	void Enter(int32_t i);
	void Finish();
	void Complete(How how);
	void Skip(const Step& step);
	void Back(const Need& need);
	bool Seen(const std::string& event) const;
	bool Satisfied(const Step& step) const;

	const Script& s;
	State& st;
	World& w;
};

} // namespace KT1::Core::Tutorial

#endif
