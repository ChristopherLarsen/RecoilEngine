/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 freeze recorder, engine-free. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only FREEZE-

#include "../KT1Test.h"

#include "Game/KT1/Core/Freeze/FreezeBook.h"

#include <atomic>
#include <string>
#include <thread>
#include <vector>

using namespace KT1::Core::Freeze;

namespace {

constexpr int64_t GOOD = 16 * MS, LOOK = 4 * MS;
constexpr const char *UPDATE = "Update", *SIM = "Sim", *PATH = "Sim::Path";

struct Run {
	int64_t now = SECOND;
	std::vector<std::string> lines;
	Book book{[this](const std::string& s) { lines.push_back(s); }, [](int64_t us) { return std::to_string(us / MS); }};
	Picture p;

	static Path In(const char* a = nullptr, const char* b = nullptr, const char* c = nullptr) {
		Path path;
		path.name[0] = a;
		path.name[1] = b;
		path.name[2] = c;
		return path;
	}
	// a picture of `us` whose main thread stands in `path`; the computer is read every look: 2 cores, the main thread half busy
	void Draw(int64_t us, const Path& path = In(UPDATE), bool ends = true) {
		const int64_t from = now;
		while (now < from + us) {
			now = std::min(now + LOOK, from + us);
			book.Look(now, path);
			book.Reading({now, now * 2, now / 2, now * 10, 0, 0, 1000, 8000});
			book.Open(now, from);
		}
		if (!ends) return;
		p.from = from;
		p.to = now;
		p.part = {};
		p.part[KT1::Core::FrameLog::UPDATE] = static_cast<float>(us) / static_cast<float>(MS);
		++p.place.step;
		book.Finished(p);
	}
	void Play(int64_t us, int64_t each) { for (const int64_t end = now + us; now < end;) Draw(each); }
	bool Has(size_t line, const std::string& text) const { return line < lines.size() && lines[line].find(text) != std::string::npos; }
};

} // namespace

KT1_CASE("FREEZE-QUIET", "a good rate writes nothing, nor does one picture of 100 ms, nor a game held at 30 pictures a second") {
	Run r;
	r.Play(5 * SECOND, GOOD);
	r.Draw(LATE);
	r.Play(20 * SECOND, 33 * MS + 400);
	KT1_CHECK_EQ(r.lines.size(), size_t{0});
	KT1_CHECK_EQ(r.book.Freezes(), 0);
}

KT1_CASE("FREEZE-ONE", "a late picture is one line: when, how long, in which part, what was loaded, the computer, and five seconds before it") {
	Run r;
	r.p.place.units = 42;
	r.Play(10 * SECOND, GOOD);
	r.book.Note(r.now - SECOND, "long gone");
	r.book.Note(r.now + 10 * MS, "picture file a\\b\".dds");
	const int64_t from = r.now;
	r.Draw(400 * MS, Run::In("Net", SIM, PATH));
	r.Play(3 * SECOND, GOOD);
	KT1_CHECK_EQ(r.lines.size(), size_t{1});
	KT1_CHECK(r.Has(0, "{\"kind\":\"freeze\",\"t\":\"" + std::to_string(from / MS) + "\""));
	KT1_CHECK(r.Has(0, "\"ms\":400.0"));
	KT1_CHECK(r.Has(0, "\"units\":42"));
	KT1_CHECK(r.Has(0, "\"paths\":[[400,\"Net > Sim > Sim::Path\"]]"));
	KT1_CHECK(r.Has(0, "\"notes\":[\"picture file a\\\\b\\\".dds\"]"));
	KT1_CHECK(r.Has(0, "\"main_pct\":50.0,\"cores\":2.0"));
	KT1_CHECK(r.Has(0, "\"free_mb\":8000"));
	const std::string& s = r.lines[0];
	const size_t a = s.find("\"lead\":[") + 7, b = s.find("]]", a);
	int bins = 0;
	for (size_t i = a; i < b; ++i) bins += s[i] == '[';
	KT1_CHECK(bins >= 20 && bins <= 21);
	KT1_CHECK_EQ(s.back(), '}');
}

KT1_CASE("FREEZE-TWICE", "a second freeze soon after tells only the time since the first") {
	Run r;
	r.Play(6 * SECOND, GOOD);
	r.Draw(200 * MS);
	r.Draw(300 * MS);
	KT1_CHECK_EQ(r.lines.size(), size_t{2});
	KT1_CHECK(r.Has(1, "\"lead\":[]"));
}

