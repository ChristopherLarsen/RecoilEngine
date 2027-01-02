/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudTemplates (tpl_manage.lua's cases, bld_construction.lua and bld_templates.lua).

#include "../KT1Test.h"

#include "Game/KT1/Core/HudTemplates/Templates.h"
#include "Game/KT1/Core/HudTemplates/ContextTemplates.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Core::Ident::LineOf;
using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::HudTemplates;

KT1_CASE("HUD-CTX-RINGS", "deposits get an anchor, existing extractors and optics get only adjacent structures") {
	const auto& all = CtxBuiltIn();
	const auto code = [](const std::string& s) { return Is(s); };   // the units of this test are named by their kind
	const auto size = [](const std::string& name) { return name == "T1-BLD-PGEN" ? KT1::Core::Input::Half{8, 8} : KT1::Core::Input::Half{16, 16}; };
	const auto expand = [&](size_t i) {
		const auto p = CtxResolve(all[i].parts, {"T2-BLD-MEX", "T1-BLD-MSTOR", "T2-BLD-MFAB", "T1-BLD-PGEN"}, code);
		return p ? CtxExpand(all[i], *p, {16, 16}, size) : std::vector<Part>{};
	};
	CtxContext deposit;
	deposit.mass = 1;
	const auto builds = CtxCandidates(deposit, all);
	KT1_CHECK(builds.size() == 3 && expand(builds[1]).size() == 5 && expand(builds[2]).size() == 13);
	CtxContext low{LineOf(Is("T1-BLD-MEX"))}, high{LineOf(Is("T2-BLD-MEX"))};
	const auto a = CtxCandidates(low, all), b = CtxCandidates(high, all);
	KT1_CHECK(low != high && a.size() == 1 && b.size() == 2 && expand(a[0]).size() == 4 && expand(b[1]).size() == 12);
	const auto power = CtxCandidates({LineOf(Is("T3-BLD-OPTICS"))}, all);   // the optics' own set only
	KT1_CHECK(power.size() == 1 && expand(power.front()).size() == 8);
	if (!power.empty()) for (const auto& p: expand(power.front())) KT1_CHECK(p.name == "T1-BLD-PGEN" && (p.dx || p.dz));
}

KT1_CASE("HUD-TEMPLATES-RENAME", "editing the icon and sharing a renamed template keep its full UTF-8 name") {
	Template t{1, false, "base", "A", "", "", "", {{"w"}, {"v"}}};
	const std::string title = std::string(NAME_MAX_CHARS - 1, 'a') + "\xc3\xa9";
	KT1_CHECK(Rename(t, title + "x"));
	NextIcon(t);
	KT1_CHECK(t.name == title && !Rename(t, "   "));
	std::string why;
	const auto msg = Encode(t, 4, why);
	KT1_CHECK(msg && Decode(*msg, 4) && Decode(*msg, 4)->name == title);
}

KT1_CASE("HUD-TEMPLATES-NAME", "names are cleaned and cut; icons and keys follow the template's units") {
	KT1_CHECK(CleanName("  a|b,,c  ") == std::string("a b c") && !CleanName(" ;|") && CleanName(std::string(40, 'x'))->size() == 24);
	Template t{1, false, "t", "", "", "", "", {{"a"}, {"b"}, {"a"}}};
	KT1_CHECK(IconChoices(t).size() == 2 && IconOf(t) == "a");
	NextIcon(t);
	KT1_CHECK(t.icon == "b");
	NextIcon(t);
	KT1_CHECK(t.icon == "a" && IconOf({}) == "");
	KT1_CHECK(CleanKey("q") == std::string("Q") && CleanKey("") == std::string() && !CleanKey("ab") && !CleanKey("-"));
	KT1_CHECK(!CleanKey("7") && !CleanKey("b") && !CleanKey("B") && CleanKey("z") == std::string("Z"));
}
KT1_CASE("HUD-TEMPLATES-KEY", "a key another template of its list uses is refused; letters only, never B") {
	List all = {{1, false, "one"}, {2, false, "two"}, {3, true, "three"}};
	KT1_CHECK(SetKey(all, 1, "q").ok && all[0].key == "Q");
	const auto used = SetKey(all, 2, "Q");
	KT1_CHECK(!used.ok && used.why == KeyRefusal::Used && used.by == "one" && all[0].key == "Q" && all[1].key.empty());
	KT1_CHECK(SetKey(all, 3, "q").ok && all[0].key == "Q" && all[2].key == "Q");   // the factory list keeps its own keys
	KT1_CHECK(SetKey(all, 2, "b").why == KeyRefusal::B && SetKey(all, 2, "5").why == KeyRefusal::Letter && !SetKey(all, 3, "qq").ok);
	KT1_CHECK(SetKey(all, 1, "Q").ok && SetKey(all, 3, "").ok && all[2].key.empty());   // its own key again; clearing
	all[1].key = "w";                                                                   // an older profile's lower case key
	KT1_CHECK(SetKey(all, 1, "W").why == KeyRefusal::Used && KeyIs("w", 'W') && KeyIs("W", 'w') && !KeyIs("", 'w'));
}
KT1_CASE("HUD-TEMPLATES-MESSAGE", "a template survives its message; large and malformed ones are refused") {
	Template t{1, false, "wall|x", "A", "", "", "", {{"w", -16, 32, 3}, {"v", 0, 0, 0}}};
	std::string why;
	const auto m = Encode(t, 3, why);
	KT1_CHECK(m == std::string("tpl2|3|s|wall x|A|w,-16,32,3;v,0,0,0"));
	const auto d = Decode(*m, 3);
	KT1_CHECK(d && d->name == "wall x" && d->parts.size() == 2 && d->parts[0].dx == -16 && d->parts[0].facing == 3);
	const auto p = Decode("tpl2|0|p|q||a,3", 0);
	KT1_CHECK(p && p->prod && p->parts[0].n == 3);
	KT1_CHECK(Decode("tpl2|0|p|q||a,12;b,8", 0) && !Decode("tpl2|0|p|q||a,12;b,9", 0));
	KT1_CHECK(!Decode("tpl2|0|p|q||a,0", 0) && !Decode("tpl2|0|p|q||a,999999999", 0) && !Decode("tpl2|0|s|x||a,0,0,4", 0));
	KT1_CHECK(!Decode("tpl2|0|s|x||", 0) && !Decode("tpl2|0|s|x||a,1", 0) && !Decode("tpl1|s|x||a,1,1,1", 0) && !Decode("tpl2|0|s|x||a,1,1,11", 0));
	t.parts.assign(21, {"w"});
	KT1_CHECK(!Encode(t, 3, why) && why == "more than 20 structures");
}
KT1_CASE("HUD-TEMPLATES-ADDRESSED", "a sent template is taken only by the player it is for") {
	const Template t{1, false, "pd", "A", "", "", "", {{"w"}}};
	std::string why;
	const auto m = Encode(t, 2, why);
	KT1_CHECK(m && Decode(*m, 2) && !Decode(*m, 1) && !Decode(*m, 12) && !Decode("tpl2||s|pd|A|w,0,0,0", 2) && !Decode("tpl2|-2|s|pd|A|w,0,0,0", -2));
}
KT1_CASE("HUD-TEMPLATES-OFFSET", "mixed footprints keep half-cell and fine-grid offsets in storage") {
	Template t{1, false, "layout", "A", "", "", "", {{"a"}, {"b", Offset(24.0f), Offset(-12.0f), 1}}};
	const auto parts = ReadParts(PartsText(t), false, std::string::npos);
	KT1_CHECK(parts && parts->size() == 2 && parts->back().dx == 24 && parts->back().dz == -12 && parts->back().facing == 1);
}
KT1_CASE("HUD-TEMPLATES-CONVERT", "another faction's unit becomes the equivalent the builders can build") {
	const std::map<std::string, KT1::Core::Ident::Unit> units = {{"a", Is("T1-BLD-PGEN")}, {"b", Is("T1-BLD-PGEN", Race::Grey)}, {"c", Is("T2-BLD-PD")}};
	const IdentOf code = [&](const std::string& n) { const auto it = units.find(n); return it == units.end() ? KT1::Core::Ident::Unit() : it->second; };
	const auto r = Convert({{"a", 16}, {"b"}}, {"b"}, code, true);
	KT1_CHECK(r && (*r)[0].name == "b" && (*r)[0].dx == 16 && (*r)[1].name == "b");
	KT1_CHECK(!Convert({{"a"}}, {"b"}, code, false) && !Convert({{"c"}}, {"b"}, code, true));
	KT1_CHECK(!Convert({{"a"}, {"c"}}, {"b"}, code, true) && Convert({{"a"}, {"c"}}, {"a", "c"}, code, true));
}
KT1_CASE("HUD-TEMPLATES-CONVERT-ICON", "a converted template shows the converted unit as its icon") {
	Template t{1, false, "power", "A", "c", "", "", {{"a"}, {"c"}, {"a"}}};
	const std::vector<Part> offered = {{"b"}, {"d"}, {"b"}};
	KT1_CHECK(OfferIcon(t, offered) == "d" && OfferIcon(t, t.parts) == "c");
	t.icon.clear();
	KT1_CHECK(OfferIcon(t, offered) == "b" && OfferIcon(t, {}) == "a");
}
KT1_CASE("HUD-TEMPLATES-QUEUE-UPGRADE", "a factory template keeps its upgrade and the higher tech entries after it") {
	const std::set<std::string> t1 = {"tank", "scout", "fac2"};   // fac2: the factories' upgrade
	const PartTest makes = [&](const Part& p) { return t1.contains(p.name); };
	const PartTest upgrade = [](const Part& p) { return p.name == "fac2" || p.name == "fac3"; };
	KT1_CHECK(QueueFits({{"tank", 0, 0, 0, 2}, {"scout"}}, makes, upgrade));
	KT1_CHECK(QueueFits({{"tank"}, {"fac2"}, {"heavy", 0, 0, 0, 3}, {"fac3"}, {"siege"}}, makes, upgrade));
	KT1_CHECK(!QueueFits({{"heavy"}, {"fac2"}}, makes, upgrade) && !QueueFits({{"tank"}, {"heavy"}, {"fac2"}}, makes, upgrade));
	KT1_CHECK(!QueueFits({}, makes, upgrade) && !QueueFits({{"fac3"}, {"heavy"}}, makes, upgrade));
	const List all = {{1, true, "q", "", "", "", "", {{"tank", 0, 0, 0, 2}, {"fac2"}, {"heavy"}}}};
	const auto back = StoredTemplates(Store(all, true), true);
	KT1_CHECK(back.size() == 1 && back[0].parts.size() == 3 && back[0].parts[1].name == "fac2" && back[0].parts[1].n == 1);
}
KT1_CASE("HUD-TEMPLATES-RECEIVE", "a free name, the sender's mark; the stored form") {
	List all = {{1, false, "x"}, {2, false, "x (2)"}, {3, true, "x (3)"}};
	Template t{0, false, "x", "", "i", "k"};
	Receive(all, t, "Ann");
	KT1_CHECK(t.name == "x (3)" && t.from == "Ann" && t.key.empty() && t.icon.empty());
	all = {{1, true, "q", "", "", "z", "", {{"a", 0, 0, 0, 2}}}};
	KT1_CHECK(Store(all, true) == "q\x1f\x1f\x1fz\x1f\x1f" "a,2" && Store(all, false).empty());
}
KT1_CASE("HUD-TEMPLATES-PROFILE", "the profile bridge reads the writer's rows, including empty fields, rotation and queue runs") {
	const List all = {
		{1, false, "power", "A", "a", "", "Ann", {{"a"}, {"b", -24, 12, 3}}},
		{2, true, "factory", "", "", "q", "", {{"c", 0, 0, 0, 26}, {"d"}}},
		{3, false, "base", "", "", "b", "", {{"e"}}}
	};
	const auto structures = StoredTemplates(Store(all, false), false);
	const auto queues = StoredTemplates(Store(all, true), true);
	KT1_CHECK(structures.size() == 2 && queues.size() == 1);
	KT1_CHECK(Store(structures, false) == Store(all, false) && Store(queues, true) == Store(all, true));
	KT1_CHECK(StoredTemplates("", false).empty() && StoredTemplates("broken", true).empty());
}
KT1_CASE("HUD-TEMPLATES-FACTORY-DEFAULT", "audit-build-templates G6: factory templates stay off until the player turns them on") {
	KT1_CHECK(!FactoryTemplatesOn(std::nullopt) && !FactoryTemplatesOn(false) && FactoryTemplatesOn(true));
}


KT1_CASE("HUD-CTX-APPEND", "the original's added sets: walls round a T1 point defense, the air grid, storage power, fabricator storages, Salvation") {
	using KT1::Core::Input::Half;
	const auto& all = CtxBuiltIn();
	const std::set<std::string> can = {"T1-BLD-WALL", "T1-BLD-PGEN", "T1-BLD-MSTOR", "T1-BLD-AIRPAD", "T3-BLD-PGEN"};
	const auto code = [](const std::string& s) { return Is(s); };
	const auto size = [](const std::string& name) {
		return name == "T1-BLD-WALL" || name == "T1-BLD-PD" ? Half{4, 4} : name == "T3-BLD-MFAB" ? Half{24, 24} : Half{8, 8};
	};
	const auto sites = [&](const CtxContext& c, Half centre) {
		const auto list = CtxCandidates(c, all);
		std::vector<std::pair<std::string, std::vector<Part>>> out;
		for (const size_t i: list)
			if (const auto p = CtxResolve(all[i].parts, can, code)) out.push_back({all[i].name, CtxExpand(all[i], *p, centre, size)});
		return out;
	};
	const auto walls = sites({LineOf(Is("T1-BLD-PD"))}, {4, 4});
	KT1_CHECK(walls.size() == 1 && walls[0].first == "Walls" && walls[0].second.size() == 8);
	if (!walls.empty()) {
		std::set<std::pair<int, int>> at;
		for (const auto& p: walls[0].second) at.insert({p.dx, p.dz});
		KT1_CHECK(at.size() == 8 && at.contains({-8, -8}) && at.contains({8, 0}) && at.contains({0, 8}) && !at.contains({0, 0}));
	}
	KT1_CHECK(sites({LineOf(Is("T2-BLD-PD"))}, {4, 4}).empty());   // the original's walls are for T1 point defense only
	const auto power = sites({LineOf(Is("T1-BLD-PSTOR"))}, {8, 8});
	KT1_CHECK(power.size() == 1 && power[0].second.size() == 4 && power[0].second[0].name == "T1-BLD-PGEN" && power[0].second[1].dx == 16);
	const auto fab = sites({LineOf(Is("T3-BLD-MFAB"))}, {24, 24});
	KT1_CHECK(fab.size() == 1 && fab[0].first == "Storages" && fab[0].second.size() == 12 && sites({LineOf(Is("T2-BLD-MFAB"))}, {16, 16}).empty());
	const auto grid = sites({LineOf(Is("T3-BLD-FAC-AIR"))}, {32, 32});
	KT1_CHECK(grid.size() == 1 && grid[0].first == "Air grid" && grid[0].second.size() == 8 && sites({LineOf(Is("T3-BLD-FAC-LAND"))}, {32, 32}).empty());
	if (!grid.empty()) KT1_CHECK(grid[0].second[0].name == "T1-BLD-AIRPAD" && grid[0].second[0].dx == 64 && grid[0].second[4].name == "T3-BLD-PGEN");
	const auto salvation = sites({LineOf(Is("T4-BLD-ARTY"))}, {40, 40});
	KT1_CHECK(salvation.size() == 1 && salvation[0].second.size() == 8);
	int t1 = 0, t3 = 0;
	if (!salvation.empty()) for (const auto& p: salvation[0].second) (p.name == "T1-BLD-PGEN" ? t1 : t3) += 1;
	KT1_CHECK(t1 == 4 && t3 == 4);
	KT1_CHECK(sites({LineOf(Is("T4-BLD-ARTY"))}, {40, 40}).size() == 1 && CtxResolve(all.back().parts, {"T1-BLD-PGEN"}, code) == std::nullopt);   // no T3 generator: no set
}
