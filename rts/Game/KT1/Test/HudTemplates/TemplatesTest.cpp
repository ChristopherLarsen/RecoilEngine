/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudTemplates (tpl_manage.lua's cases, bld_construction.lua and bld_templates.lua).

#include "../KT1Test.h"

#include "Game/KT1/Core/HudTemplates/Templates.h"
#include "Game/KT1/Core/HudTemplates/ContextTemplates.h"

using namespace KT1::Core::HudTemplates;

KT1_CASE("HUD-CTX-RINGS", "deposits get an anchor, existing extractors and optics get only adjacent structures") {
	const auto& all = CtxBuiltIn();
	const auto size = [](const std::string& name) { return name == "T1-PGEN" ? KT1::Core::Input::Half{8, 8} : KT1::Core::Input::Half{16, 16}; };
	const auto expand = [&](size_t i) {
		const auto p = CtxResolve(all[i].parts, {"T2-MEX", "T1-MSTOR", "T2-MFAB", "T1-PGEN"}, [](const std::string& s) { return s + "-A"; });
		return p ? CtxExpand(all[i], *p, {16, 16}, size) : std::vector<Part>{};
	};
	CtxContext deposit;
	deposit.mass = 1;
	const auto builds = CtxCandidates(deposit, all);
	KT1_CHECK(builds.size() == 3 && expand(builds[1]).size() == 5 && expand(builds[2]).size() == 13);
	CtxContext low{"MEX", "T1-MEX"}, high{"MEX", "T2-MEX"};
	const auto a = CtxCandidates(low, all), b = CtxCandidates(high, all);
	KT1_CHECK(low != high && a.size() == 1 && b.size() == 2 && expand(a[0]).size() == 4 && expand(b[1]).size() == 12);
	const auto power = CtxCandidates({"OPTICS", "T3-OPTICS"}, all);
	KT1_CHECK(power.size() == 1 && expand(power.front()).size() == 8);
	if (!power.empty()) for (const auto& p: expand(power.front())) KT1_CHECK(p.name == "T1-PGEN" && (p.dx || p.dz));
}

KT1_CASE("HUD-TEMPLATES-RENAME", "editing the icon and sharing a renamed template keep its full UTF-8 name") {
	Template t{1, false, "base", "A", "", "", "", {{"w"}, {"v"}}};
	const std::string title = std::string(NAME_MAX_CHARS - 1, 'a') + "\xc3\xa9";
	KT1_CHECK(Rename(t, title + "x"));
	NextIcon(t);
	KT1_CHECK(t.name == title && !Rename(t, "   "));
	std::string why;
	const auto msg = Encode(t, why);
	KT1_CHECK(msg && Decode(*msg) && Decode(*msg)->name == title);
}

KT1_CASE("HUD-TEMPLATES-NAME", "names are cleaned and cut; icons and keys follow the template's units") {
	KT1_CHECK(CleanName("  a|b,,c  ") == std::string("a b c") && !CleanName(" ;|") && CleanName(std::string(40, 'x'))->size() == 24);
	Template t{1, false, "t", "", "", "", "", {{"a"}, {"b"}, {"a"}}};
	KT1_CHECK(IconChoices(t).size() == 2 && IconOf(t) == "a");
	NextIcon(t);
	KT1_CHECK(t.icon == "b");
	NextIcon(t);
	KT1_CHECK(t.icon == "a" && IconOf({}) == "");
	KT1_CHECK(CleanKey("Q") == std::string("q") && CleanKey("") == std::string() && !CleanKey("ab") && !CleanKey("-"));
}
KT1_CASE("HUD-TEMPLATES-KEY", "one key, one template across both lists; the loser of the same list is named") {
	List all = {{1, false, "one"}, {2, false, "two"}, {3, true, "three"}};
	KT1_CHECK(SetKey(all, 1, "Q").ok && SetKey(all, 2, "q").lost == "one" && all[0].key.empty() && all[1].key == "q");
	KT1_CHECK(SetKey(all, 3, "q").lost.empty() && all[1].key.empty() && !SetKey(all, 3, "qq").ok && SetKey(all, 3, "").ok && all[2].key.empty());
}
KT1_CASE("HUD-TEMPLATES-MESSAGE", "a template survives its message; large and malformed ones are refused") {
	Template t{1, false, "wall|x", "A", "", "", "", {{"w", -16, 32, 3}, {"v", 0, 0, 0}}};
	std::string why;
	const auto m = Encode(t, why);
	KT1_CHECK(m == std::string("tpl1|s|wall x|A|w,-16,32,3;v,0,0,0"));
	const auto d = Decode(*m);
	KT1_CHECK(d && d->name == "wall x" && d->parts.size() == 2 && d->parts[0].dx == -16 && d->parts[0].facing == 3);
	const auto p = Decode("tpl1|p|q||a,3");
	KT1_CHECK(p && p->prod && p->parts[0].n == 3);
	KT1_CHECK(Decode("tpl1|p|q||a,12;b,8") && !Decode("tpl1|p|q||a,12;b,9"));
	KT1_CHECK(!Decode("tpl1|p|q||a,0") && !Decode("tpl1|p|q||a,999999999") && !Decode("tpl1|s|x||a,0,0,4"));
	KT1_CHECK(!Decode("tpl1|s|x||") && !Decode("tpl1|s|x||a,1") && !Decode("tpl0|s|x||a,1,1,1") && !Decode("tpl1|s|x||a,1,1,11"));
	t.parts.assign(21, {"w"});
	KT1_CHECK(!Encode(t, why) && why == "more than 20 structures");
}
KT1_CASE("HUD-TEMPLATES-OFFSET", "mixed footprints keep half-cell and fine-grid offsets in storage") {
	Template t{1, false, "layout", "A", "", "", "", {{"a"}, {"b", Offset(24.0f), Offset(-12.0f), 1}}};
	const auto parts = ReadParts(PartsText(t), false, std::string::npos);
	KT1_CHECK(parts && parts->size() == 2 && parts->back().dx == 24 && parts->back().dz == -12 && parts->back().facing == 1);
}
KT1_CASE("HUD-TEMPLATES-CONVERT", "another faction's unit becomes the equivalent the builders can build") {
	const std::map<std::string, std::string> codes = {{"a", "T1-PGEN-A"}, {"b", "T1-PGEN-B"}, {"c", "T2-PD-A"}};
	const CodeOf code = [&](const std::string& n) { const auto it = codes.find(n); return it == codes.end() ? std::string() : it->second; };
	const auto r = Convert({{"a", 16}, {"b"}}, {"b"}, code, true);
	KT1_CHECK(r && (*r)[0].name == "b" && (*r)[0].dx == 16 && (*r)[1].name == "b");
	KT1_CHECK(!Convert({{"a"}}, {"b"}, code, false) && !Convert({{"c"}}, {"b"}, code, true));
	KT1_CHECK(!Convert({{"a"}, {"c"}}, {"b"}, code, true) && Convert({{"a"}, {"c"}}, {"a", "c"}, code, true));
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