KT1_CASE("FREEZE-HANG", "a picture that never ends is told of after 1, 2, 4 and 8 seconds, with where the main thread stands") {
	Run r;
	r.Play(SECOND, GOOD);
	r.Draw(10 * SECOND, Run::In("Save"), false);
	KT1_CHECK_EQ(r.lines.size(), size_t{4});
	for (size_t i = 0; i < r.lines.size(); ++i) KT1_CHECK(r.Has(i, "\"kind\":\"still\"") && r.Has(i, "\"Save\""));
	KT1_CHECK(r.Has(3, "\"ms\":8"));
}

KT1_CASE("FREEZE-HANG-AGAIN", "after a long freeze that ended, the next one is told of from one second on, and the finished one not again") {
	Run r;
	const int64_t from = r.now;
	r.Draw(3 * SECOND);
	KT1_CHECK_EQ(r.lines.size(), size_t{3});
	KT1_CHECK(r.Has(2, "\"kind\":\"freeze\""));
	r.book.Open(r.now, from);                                // the recorder saw the finished picture before it saw the next one's start
	KT1_CHECK_EQ(r.lines.size(), size_t{3});
	r.Draw(1100 * MS);
	KT1_CHECK_EQ(r.lines.size(), size_t{5});
	KT1_CHECK(r.Has(3, "\"kind\":\"still\""));
}

KT1_CASE("FREEZE-SLOW", "20 pictures a second for three seconds are one line of their own, as they end; for half a second none") {
	Run r;
	r.Play(2 * SECOND, GOOD);
	r.Play(500 * MS, 50 * MS);
	r.Play(2 * SECOND, GOOD);
	KT1_CHECK_EQ(r.lines.size(), size_t{0});
	r.Play(3 * SECOND, 50 * MS);
	r.Play(2 * SECOND, GOOD);
	KT1_CHECK_EQ(r.lines.size(), size_t{1});
	KT1_CHECK(r.Has(0, "\"kind\":\"slow\""));
	KT1_CHECK(r.Has(0, "\"worst_ms\":50.0"));
	KT1_CHECK_EQ(r.book.Slow(), 1);
}

KT1_CASE("FREEZE-MANY", "a game that freezes all the time does not fill the drive: the lines of a minute are limited, the rest is counted") {
	Run r;
	r.Play(50 * SECOND, 200 * MS);
	KT1_CHECK_EQ(static_cast<int>(r.lines.size()), MOST_LINES);
	KT1_CHECK_EQ(r.book.Freezes(), 250);
	r.Play(20 * SECOND, 200 * MS);
	KT1_CHECK(r.Has(MOST_LINES, "\"left_out\":"));
}

KT1_CASE("FREEZE-HELD", "when the recorder itself got no time, the line says so: then it was not the game alone") {
	Run r;
	r.Play(SECOND, GOOD);
	const int64_t from = r.now;
	r.now += 700 * MS;
	r.book.Look(r.now, Run::In(UPDATE));
	r.p.from = from;
	r.p.to = r.now;
	r.book.Finished(r.p);
	KT1_CHECK(r.Has(0, "the recorder itself was held up 700 ms"));
}

KT1_CASE("FREEZE-SCOPES", "another thread sees the open parts outermost first; parts deeper than are kept come back out right") {
	static ScopeStack stack;
	stack.Open(UPDATE);
	stack.Open(SIM);
	KT1_CHECK(stack.Look() == Run::In(UPDATE, SIM));
	for (int i = 0; i < 2 * DEEPEST; ++i) stack.Open(PATH);
	const auto deep = stack.Look();        // kept: the check holds a reference to what it compares
	KT1_CHECK_EQ(deep.name[DEEPEST - 1], PATH);
	for (int i = 0; i < 2 * DEEPEST; ++i) stack.Close();
	KT1_CHECK(stack.Look() == Run::In(UPDATE, SIM));
	std::atomic<bool> over{false};
	bool good = true;
	std::thread other([&] { while (!over) good = good && stack.Look().name[0] == UPDATE; });
	for (int i = 0; i < 200000; ++i) {
		stack.Open(PATH);
		stack.Close();
	}
	over = true;
	other.join();
	KT1_CHECK(good);
	stack.Close();
	stack.Close();
	KT1_CHECK(stack.Look() == Path{});
	KT1_CHECK_EQ(stack.Opened(), 2u + 2u * DEEPEST + 200000u);
}
